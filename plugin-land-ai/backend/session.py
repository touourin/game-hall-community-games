"""One persistent native opponent per seat. No pipe operations on the hall's event loop."""
from __future__ import annotations

import json
import os
import platform
import queue
import subprocess
import threading
import weakref
from dataclasses import dataclass, field
from pathlib import Path

from backend.app.games.plugin_api import ArcadeRoom, GameRuleError

from .rules import Game

ROOT = Path(__file__).parent
ROSTER = json.loads((ROOT / "roster.json").read_text(encoding="utf-8"))
BIN = ROOT / "bin" / platform.system().lower()
CAPACITY = threading.BoundedSemaphore(36)
HZ = 25


def executable(key):
    return BIN / (key + (".exe" if os.name == "nt" else ""))


class Bot:
    def __init__(self, key, header):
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
            threading.Thread(target=self._run, args=(header,), daemon=True).start()
        except (OSError, RuntimeError) as error:
            if hasattr(self, "process"):
                self.process.kill()
                self.process.wait()
            CAPACITY.release()
            raise GameRuleError(f"{ROSTER[key]} 未能启动，请检查服务端 Bot 构建") from error

    def _run(self, header):
        try:
            with self.process as process:
                try:
                    process.stdin.write(header.encode("ascii"))
                    while (text := self.requests.get()) is not None:
                        process.stdin.write(text)
                        process.stdin.flush()
                        line = process.stdout.readline(256)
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
class Match:
    stage: str = "select"
    lineup: list[str] = field(default_factory=list)
    human: int = 0
    seed: int = 0
    game: Game | None = None
    delay: int = 0
    tap: str = ""
    errors: dict[int, int] = field(default_factory=dict)
    message: str = ""
    bots: dict[int, Bot] = field(default_factory=dict, repr=False)

    def __post_init__(self):
        # The host may discard a solo room without a final action or tick.
        weakref.finalize(self, stop_all, self.bots)

    @property
    def round_number(self):
        # The SDK publishes a full snapshot at each logical round boundary.
        if self.stage == "countdown":
            return -((self.delay + HZ - 1) // HZ)
        return self.game.turn if self.game else 0

    def __getstate__(self):
        # Redis stores the referee position, never native processes or queued keys.
        return dict(vars(self), bots={}, tap="")

    def __setstate__(self, state):
        vars(self).update(state)
        self.__post_init__()

    def connect(self, header, active):
        try:
            for i, key in enumerate(self.lineup):
                if i != self.human and active(i):
                    self.bots[i] = Bot(key, header(i))
        except GameRuleError:
            stop_all(self.bots)
            raise

    def send(self, text):
        data = text.encode("ascii")
        for bot in self.bots.values():
            bot.requests.put(data)

    def receive(self):
        moves = {}
        for seat, bot in self.bots.items():
            while True:
                try:
                    parts = bot.responses.get_nowait().split()
                except queue.Empty:
                    break
                if len(parts) != 2 or not parts[0].isdigit():
                    break
                turn = int(parts[0])
                if turn < self.game.turn:
                    continue
                if turn == self.game.turn and parts[1] in (b"U", b"D", b"L", b"R"):
                    moves[seat] = parts[1].decode()
                break
        return moves

    def pause(self):
        self.stage = "paused"
        self.delay = 60 * HZ
        self.tap = ""


def selection(payload, sizes):
    opponents = payload.get("opponents")
    seat = payload.get("seat", 0)
    if (not isinstance(opponents, list) or len(opponents) + 1 not in sizes
            or any(not isinstance(key, str) or key not in ROSTER for key in opponents)
            or len(set(opponents)) != len(opponents)):
        raise GameRuleError("请选择正确数量且不重复的 AI 对手")
    if type(seat) is not int or not 0 <= seat <= len(opponents):
        raise GameRuleError("无效的玩家席位")
    lineup = list(opponents)
    lineup.insert(seat, "human")
    return Match(stage="countdown", delay=3 * HZ, human=seat, lineup=lineup)


class Arena:
    min_players = max_players = 1
    public_rooms = False
    realtime_tick_rate = realtime_snapshot_rate = HZ

    def initial_state(self):
        return Match()

    def start(self, room: ArcadeRoom):
        room.state = Match()
        room.phase = "playing"

    def act(self, room, player, action, payload):
        if room.phase != "playing" or player.id != room.host_id:
            raise GameRuleError("只有当前对局玩家可以操作")
        state = room.state
        if action == "challenge" and state.stage == "select":
            candidate = self.prepare(payload)
            self.connect(candidate)
            room.state = candidate
        elif action == "pause" and state.stage in ("countdown", "active"):
            state.pause()
        elif action == "resume" and state.stage == "paused":
            state.stage = "countdown"
            state.delay = 3 * HZ
        elif action == "input" and state.stage in ("countdown", "active"):
            self.control(state, payload)
        else:
            raise GameRuleError("当前阶段不支持这个操作")

    def tick(self, room):
        state = room.state
        if state.stage == "paused" and state.bots:
            # Give a reconnecting player a minute to retain the bots' private
            # search caches. Long-idle rooms must not exhaust the process pool.
            state.delay -= 1
            if state.delay <= 0:
                stop_all(state.bots)
            return False
        if room.phase != "playing" or state.stage not in ("countdown", "active"):
            return False
        if not room.host.connected:
            state.pause()
            return True
        if not state.bots:
            # A restored Redis snapshot has no native handles.
            try:
                self.connect(state)
            except GameRuleError:
                state.pause()
                state.message = "AI 暂不可用，请稍后继续"
                return True
            state.stage = "countdown"
            state.delay = 3 * HZ
            state.message = ""
        state.delay -= 1
        if state.delay > 0:
            return False
        # A busy host may wake several ticks together. Do not forfeit a bot
        # before its I/O thread runs, or block other rooms waiting on a pipe.
        if state.delay > -10 and any(bot.responses.empty() for bot in state.bots.values()):
            return False
        state.stage = "active"
        state.delay = self.interval
        self.advance(state)
        state.tap = ""
        for seat in list(state.bots):
            if not self.active(state.game, seat):
                state.bots.pop(seat).close()
        if state.game.over() or not state.bots:
            stop_all(state.bots)
            state.stage = "finished"
            ranks = self.scores(state)["ranks"]
            winners = [i for i, rank in enumerate(ranks) if rank == 1]
            if len(winners) > 1 and state.human in winners:
                room.finish("draw", [], "并列第一，平局")
            elif state.human in winners:
                room.finish("player", [room.host_id], "你获得了第一名")
            else:
                names = "、".join(ROSTER[state.lineup[i]] for i in winners)
                room.finish("ai", [], f"{names} 获得第一名")
        else:
            self.send(state)
        return True

    def view(self, room, viewer):
        state = room.state
        data = dict(stage=state.stage, human=state.human, lineup=state.lineup.copy(),
                    message=state.message, countdown=max(0, -state.round_number))
        if state.game is None:
            return dict(data, roster=dict(ROSTER))
        names = [room.host.name if key == "human" else ROSTER[key] for key in state.lineup]
        return dict(data, names=names, turn=state.game.turn, **self.position(state))

    def player_result(self, room, player):
        return "P" + str(room.state.human + 1), "player", player.id in room.winner_player_ids

    def record_state(self, room):
        state = room.state
        return dict(seed=state.seed, human=state.human, lineup=state.lineup,
                    turns=state.game.turn, **self.scores(state))
