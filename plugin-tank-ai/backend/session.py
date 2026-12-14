"""One persistent native opponent per seat. No pipe operations on the hall's event loop."""
from __future__ import annotations

import json
import os
import platform
import queue
import secrets
import subprocess
import threading
import weakref
from dataclasses import dataclass, field
from pathlib import Path

from backend.app.games.plugin_api import ArcadeRoom, GameRuleError

ROOT = Path(__file__).parent
ROSTER = json.loads((ROOT / "roster.json").read_text(encoding="utf-8"))
BIN = ROOT / "bin" / platform.system().lower()
CAPACITY = threading.BoundedSemaphore(36)
HZ = 50


def executable(key):
    return BIN / (key + (".exe" if os.name == "nt" else ""))


class Bot:
    def __init__(self, key):
        self.requests = queue.SimpleQueue()
        self.responses = queue.SimpleQueue()
        if not CAPACITY.acquire(blocking=False):
            raise GameRuleError("当前 AI 席位已满，请稍后再试")
        try:
            self.process = subprocess.Popen(
                [str(executable(key))], cwd=BIN, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                stderr=subprocess.DEVNULL, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
                env={k: os.environ[k] for k in ("SYSTEMROOT", "WINDIR") if k in os.environ},
            )
            threading.Thread(target=self._run, daemon=True).start()
        except (OSError, RuntimeError) as error:
            if hasattr(self, "process"):
                self.process.kill()
                self.process.wait()
            CAPACITY.release()
            raise GameRuleError(f"{ROSTER[key.removesuffix('.partner')]} 未能启动，请检查服务端 Bot 构建") from error

    def _run(self):
        try:
            with self.process as process:
                try:
                    while (text := self.requests.get()) is not None:
                        process.stdin.write(text)
                        process.stdin.flush()
                        line = process.stdout.readline(4096)
                        self.responses.put(line)
                        if not line:
                            return
                finally:
                    process.kill()
        except OSError:
            # This also covers a close during a buffered write: the pipe can
            # report EPIPE on Linux or EINVAL on Windows from Popen.__exit__.
            self.responses.put(b"")
        finally:
            CAPACITY.release()

    def close(self):
        self.requests.put(None)
        self.process.kill()


def stop_all(bots):
    for bot in bots.values():
        bot.close()
    bots.clear()


@dataclass
class Pad:
    direction: str = "S"
    face: str = "U"
    tap: str = ""
    held: str = ""
    pulse: str = ""

    def update(self, payload):
        direction = payload.get("direction")
        action = payload.get("button", "")
        if direction not in DIRECTIONS or action not in ("", "main", "alt"):
            raise GameRuleError("按键无效")
        if direction != self.direction and direction != "S":
            self.tap = self.face = direction
        if action != self.held and action:
            self.pulse = action
        self.direction, self.held = direction, action

    def read(self):
        # Keep sub-frame taps without relying on the OS key repeat delay.
        result = self.tap or self.direction, self.pulse or self.held
        self.tap = self.pulse = ""
        return result


DIRECTIONS = ("S", "U", "D", "L", "R")


