#!/usr/bin/env python3
import os
import subprocess
import sys
import tempfile
from pathlib import Path

here = Path(__file__).resolve().parent
root = here.parents[1]

with tempfile.TemporaryDirectory() as tmp:
    program = Path(tmp) / "touch_click_test"
    subprocess.run([os.environ.get("CXX", "c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror", f"-I{root / 'linux/host'}",
                    str(here / "touch_click_test.cpp"), "-o", str(program)], check=True)
    sys.exit(subprocess.run([str(program)]).returncode)
