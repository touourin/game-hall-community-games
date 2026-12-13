import secrets
from dataclasses import asdict

from backend.app.games.plugin_api import GameRuleError

from .rules import DIRS, Game, config_for
from .session import Arena, selection


class BombArena(Arena):
    key = "plugin-bomberman-ai"
    name = "炸弹人 · AI 对战"
    interval = 5  # five 40 ms server ticks

    def prepare(self, payload):
        state = selection(payload, range(2, 11))
        state.seed = secrets.randbelow(2**31 - 1) + 1
        state.game = Game(state.seed, config_for(len(state.lineup)))
        return state

    def active(self, game, seat):
        return game.players[seat]["alive"]

    def connect(self, state):
        state.connect(state.game.header, lambda i: self.active(state.game, i))
        self.send(state)

    def send(self, state):
        state.send(state.game.state_text())

    def control(self, state, payload):
        if not self.active(state.game, state.human):
            return
        if payload.get("drop") is True:
            state.drop = True
            return
        direction = payload.get("direction")
        if not isinstance(direction, str) or direction not in DIRS:
            raise GameRuleError("请指定有效的移动方向")
        if payload.get("tap") is not True:
            state.direction = direction
        # Preserve short presses, including a reversal faster than one tick.
        if direction != "S":
            state.tap = direction

    def advance(self, state):
        game, me = state.game, state.human
        replies = state.receive()
        moves = [("S", 0)] * len(state.lineup)
        for seat, move in replies.items():
            moves[seat] = move
        if not self.active(game, me):
            game.step(moves, state.bots.keys() - replies.keys())
            return

        previous = game.snapshot()
        player = previous["players"][me]
        origin = player["x"], player["y"]
        can_drop = (sum(b["owner"] == me for b in game.bombs) < game.cfg.capacity
                    and all((b["x"], b["y"]) != origin for b in game.bombs))
        place = state.drop and can_drop
        # On placement only a newly pressed direction should move the human.
        direction = state.tap or ("S" if place else state.direction or "S")
        moves[me] = (direction, int(place))
        frame = game.step(moves, state.bots.keys() - replies.keys())
        state.message = feedback(game, previous, frame, me, direction)

    def scores(self, state):
        result = state.game.result()
        return {key: result[key] for key in ("ranks", "points", "kill_points", "survival_points")}

    def position(self, state):
        game = state.game
        return dict(config=asdict(game.cfg), frame=game.snapshot(), **self.scores(state))


def feedback(game, previous, frame, seat, direction):
    player = frame["players"][seat]
    x, y = player["x"], player["y"]
    if player["reason"] == "shrink":
        return "被收缩的边界淘汰"
    if player["reason"] == "blast":
        turn = player["death_turn"]
        hits = []
        for owner, expiry in game.flame_sources[x, y].items():
            if expiry >= turn:
                who = "自己" if owner == seat else f"P{owner + 1}"
                what = "残留火焰" if expiry < turn + game.cfg.flame_turns - 1 else "炸弹"
                hits.append(who + "的" + what)
        return "被" + "、".join(hits) + "击中"

    before = previous["players"][seat]
    if direction == "S" or (x, y) != (before["x"], before["y"]):
        return ""
    dx, dy = DIRS[direction]
    if frame["board"][y + dy][x + dx] == "#":
        return "墙壁挡路"
    if previous["board"][y + dy][x + dx] == "+":
        return "木箱挡路"
    if any(e["type"] == "blocked" and e["player"] == seat for e in frame["events"]):
        return "与其他选手抢格"
    return "炸弹挡路，离开后不能走回"


def create_engine():
    return BombArena()
