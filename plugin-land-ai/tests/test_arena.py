import json
import os
import pickle
import platform
import time
from pathlib import Path

import pytest

from backend.app.games.plugin_api import ArcadePlayer, ArcadeRoom, GameRuleError
from backend.app.games.plugins import validate_game_plugins

KEY = "plugin-land-ai"
ROOT = Path(__file__).resolve().parents[1]
BOT = "anchor-greedy"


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
    assert len(roster) == 15
    assert set(roster) == {p.stem for p in (ROOT / "backend/bots").glob("*.cpp")}
    other = ArcadePlayer("other", "visitor", "观众", "hash", 1)
    with pytest.raises(GameRuleError):
        engine.act(room, other, "challenge", {"opponents": [BOT]})
    for opponents in [[], ["../outside"], [BOT] * 3, [None], list(roster)[:2]]:
        with pytest.raises(GameRuleError):
            engine.act(room, room.host, "challenge", {"opponents": opponents})
    for seat in (True, -1, 2):
        with pytest.raises(GameRuleError):
            engine.act(room, room.host, "challenge", {"opponents": [BOT], "seat": seat})
    assert room.state.stage == "select"
    assert engine.prepare({"opponents": [BOT], "seat": 1}).lineup == [BOT, "human"]
    assert len(engine.prepare({"opponents": list(roster)[:3]}).lineup) == 4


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


def test_no_reversal_and_area_ranking(arena):
    engine, _ = arena
    state = engine.prepare({"opponents": [BOT]})
    game = state.game
    direction = game.dir[0]
    engine.control(state, {"direction": dict(U="D", D="U", L="R", R="L")[direction]})
    engine.advance(state)
    assert game.dir[0] == direction
    assert engine.scores(state)["ranks"] == [1, 1]
    game.owner[0] = 0
    assert engine.scores(state)["ranks"] == [1, 2]
