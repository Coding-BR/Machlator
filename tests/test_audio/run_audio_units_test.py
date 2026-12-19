#!/usr/bin/env python3
"""Checks of the mixer units and AudioConverter (runtime/audio) on this PC, no phone and no WSL (zig c++).

    python tests/test_audio/run_audio_units_test.py
"""

from __future__ import annotations

import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TEST_DIR = Path(__file__).resolve().parent
WORK = ROOT / "work" / "audio_units_test"


def main() -> int:
    zig = shutil.which("zig")
    if not zig:
        raise SystemExit("zig not found")
    WORK.mkdir(parents=True, exist_ok=True)
    exe = WORK / ("audio_units_test" + (".exe" if sys.platform == "win32" else ""))
    # zig c++ turns the undefined behaviour checks on by itself without optimisation; asked for here with it.
    subprocess.run([zig, "c++", "-std=c++20", "-O2", "-Wall", "-Wextra", "-fsanitize=undefined", "-fsanitize-trap=undefined",
                    str(TEST_DIR / "audio_units_test.cpp"), str(ROOT / "runtime" / "audio" / "audio_converter.cpp"),
                    "-o", str(exe)], check=True)
    return subprocess.run([str(exe)]).returncode


if __name__ == "__main__":
    raise SystemExit(main())
