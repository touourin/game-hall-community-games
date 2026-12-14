import secrets

from backend.app.games.plugin_api import GameRuleError

from .rules import DIRS, Game, config_for, make_start
from .session import Arena, selection


class LandArena(Arena):
    key = "plugin-land-ai"
    name = "圈地 · AI 对战"
    interval = 4  # four 40 ms server ticks

    def prepare(self, payload):
        state = selection(payload, (2, 4))
        state.seed = secrets.randbelow(999000) + 1000
        config = config_for(len(state.lineup))
        state.game = Game(config, *make_start(state.seed, config))
        return state

    def active(self, game, seat):
        return not game.out[seat]

    def connect(self, state):
        game = state.game

        def header(seat):
            head = f"INIT\n{game.W} {game.H} {game.cfg['max_turns']} {game.N} {seat} 50 2000\n"
            return head + "".join(f"SPAWN {j} {x} {y}\n" for j, (x, y) in enumerate(game.spawns))

        state.connect(header, lambda i: self.active(game, i))
        self.send(state)

    def send(self, state):
        state.send(state.game.state_text(state.game.turn))

    def control(self, state, payload):
        direction = payload.get("direction")
        if not isinstance(direction, str) or direction not in DIRS:
            raise GameRuleError("请指定一个移动方向")
        state.tap = direction

    def advance(self, state):
        game = state.game
        moves = [None] * game.N
        moves[state.human] = state.tap or None
        replies = state.receive()
        for seat, bot in state.bots.items():
            if seat in replies:
                moves[seat] = replies[seat]
                continue
            state.errors[seat] = state.errors.get(seat, 0) + 1
            if state.errors[seat] >= 10 or bot.process.poll() is not None:
                game.eliminate(seat)
                state.message = f"P{seat + 1} 响应异常，已离场"
        if game.N == 2 and any(game.out):
            return
        frame = game.step(moves)
        for event in frame["events"]:
            if event["player"] != state.human:
                continue
            if event["type"] == "capture":
                state.message = f"成功圈地 +{event['cells']} 格"
            else:
                reason = {"wall": "撞墙", "head": "迎面相撞", "self": "碰到自己的轨迹",
                          "cut": "轨迹被切断"}[event["reason"]]
                state.message = reason + "，已重生"

    def scores(self, state):
        game = state.game
        areas = game.areas()
        effective = [-1 if out else area for area, out in zip(areas, game.out)]
        ranks = [1 + sum(value > area for value in effective) for area in effective]
        return dict(areas=areas, ranks=ranks, kills=game.kills.copy(), deaths=game.deaths.copy(),
                    out=game.out.copy())

    def position(self, state):
        game = state.game
        scores = self.scores(state)
        frame = dict(
            owners="".join(".0123"[owner + 1] for owner in game.owner),
            trails=[path.copy() for path in game.trails],
            pos=[[x, y, d] for (x, y), d in zip(game.pos, game.dir)],
            players=[dict(out=out) for out in game.out],
        )
        return dict(config=dict(game.cfg), spawns=game.spawns.copy(), frame=frame, **scores)


def create_engine():
    return LandArena()
