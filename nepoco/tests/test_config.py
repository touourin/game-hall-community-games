from pathlib import Path

import pytest

from nepoco.config import Settings


@pytest.fixture(autouse=True)
def clean_env(monkeypatch):
    for prefix in ("NEPOCO_", "CODEX_V0_"):
        for key in ("DATABASE_PATH", "WEB_DIR", "ADMIN_TOKEN", "TIMEZONE"):
            monkeypatch.delenv(prefix + key, raising=False)


def test_default_paths():
    settings = Settings.from_env()
    assert settings.database_path == Path(__file__).resolve().parents[1] / "data/nepoco.sqlite3"
    assert settings.web_dir == settings.database_path.parents[1] / "web"
    assert not settings.admin_token


def test_migrated_settings(monkeypatch, tmp_path):
    monkeypatch.setenv("NEPOCO_DATABASE_PATH", str(tmp_path / "custom.db"))
    monkeypatch.setenv("NEPOCO_WEB_DIR", str(tmp_path / "public"))
    monkeypatch.setenv("NEPOCO_ADMIN_TOKEN", "custom")
    monkeypatch.setenv("NEPOCO_TIMEZONE", "UTC")
    settings = Settings.from_env()
    assert settings.database_path == tmp_path / "custom.db"
    assert settings.web_dir == tmp_path / "public"
    assert settings.admin_token == "custom"
    assert settings.timezone_name == "UTC"


@pytest.mark.parametrize("key", ["DATABASE_PATH", "WEB_DIR", "ADMIN_TOKEN", "TIMEZONE"])
def test_unmigrated_environment_is_reported(monkeypatch, key):
    monkeypatch.setenv("CODEX_V0_" + key, "old-value")
    with pytest.raises(RuntimeError, match="NEPOCO_" + key) as error:
        Settings.from_env()
    assert "old-value" not in str(error.value)


def test_prevent_starting_with_empty_database(monkeypatch, tmp_path):
    original = tmp_path / "codex-v0.sqlite3"
    target = tmp_path / "nepoco.sqlite3"
    original.touch()
    monkeypatch.setenv("NEPOCO_DATABASE_PATH", str(target))
    with pytest.raises(RuntimeError, match="nepoco.sqlite3"):
        Settings.from_env()
    assert not target.exists()
    original.rename(target)
    assert Settings.from_env().database_path == target
