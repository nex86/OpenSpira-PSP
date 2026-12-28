"""on_psp.py <EBOOT.PBP of vfpu-test or vu0-test> <results.txt>
Runs the test on the PSP on which OpenSpira runs with the debug connection (see tools/psp_debug.py), and gets what it says. OpenSpira starts again behind it."""
import os, subprocess, sys, time

TOOL = [sys.executable, "-u", os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools", "psp_debug.py")]


def main(program, out):
    subprocess.run(TOOL + ["put %s tools/test.pbp" % program, "run tools/test.pbp"], check=True, timeout=60)
    end = time.time() + 300
    time.sleep(25)
    while time.time() < end:
        time.sleep(3)
        if subprocess.run(TOOL + ["room"], capture_output=True, timeout=30).returncode == 0:
            break
    subprocess.run(TOOL + ["get logs/test.log %s" % out], check=True, timeout=60)
    text = open(out, encoding="utf-8", errors="replace").read()
    print("".join(line + "\n" for line in text.splitlines() if "WRONG" in line or "compared" in line or "numbers wrong" in line and ": 0 numbers" not in line))
    print("all right" if "vfpu: all right" in text else "FAILED")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2])
