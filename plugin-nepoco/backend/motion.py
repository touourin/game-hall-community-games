"""Authoritative four-way navigation and articulated motion timelines."""

from __future__ import annotations

from heapq import heappop, heappush
from itertools import count
from math import dist, floor

from backend.app.games.plugin_api import GameRuleError

STEP, PIVOT, SIT = .256, .26, .86
AXES = ((1, 0), (0, 1), (-1, 0), (0, -1))
SEATS = ((6, 3), (9, 3), (6, 6), (9, 6))
AISLES = dict(zip(SEATS, ((5, 3), (10, 3), (5, 6), (10, 6))))
FURNITURE = {
    *((x, y) for x in range(5, 11) for y in (4, 5)),
    *((0, y) for y in range(5)), *((x, 0) for x in range(12, 19)),
    (2, 9), (2, 10), (3, 10), (18, 8), (18, 9),
}
FIXTURES = {
    "calendar": ((0, 6), (1, 6), (0, 5), (0, 7), (1, 5)),
    "board": ((1, 4), (1, 3), (1, 5), (2, 4), (2, 3)),
    "door": ((0, 8), (0, 9), (1, 8), (0, 7), (1, 7)),
}
SPAWNS = ((13, 4), (4, 7), (11, 2), (12, 7), (4, 2), (3, 5), (15, 4))


def point(p):
    return p["x"], p["y"]


def xy(p):
    return {"x": p[0], "y": p[1]}


def placed(p, now):
    return {**xy(p), "dir": 1, "seat": -1, "at": now, "epoch": 0, "duration": 0, "moves": []}


def clear(p):
    return 0 <= p[0] < 20 and 0 <= p[1] < 12 and p not in FURNITURE


def heading(a, b):
    return 0 if a[0] < b[0] else 1 if a[1] < b[1] else 2 if a[0] > b[0] else 3


def manhattan(a, b):
    return abs(a[0] - b[0]) + abs(a[1] - b[1])


def path_to(start, end, blocked):
    """Preserve the sample's corner penalty, axis order and chair approach."""
    def can_approach(seat, p):
        aisle = AISLES[seat]
        return p == aisle or (aisle in blocked and seat[1] == p[1])

    counter = count()
    costs = {}
    queue = [(manhattan(start, end), 0, next(counter), -1, [start])]
    while queue:
        _, negative, _, direction, path = heappop(queue)
        here = path[-1]
        if here == end:
            return path
        for d, (dx, dy) in enumerate(AXES):
            nxt = here[0] + dx, here[1] + dy
            if nxt in blocked or not clear(nxt):
                continue
            if nxt in AISLES and (nxt != end or not can_approach(nxt, here)):
                continue
            if here in AISLES and not can_approach(here, nxt):
                continue
            cost = -negative + 100 + (0 if direction in (-1, d) else 17)
            if cost >= costs.get((nxt, d), 10**9):
                continue
            costs[nxt, d] = cost
            heappush(queue, (cost + 100 * manhattan(nxt, end), -cost, next(counter), d, path + [nxt]))
    return None


def busy(p, now):
    return now < p["at"] + p["duration"] * 1000


def part(p, now):
    elapsed = max(0, (now - p["at"]) / 1000)
    move = next((m for m in p["moves"] if elapsed < m["start"] + m["len"] - 1e-9), None)
    return elapsed, move


def current_cell(p, now):
    elapsed, move = part(p, now)
    if not move:
        return point(p)
    if move["kind"] != "walk":
        return point(move["p"])
    distance = (elapsed - move["start"] + move["offset"]) / STEP / 2
    path = move["path"]
    return point(path[min(len(path) - 1, floor(distance + .25))])