@dataclass
class Match:
    stage: str = "select"
    seats: list[str] = field(default_factory=list)
    opponents: list[str] = field(default_factory=list)
    ally: str = "base"
    seed: int = 0
    game: object = None
    delay: int = 0
    message: str = ""
    pads: dict[int, Pad] = field(default_factory=dict)
    bots: dict[int, Bot] = field(default_factory=dict, repr=False)

    def __post_init__(self):
        weakref.finalize(self, stop_all, self.bots)

    def __getstate__(self):
        return dict(vars(self), bots={}, pads={})

    def __setstate__(self, data):
        vars(self).update(data)
        self.__post_init__()

    @property
    def round_number(self):
        if self.stage == "countdown":
            return -((self.delay + HZ - 1) // HZ)
        return self.game.turn if self.game else 0

    def pause(self, message=""):
        self.stage = "paused"
        self.delay = 60 * HZ
        self.message = message
        self.pads.clear()


def online(room):
    return [p.id for p in room.players if p.connected and not p.left_room and not p.disconnect_forfeited]


def captain(room):
    active = online(room)
    return room.host_id if room.host_id in active or not active else active[0]


class Arena:
    min_players = 1
    max_opponents = 1
    manages_seating = True
    realtime_tick_rate = HZ
    realtime_snapshot_rate = 1  # The host publishes snapshots at round_number changes.

    def initial_state(self):
        return Match()

    def start(self, room: ArcadeRoom):
        seats = [p.id for p in room.players]
        room.state = Match(seats=seats + [""] * (self.max_players - len(seats)))
        room.phase = "playing"

    def act(self, room, player, action, payload):
        state = room.state
        if room.phase != "playing" or player.id not in online(room) or player.id not in state.seats:
            raise GameRuleError("只有本局队员可以操作")
        unit = state.seats.index(player.id)
        if action == "input" and state.stage in ("active", "countdown"):
            state.pads.setdefault(unit, Pad(face=state.game.frame["faces"][unit])).update(payload)
            return
        if action == "seat" and state.stage == "select":
            other = payload.get("unit")
            if type(other) is not int or not 0 <= other < self.max_players:
                raise GameRuleError("无效位置")
            state.seats[unit], state.seats[other] = state.seats[other], player.id
            return
        if captain(room) != player.id:
            raise GameRuleError("请由队长操作")
        if action == "challenge" and state.stage == "select":
            opponents, ally = payload.get("opponents"), payload.get("ally", "base")
            if (not isinstance(opponents, list) or not 1 <= len(opponents) <= self.max_opponents
                    or any(not isinstance(k, str) or k not in ROSTER for k in opponents)
                    or len(set(opponents)) != len(opponents)
                    or not isinstance(ally, str) or ally not in ROSTER):
                raise GameRuleError("请选择有效且不重复的 AI 对手和有效的补位程序")
            candidate = Match(seats=state.seats.copy(), opponents=opponents.copy(), ally=ally,
                              seed=secrets.randbits(31))
            candidate.game = self.prepare(candidate)
            self.connect(room, candidate)
            room.state = candidate
        elif action == "pause" and state.stage in ("active", "countdown"):
            state.pause()
        elif action == "resume" and state.stage == "paused":
            if not state.bots:
                self.connect(room, state)
            state.stage, state.delay = "countdown", HZ * 3
            state.message = ""
        else:
            raise GameRuleError("当前阶段不支持这个操作")

    def connect(self, room, state):
        try:
            self.sync_programs(state, online(room))
        except GameRuleError:
            stop_all(state.bots)
            raise
        state.stage, state.delay = "countdown", HZ * 3

    def sync_programs(self, state, active):
        # Preserve opponents' private memory and pending replies when a
        # teammate drops or reconnects. Only the vacant seat changes hands.
        required = self.lineup(state, active)
        for seat in state.bots.keys() - required.keys():
            state.bots.pop(seat).close()
        for seat in required.keys() - state.bots.keys():
            state.bots[seat] = Bot(required[seat])
            state.bots[seat].requests.put(self.encode(state.game, seat, True).encode("ascii"))

    def tick(self, room):
        state = room.state
        if room.phase != "playing" or state.stage == "select":
            return False
        if state.stage == "paused":
            if state.bots:
                state.delay -= 1
                if state.delay <= 0:
                    stop_all(state.bots)
            return False
        active = online(room)
        if not active:
            state.pause()
            return True
        for unit, owner in enumerate(state.seats):
            if owner not in active:
                state.pads.pop(unit, None)
        try:
            if not state.bots:
                self.connect(room, state)
            else:
                self.sync_programs(state, active)
            state.delay -= 1
            if state.delay > 0:
                return False
            if any(bot.responses.empty() for bot in state.bots.values()):
                if state.delay < -HZ * 2:
                    raise GameRuleError("AI 未及时响应，可继续重试")
                return False
            replies = {i: bot.responses.get_nowait().decode("ascii", "replace")
                       for i, bot in state.bots.items()}
            if not all(replies.values()):
                raise GameRuleError("AI 已退出，可继续重试")
            humans = {i: state.pads.setdefault(i, Pad(face=state.game.frame["faces"][i]))
                      for i, pid in enumerate(state.seats) if pid in active}
            state.stage, state.delay = "active", self.interval
            self.advance(state.game, humans, replies)
            if state.game.done:
                stop_all(state.bots)
                state.stage = "finished"
                self.finish(room)
            else:
                for i, bot in state.bots.items():
                    bot.requests.put(self.encode(state.game, i, False).encode("ascii"))
        except GameRuleError as error:
            stop_all(state.bots)
            state.pause(str(error))
        return True

    def finish(self, room):
        winner = room.state.game.winner
        winners = [p.id for p in room.players if not p.left_room and not p.disconnect_forfeited]
        if winner == 1:
            room.finish("ai", [], "AI 阵营获胜")
        elif winner == -1:
            room.finish("draw", [], "双方平局")
        else:
            room.finish("team", winners, "玩家阵营获胜")

    def manual_forfeit(self, room, player):
        state = room.state
        if player.id in state.seats:
            index = state.seats.index(player.id)
            state.pads.pop(index, None)
            if state.stage == "select":
                state.seats[index] = ""
        if not any(p.id != player.id and not p.left_room and not p.disconnect_forfeited
                   for p in room.players):
            stop_all(state.bots)
            state.stage = "finished"
            room.finish("ai" if state.game else "draw", [], "玩家已退出")
        return True

    disconnect_timeout = manual_forfeit

    def view(self, room, viewer):
        state = room.state
        active = online(room)
        names = {p.id: p.name for p in room.players}
        unit = state.seats.index(viewer.id) if viewer.id in state.seats else -1
        data = dict(stage=state.stage, captain=viewer.id == captain(room), unit=unit,
                    members=[names.get(pid) if pid in active else None for pid in state.seats],
                    message=state.message, countdown=max(0, -state.round_number))
        if not state.game:
            return dict(data, roster=dict(ROSTER))
        return dict(data, turn=state.game.turn, interval=self.interval * 1000 // HZ,
                    ally=ROSTER[state.ally], opponents=[ROSTER[k] for k in state.opponents],
                    score=state.game.score.copy(), frame=self.position(state.game))

    def player_result(self, room, player):
        seats = room.state.seats
        role = self.roles[seats.index(player.id)] if player.id in seats else "队员"
        return role, "team", player.id in room.winner_player_ids

    def record_state(self, room):
        state = room.state
        return dict(seed=state.seed, seats=state.seats, ally=state.ally, opponents=state.opponents,
                    turns=state.game.turn if state.game else 0, score=state.game.score if state.game else [])
