"""Exercise the plugin through the public SDK, without a live lobby."""

from datetime import datetime
from importlib import import_module
from itertools import product
from types import SimpleNamespace

import pytest

from backend.app.games.plugin_api import GameRuleError, Resident

office = import_module("game-hall-community-games.plugin-nepoco.backend.plugin")
motion = import_module(office.__package__ + ".motion")
look = dict.fromkeys(office.LOOK, 0)


def test_all_looks_and_invalid_variants():
    variants = product(*(range(n) for n in office.LOOK.values()))
    assert sum(office.character(dict(zip(look, v)))["look"] == dict(zip(look, v)) for v in variants) == 4320
    for invalid in (None, {}, {**look, "role": 0}, {**look, "hair": True}, {**look, "coat": -1},
                    {**look, "skin": 6}, {**look, "dye": 6}, {**look, "cloth": "3"}):
        with pytest.raises(GameRuleError):
            office.character(invalid)


@pytest.mark.parametrize("payload", [
    {"kind": "seat", "i": True}, {"kind": "seat", "i": -1}, {"kind": "seat", "i": 4},
    {"kind": "floor", "x": 6, "y": 4}, {"kind": "floor", "x": 6, "y": 3},
    {"kind": "floor", "x": 21, "y": 1}, {"kind": "floor", "x": 1.0, "y": 1},
    {"kind": "peer", "uid": "absent"}, {"kind": []}, {"x": 1, "y": 3},
])
def test_blocked_or_invalid_target(payload):
    with pytest.raises(GameRuleError):
        motion.move(motion.placed((8, 2), 100), {}, payload, 200)


def test_four_occupied_chairs_and_timed_release():
    peers = {}
    for i, seat in enumerate(motion.SEATS):
        route = motion.move(motion.placed(motion.SPAWNS[i], 0), peers, {"kind": "seat", "i": i}, 1)
        assert motion.point(route) == seat
        assert route["moves"][-1]["kind"] == "sit" and route["moves"][-1]["len"] == .86
        for segment in route["moves"]:
            if segment["kind"] != "walk":
                continue
            cells = list(map(motion.point, segment["path"]))
            assert all(motion.manhattan(a, b) == 1 for a, b in zip(cells, cells[1:]))
            assert all(motion.clear(p) and p not in motion.SEATS for p in cells[:-1])
            assert cells[-2] == motion.AISLES[seat]
            assert segment["len"] == pytest.approx((2 * len(cells) - 1) * .256)
        peers[i] = route

    for i, route in peers.items():
        others = {j: p for j, p in peers.items() if j != i}
        target = {"kind": "seat", "i": i}
        visitor = motion.placed((13, 6), 0)
        with pytest.raises(GameRuleError, match="已有人"):
            motion.move(visitor, peers, target, 100_000, frozenset())
        standing = motion.move(route, others, target, 100_000)
        assert standing["seat"] == -1 and standing["moves"][0]["kind"] == "stand"
        with pytest.raises(GameRuleError, match="已有人"):
            motion.move(visitor, {i: standing}, target, 100_001)
        assert motion.move(visitor, {i: standing}, target, 110_000)["seat"] == i


def test_offline_neighbors_cannot_trap_an_occupant():
    p = motion.move(motion.placed((4, 3), 0), {}, {"kind": "seat", "i": 0}, 1)
    blocked = {"left": motion.placed((5, 3), 0), "right": motion.placed((7, 3), 0)}
    route = motion.move(p, blocked, {"kind": "seat", "i": 0}, 99_000, frozenset())
    assert motion.point(route) not in {(5, 3), (7, 3)} and route["seat"] == -1


def test_mid_step_and_mid_sit_redirects_keep_the_original_pose():
    route = motion.move(motion.placed((12, 2), 0), {}, {"kind": "seat", "i": 0}, 1)
    for segment in route["moves"]:
        now = round(1 + 1000 * (segment["start"] + segment["len"] / 2))
        redirect = motion.move(route, {}, {"kind": "board"}, now)
        start = redirect["moves"][0]
        assert redirect["target"] == "board"
        if segment["kind"] == "walk":
            assert start["offset"] == pytest.approx((now - 1) / 1000 - segment["start"])
            assert motion.current_cell(redirect, now) == motion.current_cell(route, now)
        if segment["kind"] == "sit":
            assert start["kind"] == "stand" and start["from"] == pytest.approx(.5)
        assert all(m["len"] > 0 for m in redirect["moves"])


def test_beijing_midnight_and_offline_cards(monkeypatch):
    game = office.create_engine()
    now = int(datetime(2027, 1, 1, tzinfo=office.BEIJING).timestamp() * 1000) - 1
    monkeypatch.setattr(office, "now_ms", lambda: now)
    people = {k: Resident(k, k, "original", office.character(look), 1) for k in "abc"}
    ctx = SimpleNamespace(me=people["a"], group={"members": list(people)}, online=frozenset(),
                          member=people.__getitem__, save=lambda p: None, spaces={})
    recipients = {"uid": "b"}

    def apply(action, **payload):
        return game.command(ctx, action, payload)

    for person in people.values():
        person.data["pos"] = motion.placed((3, 2), now)
    apply("move", kind="calendar")
    with pytest.raises(GameRuleError, match="请先走到日历"):
        apply("check")
    people["a"].data["pos"]["at"] -= 30_000
    apply("check")
    balance = people["a"].data["balance"]
    assert balance in office.WHEEL and people["a"].data["check"] == "2026-12-31"
    with pytest.raises(GameRuleError, match="领过"):
        apply("check")
    for user in "ac":
        ctx.me = people[user]
        apply("move", kind="board")
        ctx.me.data["pos"]["at"] -= 30_000
        apply("give", **recipients)
        with pytest.raises(GameRuleError, match="送出"):
            apply("give", **recipients)
    ctx.me = people["b"]
    assert game.snapshot(ctx)["users"]["b"]["unread"] == 2
    assert apply("read") == 2 and apply("read") == 0
    now += 1
    ctx.me = people["a"]
    apply("give", **recipients)
    assert people["b"].data["cards"] == 3
    apply("move", kind="calendar")
    now += 30_000
    apply("check")
    assert ctx.me.data["balance"] == balance + ctx.me.data["reward"]
    assert ctx.me.data["check"] == "2027-01-01"
