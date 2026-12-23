#!/usr/bin/env python3
"""Etchez: test, build, skin, validate and package with Akai's MPC Plugin SDK.

    python tools/build_all.py          DSP tests, native, skin + previews, logo check, arm32 + arm64, host_sim, zip
    python tools/build_all.py test     DSP tests only
"""
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(HERE)
SDK = os.path.abspath(os.environ.get("MPC_SDK") or os.path.join(PROJ, "..", ".."))
HANDBOOK = os.path.join(SDK, "plugins", "GreasyCratez-Handbook")
NAME = "Etchez"
SLUG = "etchez"


def step(title, cmd, cwd=None, env=None):
    print("== " + title, flush=True)
    r = subprocess.call(cmd, cwd=cwd, env=env)
    if r != 0:
        sys.exit("FAILED: " + title)


# preset_report_check moves parameter 2 and wants no report at all. Here that is Draw Y: the pen draws, and the MPC has to be
# told about the new line. tests/dsp_test.cpp checks the real rule (a turned knob is never sent back), so this line may fail.
PEN = "a host write is not reported back"


def together(steps, env):
    """Run steps at the same time, then print each one's output; stop if one failed."""
    running = [(t, subprocess.Popen(c, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)) for t, c in steps]
    bad = []
    for title, p in running:
        out = p.communicate()[0].decode("utf-8", "replace")
        print("== %s\n%s" % (title, out), flush=True)
        fails = [x for x in out.splitlines() if "FAIL  " in x]
        if title == "preset_report_check" and len(fails) == 1 and PEN in fails[0]:
            print("   (expected: that write moved the pen)")
        elif p.returncode or (title == "preview_ui" and "WARN" in out):
            bad.append(title)
    if bad:
        sys.exit("FAILED: " + ", ".join(bad))


def main():
    if not os.path.isfile(os.path.join(SDK, "tools", "build.py")):
        sys.exit("No MPC Plugin SDK at %s: put this folder in <sdk>/plugins/ or set MPC_SDK." % SDK)

    env = os.environ.copy()
    env["PYTHONUTF8"] = "1"
    env["PYTHONIOENCODING"] = "utf-8"
    py = sys.executable
    ext = ".dll" if os.name == "nt" else (".dylib" if sys.platform == "darwin" else ".so")
    exe = ".exe" if os.name == "nt" else ""
    lib = os.path.join(PROJ, "build", "native", SLUG + ext)

    tests = ("DSP and game tests", [py, os.path.join(HERE, "run_tests.py")])
    if len(sys.argv) > 1 and sys.argv[1] == "test":
        together([tests], env)
        return
    build = [py, os.path.join(SDK, "tools", "build.py"), PROJ]
    shutil.rmtree(os.path.join(PROJ, "skins"), ignore_errors=True)
    # steps that do not need each other run at the same time
    together([tests, ("native build (parameter list for the skin)", build + ["--target", "native", "--no-ui", "--no-validate"])], env)
    drawn = [("skin: the red toy and its grey glass", [py, os.path.join(HERE, "make_skin.py"), os.path.join(PROJ, "build", "params.json"),
              os.path.join(PROJ, "skins"), "--preview", os.path.join(PROJ, "docs", "skin-preview")]),
             ("Sounds mode tile and Track Edit icon", [py, os.path.join(HERE, "make_tile_art.py")])]
    logo_check = os.path.join(HANDBOOK, "tools", "logo_check.py")
    if os.path.isfile(logo_check):
        drawn.append(("logo check", [py, logo_check, PROJ]))
    together(drawn, env)
    together([("native + arm32 + arm64 + validate", build)], env)
    checks = [("host_sim", [os.path.join(SDK, ".sdk-tools", "host_sim" + exe), lib, "test", "--wav", os.path.join(PROJ, "build", "test.wav")]),
              ("preview_ui", [py, os.path.join(SDK, "tools", "preview_ui.py"), PROJ])]
    pcheck = os.path.join(SDK, ".sdk-tools", "preset_report_check" + exe)
    if os.path.isfile(pcheck):
        checks.append(("preset_report_check", [pcheck, lib]))
    together(checks, env)

    shutil.rmtree(os.path.join(PROJ, "dist"), ignore_errors=True)
    step("package (dist/)", [sys.executable, os.path.join(SDK, "tools", "package.py"), PROJ,
                             "--out", os.path.join(PROJ, "dist")], env=env)
    print("\nOutput: " + os.path.join(PROJ, "build", "GreasyCratez - VST - " + NAME))


if __name__ == "__main__":
    main()
