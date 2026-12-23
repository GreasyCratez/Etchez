"""Windows only: python tools/desktop_all.py Etchez  (from the SDK), then  python tests/play_editor.py"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(HERE)
SDK = os.path.abspath(os.path.join(PROJ, "..", ".."))
zig = os.environ.get("ZIG") or os.path.join(SDK, ".sdk-tools", "zigenv", "Lib", "site-packages", "ziglang", "zig.exe")
exe, folder = os.path.join(PROJ, "build", "tests", "play_editor.exe"), os.path.join(PROJ, "build", "desktop", "Etchez")
subprocess.check_call([zig, "c++", "-std=c++17", "-O1", "-target", "x86_64-windows-gnu", "-I" + os.path.join(SDK, "framework"), "-o", exe,
                       os.path.join(HERE, "play_editor.cpp"), "-lgdiplus", "-lgdi32", "-luser32", "-lole32"])
sys.exit(subprocess.call([exe, os.path.join(folder, "etchez.dll"), os.path.join(PROJ, "build", "play")], env=dict(os.environ, MPC_PLUGIN_FOLDER=folder), timeout=150))
