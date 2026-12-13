import json
import os
import pickle
import platform
import time
from pathlib import Path

import pytest

from backend.app.games.plugin_api import ArcadePlayer, ArcadeRoom, GameRuleError
from backend.app.games.plugins import validate_game_plugins

KEY = "plugin-soccer-ai"
BACKEND = Path(__file__).resolve().parents[1] / "backend"
BASE = BACKEND / "bin" / platform.system().lower() / ("base.exe" if os.name == "nt" else "base")
native = pytest.mark.skipif(not BASE.exists(), reason="Build native programs with build_bots.py")


@pytest.fixture(scope="module")
def factory():
    return next(plugin.registration.engine_factory for plugin in validate_game_plugins()
                if plugin.registration.key == KEY)


def setup(factory, count):
    engine = factory()
    people = [ArcadePlayer(str(i), "account" + str(i), f"玩家{i}", "hash", i) for i in range(count)]
    room = ArcadeRoom("TEST", KEY, people[0].id, people, engine.initial_state())
    engine.start(room)
    return engine, room


def test_roster_and_team_authority(factory):
    engine, room = setup(factory, 2)
    roster = engine.view(room, room.host)["roster"]
    assert len(roster) == 13
    assert set(roster) == {p.stem.removesuffix(".partner") for p in (BACKEND / "bots").glob("*.cpp")}
    other = room.players[1]
    with pytest.raises(GameRuleError):
        engine.act(room, other, "challenge", {"opponents": ["base"]})
    for payload in ({"opponents": ["invalid"]}, {"opponents": []}, {"opponents": ["base", "base"]},
                    {"opponents": ["base"], "ally": "../outside"}):
        with pytest.raises(GameRuleError):
            engine.act(room, room.host, "challenge", payload)
    engine.act(room, other, "seat", {"unit": 0})
    assert engine.view(room, other)["unit"] == 0
    assert engine.view(room, room.host)["unit"] == 1
    assert room.state.stage == "select"


def resolve(engine, room):
    deadline = time.monotonic() + 4
    while any(bot.responses.empty() for bot in room.state.bots.values()):
        assert time.monotonic() < deadline
        time.sleep(.005)
    room.state.delay = 1
    assert engine.tick(room)
    assert room.state.stage == "active"


def close(room):
    for bot in room.state.bots.values():
        bot.close()
    room.state.bots.clear()


@native
def test_controls_and_recovery(factory):
    engine, room = setup(factory, 2)
    first, other = room.players[:2]
    engine.act(room, first, "challenge", {"opponents": ["base"]})
    state = room.state
    try:
        assert set(state.bots) == {2, 3}
        engine.act(room, first, "input", {"unit": 1, "direction": "R"})
        engine.act(room, other, "input", {"direction": "L"})
        with pytest.raises(GameRuleError):
            engine.act(room, first, "input", {"direction": "outside"})
        assert "pads" not in engine.view(room, other)
        for _ in range(3):
            resolve(engine, room)
            assert state.pads[0].direction == "R" and state.pads[1].direction == "L"
        engine.act(room, first, "input", {"direction": "L"})
        engine.act(room, first, "input", {"direction": "S"})
        assert state.pads[0].read() == ("L", "")
        assert state.pads[0].read() == ("S", "")
        assert state.pads[1].read() == ("L", "")
        rival = state.bots[2]
        other.connected = False
        engine.tick(room)
        assert 1 not in state.pads
        assert 1 in state.bots
        assert state.bots[2] is rival
        other.connected = True
        engine.tick(room)
        assert 1 not in state.bots
        assert state.bots[2] is rival
        engine.act(room, first, "pause", {})
        restored = pickle.loads(pickle.dumps(room))
        assert not restored.state.bots and not restored.state.pads
        assert restored.state.game.turn == 3
        try:
            engine.act(restored, restored.host, "resume", {})
            resolve(engine, restored)
            assert restored.state.game.turn == 4
            json.dumps(engine.record_state(restored))
        finally:
            close(restored)
    finally:
        close(room)


@native
def test_single_player_and_ai_teammates(factory):
    engine, room = setup(factory, 1)
    engine.act(room, room.host, "challenge", {"opponents": ["base"], "ally": "base"})
    state = room.state
    try:
        assert set(state.bots) == {1, 2, 3}
        engine.act(room, room.host, "input", {"direction": "S", "button": "main"})
        resolve(engine, room)
        frame = engine.view(room, room.host)["frame"]
        assert frame["units"][0]["cd"] == 5 and frame["ball"][0] > 6000
        room.host.connected = False
        assert engine.tick(room) and state.stage == "paused"
        state.delay = 1
        engine.tick(room)
        assert not state.bots
    finally:
        close(room)
