"""Use the tournament map generator, simultaneous turn resolver and tie breakers."""
import ctypes
import os
from functools import lru_cache

from backend.app.games.plugin_api import GameRuleError

from .session import BIN


@lru_cache(maxsize=1)
def referee():
    path = BIN / ("referee.dll" if os.name == "nt" else "referee.so")
    try:
        resolve = ctypes.CDLL(str(path)).referee
    except (OSError, AttributeError) as error:
        raise GameRuleError("未找到坦克裁判，请检查服务端构建") from error
    resolve.argtypes = [ctypes.c_uint, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p,
                        ctypes.c_char_p, ctypes.c_size_t]
    resolve.restype = ctypes.c_int
    return resolve


class Game:
    def __init__(self, seed):
        self.seed = seed
        self.position = None
        self.resolve()
        self.frame["faces"] = list("UUUDDD")

    def resolve(self, allies=None, rivals=None):
        buffer = ctypes.create_string_buffer(32768)
        error = referee()(self.seed, self.position, allies, rivals, buffer, len(buffer))
        if error:
            raise GameRuleError("裁判未接受本回合，可重试")
        state, _, events = buffer.value.partition(b"END\n")
        self.position = state + b"END\n"
        self.text = self.position.decode("ascii")
        self.block = self.text[self.text.index("TURN "):]
        lines = self.block.splitlines()
        turn = lines[0].split()
        self.turn, self.done, self.winner = int(turn[1]), turn[2] == "1", int(turn[3])
        self.score = list(map(int, lines[1].split()[1:]))
        board = lines[lines.index("MAP") + 1:lines.index("TANKS 6")]
        units, shots, stars, impacts = [], [], [], []
        for line in lines:
            row = line.split()
            if row[0] == "T":
                _, x, y, hp, level, alive, respawn, last = map(int, row[1:])
                units.append(dict(pos=[x, y] if alive else None, hp=hp, level=level,
                                  respawn=respawn, last=last))
            elif row[0] == "B":
                shots.append([int(row[1]), int(row[2]), row[3], int(row[4])])
            elif row[0].isdigit():
                stars.append(list(map(int, row)))
        for line in events.decode("ascii").splitlines():
            item = line.split()
            if item[0] == "hit":
                impacts.append([int(item[3]), int(item[4])])
            elif item[0] == "wall":
                impacts.append([int(item[1]), int(item[2])])
            elif item[0] == "base_hit":
                impacts.append([7, 0 if item[1] == "1" else 14])
        self.frame = dict(board=board, units=units, shots=shots, stars=stars, impacts=impacts)

    def step(self, commands):
        lines = [f"{self.turn + 1} {' '.join(side)}".encode("ascii") for side in commands]
        faces = self.frame["faces"].copy()
        self.resolve(*lines)
        for i, cmd in enumerate(commands[0] + commands[1]):
            if cmd != "S" and self.frame["units"][i]["pos"]:
                faces[i] = cmd[-1]
        self.frame["faces"] = faces
