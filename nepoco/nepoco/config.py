from __future__ import annotations

import os
from dataclasses import dataclass
from pathlib import Path
from zoneinfo import ZoneInfo


PACKAGE_DIR = Path(__file__).resolve().parent
PROJECT_DIR = PACKAGE_DIR.parent


@dataclass(frozen=True)
class Settings:
    database_path: Path = PROJECT_DIR / "data" / "nepoco.sqlite3"
    web_dir: Path = PROJECT_DIR / "web"
    admin_token: str = ""
    timezone_name: str = "Asia/Taipei"
    world_columns: int = 20
    world_rows: int = 12
    tile_width: int = 32
    tile_height: int = 16
    simulation_hz: int = 20
    broadcast_hz: int = 10
    movement_tiles_per_second: float = 2.2
    position_flush_seconds: float = 3.0
    movement_action_interval_seconds: float = 0.05

    @property
    def timezone(self) -> ZoneInfo:
        return ZoneInfo(self.timezone_name)

    @classmethod
    def from_env(cls) -> "Settings":
        for key in ("DATABASE_PATH", "WEB_DIR", "ADMIN_TOKEN", "TIMEZONE"):
            if f"CODEX_V0_{key}" in os.environ and f"NEPOCO_{key}" not in os.environ:
                raise RuntimeError(f"Rename CODEX_V0_{key} to NEPOCO_{key} before starting.")

        path = Path(os.getenv("NEPOCO_DATABASE_PATH", cls.database_path)).expanduser()
        legacy = path.with_name("codex-v0.sqlite3")
        if path == legacy or (not path.exists() and legacy.exists()):
            raise RuntimeError(
                "Migrate the existing database to nepoco.sqlite3 and check "
                "NEPOCO_DATABASE_PATH before starting."
            )
        return cls(
            database_path=path,
            web_dir=Path(os.getenv("NEPOCO_WEB_DIR", cls.web_dir)).expanduser(),
            admin_token=os.getenv("NEPOCO_ADMIN_TOKEN", cls.admin_token),
            timezone_name=os.getenv("NEPOCO_TIMEZONE", cls.timezone_name),
        )
