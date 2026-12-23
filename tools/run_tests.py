#!/usr/bin/env python3
"""Compile and run Etchez C++ game engine & DSP unit tests."""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(HERE)
SDK = os.path.abspath(os.environ.get("MPC_SDK") or os.path.join(PROJ, "..", ".."))


def find_zig_cxx():
    zigenv = os.path.join(SDK, ".sdk-tools", "zigenv", "Scripts", "python.exe" if os.name == "nt" else "python")
    if os.path.isfile(zigenv):
        return [zigenv, "-m", "ziglang", "c++"]
    return [sys.executable, "-m", "ziglang", "c++"]


def main():
    out_dir = os.path.join(PROJ, "build", "tests")
    os.makedirs(out_dir, exist_ok=True)
    exe = os.path.join(out_dir, "dsp_test" + (".exe" if os.name == "nt" else ""))
    src = os.path.join(PROJ, "tests", "dsp_test.cpp")
    cmd = find_zig_cxx() + ["-std=c++17", "-O2", "-Wall", "-Wextra", "-I", os.path.join(SDK, "framework"), src, "-o", exe]
    r = subprocess.call(cmd)
    if r != 0:
        sys.exit(r)
    # the parts do not depend on each other: run them side by side
    runs = [subprocess.Popen([exe, part] + sys.argv[1:], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            for part in ("basics", "programs-a", "programs-b", "stress")]
    bad = 0
    for r in runs:
        print(r.communicate()[0], end="")
        bad |= r.returncode != 0
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
