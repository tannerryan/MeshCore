#!/usr/bin/env python3
"""Run a bounded LibFuzzer check with Clang and compiler-rt."""

import os
from pathlib import Path
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]

with tempfile.TemporaryDirectory(prefix="meshcore-wire-fuzz-") as temporary:
    directory = Path(temporary)
    binary = directory / "wire-fuzz"
    archive = os.environ.get("LIBFUZZER_ARCHIVE")
    fuzzer_mode = "fuzzer-no-link" if archive else "fuzzer"
    libraries = [Path(archive).resolve()] if archive else []
    subprocess.run([
        os.environ.get("CXX", "clang++"), "-std=c++17", "-O1", "-g",
        f"-fsanitize={fuzzer_mode},address,undefined", "-fno-sanitize-recover=all",
        "-fno-omit-frame-pointer", f"-I{ROOT / 'src'}", f"-I{ROOT / 'test/mocks'}",
        HERE / "wire.cpp", ROOT / "src/Packet.cpp", ROOT / "src/helpers/AdvertDataHelpers.cpp",
        *libraries, "-o", binary,
    ], check=True)
    subprocess.run([
        binary, "-seed=173", "-runs=25000", "-max_len=256", "-timeout=3", "-print_final_stats=1",
    ], cwd=directory, check=True)
