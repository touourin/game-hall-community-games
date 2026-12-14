"""Build arena rosters and native referees. No compiler runs during play."""
import argparse
import json
import os
import platform
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent
PLUGINS = ("plugin-land-ai", "plugin-bomberman-ai", "plugin-soccer-ai",
           "plugin-tank-ai", "plugin-ctf-ai")


def build(source: Path, destination: Path, backend: Path):
    suffix = ".exe" if os.name == "nt" else ""
    flags = ["-std=c++20", "-O2", "-s", "-I", str(backend)]
    if source == backend / "referee.cpp":
        suffix = ".dll" if os.name == "nt" else ".so"
        flags.extend(["-shared", "-fPIC"])
    elif (backend / "tank_main.cpp").exists():
        flags.append(str(backend / "tank_main.cpp"))
    if os.name == "nt":
        flags.append("-static")
    target = destination / (source.stem + suffix)
    with tempfile.TemporaryDirectory(dir=destination) as scratch:
        binary = Path(scratch) / target.name
        subprocess.run([os.environ.get("CXX", "g++"), *flags, str(source), "-o", str(binary)],
                       check=True)
        binary.replace(target)
    print(f"Built {target.name}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=ROOT)
    parser.add_argument("--jobs", type=int, default=2)
    parser.add_argument("--plugins", nargs="+", choices=PLUGINS, default=PLUGINS)
    args = parser.parse_args()
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        builds = []
        for plugin in args.plugins:
            backend = ROOT / plugin / "backend"
            roster = json.loads((backend / "roster.json").read_text(encoding="utf-8"))
            sources = {file.stem: file for file in (backend / "bots").glob("*.cpp")}
            players = {key.removesuffix(".partner") for key in sources}
            if not roster or set(roster) != players or not set(roster) <= sources.keys():
                raise RuntimeError(f"{plugin}: Bot 源码与 roster.json 不一致")
            if plugin == "plugin-tank-ai":
                sources["referee"] = backend / "referee.cpp"
            destination = args.output / plugin / "backend" / "bin" / platform.system().lower()
            destination.mkdir(parents=True, exist_ok=True)
            builds.extend(pool.submit(build, source, destination, backend) for source in sources.values())
        for job in builds:
            job.result()


if __name__ == "__main__":
    main()
