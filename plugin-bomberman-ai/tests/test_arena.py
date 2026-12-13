import json
import os
import pickle
import platform
import time
from pathlib import Path

import pytest

from backend.app.games.plugin_api import ArcadePlayer, ArcadeRoom, GameRuleError
from backend.app.games.plugins import validate_game_plugins

KEY = "plugin-bomberman-ai"
ROOT = Path(__file__).resolve().parents[1]
BOT = "base"


@pytest.fixture(scope="module")
def factory():
    # Other plugin tests reload the dynamic packages. Use the current factory
    # so Redis serialization sees the same classes as the plugin loader.
    return next(p.registration.engine_factory for p in validate_game_plugins()
                if p.registration.key == KEY)


@pytest.fixture
def arena(factory):
    engine = factory()
    host = ArcadePlayer("host", "account", "测试", "hash", 0)
    room = ArcadeRoom("TEST", KEY, host.id, [host], engine.initial_state())
    engine.start(room)
    return engine, room


def test_selection_and_identity(arena):
    engine, room = arena
    roster = engine.view(room, room.host)["roster"]
    assert len(roster) == 13
    assert set(roster) == {p.stem for p in (ROOT / "backend/bots").glob("*.cpp")}
    other = ArcadePlayer("other", "visitor", "观众", "hash", 1)
    with pytest.raises(GameRuleError):
        engine.act(room, other, "challenge", {"opponents": [BOT]})
    for opponents in [[], ["../outside"], [BOT] * 3, [None], list(roster)[:10]]:
        with pytest.raises(GameRuleError):
            engine.act(room, room.host, "challenge", {"opponents": opponents})
    for seat in (True, -1, 2):
        with pytest.raises(GameRuleError):
            engine.act(room, room.host, "challenge", {"opponents": [BOT], "seat": seat})
    assert room.state.stage == "select"
    assert engine.prepare({"opponents": [BOT], "seat": 1}).lineup == [BOT, "human"]
    assert len(engine.prepare({"opponents": list(roster)[:9]}).lineup) == 10


def test_native_opponent_and_room_recovery(arena):
    engine, room = arena
    build = ROOT / "backend/bin" / platform.system().lower()
    if not (build / (BOT + (".exe" if os.name == "nt" else ""))).is_file():
        pytest.skip("Run python build_bots.py to include native integration")
    engine.act(room, room.host, "challenge", {"opponents": [BOT]})
    bot = room.state.bots[1]
    try:
        engine.act(room, room.host, "input", {"direction": "R"})
        assert "tap" not in engine.view(room, room.host)
        with pytest.raises(GameRuleError):
            engine.act(room, room.host, "challenge", {"opponents": [BOT]})
        deadline = time.monotonic() + 3
        while bot.responses.empty() and time.monotonic() < deadline:
            time.sleep(.01)
        assert not bot.responses.empty()
        for _ in range(75):
            engine.tick(room)
        assert room.state.game.turn == 1 and engine.active(room.state.game, 1)
        room.host.connected = False
        assert engine.tick(room) and room.state.stage == "paused"
        restored = pickle.loads(pickle.dumps(room))
        assert not restored.state.bots
        assert restored.state.game.turn == 1
        json.dumps(engine.record_state(restored))
        room.state.delay = 1
        engine.tick(room)
        assert not room.state.bots
        restored.host.connected = True
        engine.act(restored, restored.host, "resume", {})
        engine.tick(restored)
        assert restored.state.bots[1].process.pid != bot.process.pid
        restored.state.bots[1].close()
    finally:
        bot.close()


def test_drop_brakes_held_key_and_allows_immediate_reverse(arena):
    engine, _ = arena
    for simultaneous in (False, True):
        state = engine.prepare({"opponents": [BOT]})
        game = state.game
        game.players[0].update(x=2, y=1)
        game.board[1][1:4] = list("...")
        state.direction = "R"
        engine.control(state, {"drop": True})
        if simultaneous:
            engine.control(state, {"direction": "L"})
        engine.advance(state)
        assert game.bombs[0]["x"] == 2
        assert game.players[0]["x"] == (1 if simultaneous else 2)
        if not simultaneous:
            state.drop = False
            engine.control(state, {"direction": "L"})
            engine.advance(state)
            assert game.players[0]["x"] == 1


def test_crate_stops_fire_but_its_cell_burns_next_turn(arena):
    engine, _ = arena
    state = engine.prepare({"opponents": [BOT]})
    game = state.game
    game.players[0].update(x=4, y=1)
    game.players[1].update(x=11, y=11)
    game.board[1][1:6] = list("..+..")
    game.bombs = [dict(id=1, owner=1, x=2, y=1, explode_at=0)]
    engine.advance(state)
    assert game.players[0]["alive"] and (4, 1) not in game.flames
    engine.control(state, {"direction": "L"})
    engine.advance(state)
    assert not game.players[0]["alive"]
    assert "P2的残留火焰" in state.message
