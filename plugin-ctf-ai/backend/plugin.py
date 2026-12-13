from .rules import Game, MOVES, TEXT_MOVES, distance
from .session import Arena


def player_order(game, i, pad):
    direction, button = pad.read()
    move = TEXT_MOVES[direction]
    unit = game.units[i]
    order = dict(id=i, move=move, act="pickup")
    if button == "alt":
        order["act"] = "drop"
    elif button == "main" and unit["pos"] and unit["flag"] is None:
        x, y = unit["pos"]
        dx, dy = MOVES[move]
        origin = (x + dx, y + dy)
        if origin in game.walls:
            origin = (x, y)
        targets = [u for u in game.units if u["team"] != 0 and u["pos"]]
        if targets:
            # Target using only the pre-move observation. The referee still
            # checks actual range and cover after everyone's simultaneous move.
            def priority(u):
                return (not game.can_attack(origin, u["pos"]), distance(origin, u["pos"]),
                        u["flag"] is None, u["hp"])
            order.update(act="attack", target=min(targets, key=priority)["id"])
    return order


class FlagArena(Arena):
    key = "plugin-ctf-ai"
    name = "夺旗 · AI 对战"
    max_players = 3
    max_opponents = 14
    roles = ("一号位", "二号位", "三号位")
    interval = 8

    def prepare(self, state):
        return Game(1 + len(state.opponents), seed=state.seed)

    def lineup(self, state, active):
        programs = dict(enumerate(state.opponents, start=1))
        if any(pid not in active for pid in state.seats):
            programs[0] = state.ally
        return programs

    def encode(self, game, seat, first):
        if first:
            game._sent_init.discard(seat)
        return game.encode(seat)

    def advance(self, game, humans, replies):
        orders = {0: {"units": [{"id": i} for i in range(3)]}}
        for team, reply in replies.items():
            try:
                orders[team] = game.decode(team, reply)
            except ValueError:
                continue
        for i, pad in humans.items():
            orders[0]["units"][i] = player_order(game, i, pad)
        game.step(orders)

    def position(self, game):
        return dict(board=game.map_rows(), bases=game.base_center, spots=game.flag_spots,
                    units=[dict(pos=u["pos"], hp=u["hp"], flag=u["flag"], respawn=u["respawn_at"])
                           for u in game.units], flags=[f["pos"] for f in game.flags if f["pos"]],
                    attacks=[[e["unit"], e["target"]] for e in game.events if e["type"] == "attack"])

    def record_state(self, room):
        record = super().record_state(room)
        if room.state.game:
            record["flagSeed"] = str(room.state.game.flag_seed)
        return record


def create_engine():
    return FlagArena()