def redirect(previous, end, seat, direction, blocked, now):
    elapsed, old = part(previous, now)
    result = placed(end, now)
    result.update(seat=seat, epoch=previous["epoch"] + elapsed)
    cursor, yaw = point(previous), previous["dir"]

    def append(kind, length, **params):
        if length > .000001:
            result["moves"].append({"kind": kind, "len": length, "start": result["duration"], **params})
        result["duration"] += max(0, length)

    def turn(to):
        nonlocal yaw
        while yaw != to:
            delta = (to - yaw + 2) % 4 - 2
            target = (yaw - 1) % 4 if delta == -2 else to
            append("turn", PIVOT, p=xy(cursor), cut=0, to=target, **{"from": yaw})
            yaw = target

    def walk(path, offset=0):
        nonlocal cursor, yaw
        if len(path) > 1:
            append("walk", (len(path) * 2 - 1) * STEP - offset, path=list(map(xy, path)), offset=offset)
            cursor, yaw = path[-1], heading(path[-2], path[-1])

    def settle(start, finish, typing=0):
        append("sit" if finish else "stand", SIT * abs(finish - start),
               p=xy(cursor), dir=yaw, typing=typing, **{"from": start})

    # Complete the weight transfer already in progress, even after a redirect.
    seated = False
    if old and old["kind"] == "walk":
        cut = elapsed - old["start"] + old["offset"]
        i = floor(cut / STEP)
        path = list(map(point, old["path"]))
        n = min(len(path) - 1, i // 2 + 1)
        if n < len(path) - 1 and i % 2 and heading(path[n - 1], path[n]) != heading(path[n], path[n + 1]):
            n += 1
        walk(path[:n + 1], cut)
    elif old and old["kind"] == "turn":
        cursor, yaw = point(old["p"]), old["to"]
        cut = old["cut"] + elapsed - old["start"]
        append("turn", PIVOT - cut, p=xy(cursor), cut=cut, to=yaw, **{"from": old["from"]})
    elif old or previous["seat"] >= 0:
        amount, typing = 1, elapsed - previous["duration"]
        if old:
            cursor, yaw = point(old["p"]), old["dir"]
            phase = (elapsed - old["start"]) / old["len"]
            amount = old["from"] * (1 - phase) + (phase if old["kind"] == "sit" else 0)
            typing = 0
        seated = seat >= 0 and cursor == end
        settle(amount, int(seated), typing)

    route = path_to(cursor, end, blocked)
    if not route:
        return None
    if len(route) > 1:
        turn(heading(*route[:2]))
    if cursor in AISLES and cursor != end:
        result.update(leaving=SEATS.index(cursor), release=now + (result["duration"] + 1.5 * STEP) * 1000)
    elif previous.get("release", 0) > now:
        result.update(leaving=previous["leaving"], release=previous["release"])
    walk(route)
    if seat >= 0 and not seated:
        turn(1 if end[1] == 3 else 3)
        settle(0, 1)
    elif direction is not None:
        turn(direction)
    result["dir"] = yaw
    # Use one microsecond precision before both the first ack and the JSON round trip.
    for segment in [result, *result["moves"]]:
        for key, value in segment.items():
            if isinstance(value, float):
                segment[key] = round(value, 6)
    return result


def move(prev, others, target, now, online=None):
    if not isinstance(target, dict) or not isinstance(target.get("kind"), str):
        raise GameRuleError("请选择办公室内的目标。")
    kind = target["kind"]
    blocked = {point(p) for p in others.values()} | {current_cell(p, now) for p in others.values()}
    seat, peer, direction = -1, None, None
    if kind == "seat":
        i = target.get("i")
        if type(i) is not int or not 0 <= i < len(SEATS):
            raise GameRuleError("请选择有效工位。")
        if any(p["seat"] == i or (p.get("leaving") == i and p["release"] > now) for p in others.values()):
            raise GameRuleError("这个工位已有人了，请换一把椅子。")
        if prev["seat"] == i:
            if busy(prev, now):
                raise GameRuleError("正在前往这个工位。")
            x, y = SEATS[i]
            choices = (AISLES[x, y], (2 * x - AISLES[x, y][0], y))
        else:
            seat, choices = i, (SEATS[i],)
    elif kind == "floor":
        x, y = target.get("x"), target.get("y")
        if type(x) is not int or type(y) is not int or not clear((x, y)) or (x, y) in AISLES:
            raise GameRuleError("请选择可走的位置。")
        choices = ((x, y),)
    elif kind == "peer":
        uid = target.get("uid")
        if not isinstance(uid, str) or uid not in others:
            raise GameRuleError("同事已经离开，可以在公告板上找到对方。")
        peer = x, y = point(others[uid])
        choices = sorted(((x + dx, y + dy) for dx, dy in AXES), key=lambda p: dist(p, point(prev)))
    elif kind in FIXTURES:
        choices, direction = FIXTURES[kind], 2
    else:
        raise GameRuleError("请选择有效的目标。")
    obstacles = [blocked]
    # Only yield an offline standing tile when it would trap a colleague.
    # It can be crossed, never occupied. Chairs always remain reserved.
    if online is not None:
        yielding = {point(p) for uid, p in others.items()
                    if uid not in online and p["seat"] < 0 and not busy(p, now)}
        if yielding:
            obstacles.append(blocked - yielding)
            if kind == "seat" and seat < 0:
                choices += tuple((prev["x"] + dx, prev["y"]) for dx in (-2, 2))
    for avoid in obstacles:
        for dest in choices:
            if dest in blocked or not clear(dest) or (seat < 0 and dest in AISLES):
                continue
            result = redirect(prev, dest, seat, heading(dest, peer) if peer else direction, avoid, now)
            if result:
                result["target"] = kind
                if peer:
                    result["peer"] = target["uid"]
                return result
    raise GameRuleError("暂时走不到这里，请换个位置。")
