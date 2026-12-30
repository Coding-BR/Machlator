#!/usr/bin/env python3
"""IOKit notification callbacks stop once IONotificationPortDestroy ran (zig c++; no phone, no WSL).

Compiles the real runtime/frameworks/iokit_hid.cpp into tests/test_frameworks/iokit_notification_test.cpp and runs
it on this PC.

    python tests/test_frameworks/run_iokit_notification_test.py
"""

from __future__ import annotations

import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / "work" / "iokit_notification_test"


def main() -> int:
    zig = shutil.which("zig")
    if not zig:
        raise SystemExit("zig not found")
    WORK.mkdir(parents=True, exist_ok=True)
    exe = WORK / ("iokit_notification_test" + (".exe" if sys.platform == "win32" else ""))
    cmd = [zig, "c++", "-std=c++20", "-O1", "-Wall", "-Wextra",
           str(Path(__file__).resolve().parent / "iokit_notification_test.cpp"), "-o", str(exe)]
    print(">>", " ".join(cmd), flush=True)
    subprocess.run(cmd, check=True)
    return subprocess.run([str(exe)]).returncode


if __name__ == "__main__":
    raise SystemExit(main())
