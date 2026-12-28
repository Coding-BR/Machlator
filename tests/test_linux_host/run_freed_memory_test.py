#!/usr/bin/env python3
import os
import subprocess
import sys
import tempfile
from pathlib import Path

here = Path(__file__).resolve().parent
root = here.parents[1]

with tempfile.TemporaryDirectory() as tmp:
    program = Path(tmp) / "freed_memory_test"
    subprocess.run([os.environ.get("CXX", "c++"), "-std=c++20", "-O1", str(root / "tests/test_darwin/freed_memory_test.cpp"),
                    str(root / "runtime/darwin/freed_memory.cpp"), "-o", str(program)], check=True)
    sys.exit(subprocess.run([str(program)]).returncode)
