#!/usr/bin/env python3
"""Generate private translated C for VitaSDK without compiling a desktop host."""
from pathlib import Path
import subprocess
import sys


def main():
    game = Path(__file__).resolve().parent.parent
    kit = game / "kit"
    subprocess.run([sys.executable, str(game / "tools" / "check_kit.py")], check=True)
    sys.path.insert(0, str(kit / "tools"))
    import build
    import game_config
    from buildlock import BuildLock

    config = game_config.load(game)
    listings = config["listings_path"] / "functions.tsv"
    if not config["developer_exe_path"].is_file() or not listings.is_file():
        raise SystemExit("Link the GOG installation and export the Ghidra listings first.")
    if listings.stat().st_size == 0:
        raise SystemExit("The Ghidra function index is empty.")

    output = game / "build"
    modules = [module["key"] for module in config["aux_modules"]]
    with BuildLock(game, "vita/translate.py"):
        build.publish_generated(
            output,
            lambda stage: build.run_translator(stage, game, output, aux_modules=modules),
        )


if __name__ == "__main__":
    main()
