#!/usr/bin/env python3
import os
import subprocess
import sys
import tempfile
from pathlib import Path

here = Path(__file__).resolve().parent
root = here.parents[1]

with tempfile.TemporaryDirectory() as tmp:
    program = Path(tmp) / "newest_input_test"
    subprocess.run([os.environ.get("CXX", "c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror", f"-I{root / 'runtime/frameworks'}",
                    str(here / "newest_input_test.cpp"), "-o", str(program)], check=True)
    sys.exit(subprocess.run([str(program)]).returncode)
