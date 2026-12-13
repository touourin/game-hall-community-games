from .rules import Game
from .session import Arena, ROOT

VECTORS = {"S": (0, 0), "U": (0, -1), "D": (0, 1), "L": (-1, 0), "R": (1, 0),
           "UL": (-1, -1), "UR": (1, -1), "DL": (-1, 1), "DR": (1, 1)}
PARTNERS = {path.stem.removesuffix(".partner") for path in (ROOT / "bots").glob("*.partner.cpp")}


class MatchGame(Game):
    @property
    def turn(self):
        return self.t

    @property
    def done(self):
        return self.over


def player_action(game, unit, pad):
    direction, button = pad.read()
    x, y = VECTORS[direction]
    # Counter-steer using legal acceleration rather than modifying physics.
    ax = x * 400 - game.pvx[unit]
    ay = y * 400 - game.pvy[unit]
    kx = ky = 0
    if button == "main":
        if direction == "S":
            kx, ky = game.W - game.bx, game.H // 2 - game.by
        else:
            kx, ky = 800 * x, 800 * y
    elif button == "alt":
        mate = unit ^ 1
        kx, ky = game.px[mate] - game.bx, game.py[mate] - game.by
    return ax, ay, kx, ky, 0


class SoccerArena(Arena):
    key = "plugin-soccer-ai"
    name = "足球 · AI 对战"
    max_players = 2
    roles = ("前场", "后场")
    interval = 3

    def prepare(self, state):
        return MatchGame(seed=state.seed)

    def lineup(self, state, active):
        rival = state.opponents[0]
        programs = {2: rival, 3: rival + ".partner" if rival in PARTNERS else rival}
        for i, pid in enumerate(state.seats):
            if pid not in active:
                programs[i] = state.ally
        return programs

    def encode(self, game, seat, first):
        header = ("SOCCER2V2 1\n12000 8000 2000 1000 300 150\n40 9 10 97 100\n"
                  f"800 500 5\n4 5 1 2 1 2\n1200 300 255\n{seat % 2} 10 1000\n") if first else ""
        obs = game.observe(seat)
        rows = [(game.t, obs["left"], obs["me_score"], obs["opp_score"], obs["mate_msg"]),
                obs["ball"], *obs["pl"]]
        return header + "".join(" ".join(map(str, row)) + "\n" for row in rows)

    def advance(self, game, humans, replies):
        moves = [(0, 0, 0, 0, 0)] * 4
        for seat, reply in replies.items():
            try:
                values = tuple(map(int, reply.split()))
            except ValueError:
                continue
            if len(values) == 5 and all(abs(x) <= 10**9 for x in values):
                moves[seat] = values
        for i, pad in humans.items():
            moves[i] = player_action(game, i, pad)
        game.step(moves)

    def position(self, game):
        return dict(ball=[game.bx, game.by], units=[
            dict(pos=[game.px[i], game.py[i]], cd=game.cd[i]) for i in range(4)
        ], reset=game.last_kick_t == game.t and game.bvx == game.bvy == 0)


def create_engine():
    return SoccerArena()
