import re

from .rules import Game
from .session import Arena


def orders(game, line):
    words = line.partition("#")[0].split()
    if len(words) != 4 or words[0] != str(game.turn + 1):
        return ["S"] * 3
    if any(not re.fullmatch(r"S|F?[UDLR]", cmd) and not (i == 0 and re.fullmatch(r"[UDLR]{2}", cmd))
           for i, cmd in enumerate(words[1:])):
        return ["S"] * 3
    return words[1:]


class TankArena(Arena):
    key = "plugin-tank-ai"
    name = "坦克大战 · AI 对战"
    max_players = 3
    roles = ("快速型", "火力型", "装甲型")
    interval = 8

    def prepare(self, state):
        return Game(state.seed)

    def lineup(self, state, active):
        programs = dict(enumerate(state.opponents, start=1))
        if any(pid not in active for pid in state.seats):
            programs[0] = state.ally
        return programs

    def encode(self, game, seat, first):
        return f"SEAT {seat} BUDGET wall 1\n{game.text}" if first else game.block

    def advance(self, game, humans, replies):
        commands = [orders(game, replies.get(i, "")) for i in range(2)]
        for i, pad in humans.items():
            direction, action = pad.read()
            if action == "main":
                cmd = "F" + pad.face
            elif i == 0 and direction != "S" and action == "alt":
                cmd = direction * 2
            else:
                cmd = direction
            commands[0][i] = cmd
        game.step(commands)

    def position(self, game):
        return game.frame


def create_engine():
    return TankArena()
