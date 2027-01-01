#!/usr/bin/env python3
"""Visits many rooms or battles in PPSSPP and writes down what happened: crashes with a call trace, stops, error messages, time per frame, a picture.

usage: psp_tour.py <PPSSPP folder> <output folder> rooms|battles|saves|roam <first> <last> [frames each] [step]
Writes <output>/<kind>_<n>.png and a line for each room to <output>/<kind>_<first>.txt. The time is what the CPU of the PSP would need at 333 MHz (the emulator
runs its CPU at 333 MHz); it knows nothing of the hardware's caches and memory, so it is only good for comparing rooms. More lines for config/debug.cfg: DEBUG="nodamage 2;party 0 4 6".
saves: loads the rows of saves/ one after the other, with save_mode=raw in config/settings.ini, and all_regions=on for those of other releases.
roam: the player stands on the ground of the rooms, [frames each] on each of at most [step] places; pictures with nothing in them are reported and kept.
STORY=<n>: the story's progress then."""
import base64, os, re, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True
import emulator
from ppsspp import Debugger, Names, debugger_port

NOISE = re.compile(r"unresolved import|^frame \d+:|^\(op\)|^\*{5}|^debug:|MapIndex|^#|^\[\d+\]")


def registers(d):
    r = next(c for c in d.send("cpu.getAllRegs")["categories"] if c["name"] == "GPR")
    return dict(zip(r["registerNames"], r["uintValues"]))


def trace(d, name):
    """names of the functions whose return addresses lie on the stack"""
    r = registers(d)
    out = [name(r["pc"]), name(r["ra"])]
    m = d.send("memory.read", address=r["sp"], size=2048)
    m = base64.b64decode(m.get("base64", ""))
    for i in range(0, len(m) - 3, 4):
        x = int.from_bytes(m[i:i + 4], "little")
        if name.base < x < name.base + 0x400000 and x % 4 == 0:
            n = name(x)
            if not n.split("+")[0] in [o.split("+")[0] for o in out]:
                out.append(n)
    return " < ".join(out[:14]) + "   a0=%x a1=%x v0=%x" % (r["a0"], r["a1"], r["v0"])


def stop_emulator(folder):
    """ends every emulator of this copy: PPSSPP may have started itself anew, then the process that we know is not the running one"""
    exe = os.path.join(os.path.abspath(folder), "PPSSPPWindows64.exe")
    subprocess.run(["powershell", "-NoProfile", "-Command", "Get-CimInstance Win32_Process -Filter \"Name='PPSSPPWindows64.exe'\" | "
                    "Where-Object { $_.ExecutablePath -eq '%s' } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }" % exe.replace("'", "''")])
    time.sleep(0.5)


def main():
    folder, out, kind, first, last = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4]), int(sys.argv[5])
    stay = int(sys.argv[6]) if len(sys.argv) > 6 else (900 if kind == "battles" else 240)
    step = int(sys.argv[7]) if len(sys.argv) > 7 else 1
    os.makedirs(out, exist_ok=True)
    home = os.path.join(folder, "memstick", "PSP", "GAME", "OPENSPIRA")
    name = Names(os.path.join(home, "symbols.txt"))
    emulator.settings(folder)
    os.makedirs(os.path.join(home, "config"), exist_ok=True)
    report = open(os.path.join(out, "%s_%d.txt" % (kind, first)), "w", encoding="utf-8")
    at = first
    while at <= last:
        lines = ["%s %d %d %d %d %s" % ({"rooms": "tour", "battles": "btour", "saves": "stour", "roam": "roam"}[kind], at, last, stay, step, os.environ.get("STORY", "")), "fast", *["auto 24", "full"] * (kind != "saves"), *filter(None, os.environ.get("DEBUG", "").split(";"))]
        if kind == "battles":
            lines.insert(0, "jump 16 0")
        open(os.path.join(home, "config", "debug.cfg"), "w").write("\n".join(lines) + "\n")
        p = emulator.start(folder, os.path.join(home, "EBOOT.PBP"))
        bad = []
        room, notes, heard, done, result, cpu, parts, stuck = None, [], time.time(), False, "", 0, [], None

        def finish():
            if room is not None:
                report.write("%s | %s | %d us |%s | %s" % (room, result or "ok", cpu, "".join(" %s %.1f" % (n, int(us) / 1000) for n, us in zip(parts[::2], parts[1::2])), " ; ".join(dict.fromkeys(notes))[:900 if result in ("", "ok") else 9000])
                             + (" ; %d bad accesses" % len(bad) if bad else "") + "\n")
                report.flush()
        try:
            d = Debugger(debugger_port(folder))
            read = 0
            while not done:
                d.pump(0.1)
                while read < len(d.log):
                    m = d.log[read]
                    read += 1
                    if "memory at the start" in m.get("message", ""):
                        name.find_base(d)
                    t = name.text(m.get("message", "").rstrip()).replace("stdout: ", "")
                    if re.match(r"roam: (room \d+$|end)", t):
                        t = "tour" + t[4:]
                    if t.startswith("tour: room"):
                        finish()
                        room, notes, result, cpu, parts, heard = t[11:], [], "", 0, [], time.time()
                        bad.clear()
                        at = int(room.split()[0]) + (1 if kind == "roam" else step)
                    elif t.startswith("tour: now in room"):
                        now, number = int(t.split()[4]), int((re.search(r"in room (\d+)", room) or re.match(r"(\d+)", room))[1])
                        if now != number:
                            notes.append("went on to room %d" % now)
                            if now == stuck:  # the jump was refused, as in a scene that waits: once more from the start
                                result, at, done = "the last room did not end", number, True
                                break
                        stuck = now
                    elif t.startswith("tour: end"):
                        done = True
                        at = last + 1
                    elif t.startswith("tour: picture"):
                        s = d.send("cpu.stepping", "cpu.stepping")
                        s = d.send("gpu.buffer.screenshot", type="uri")
                        if s.get("uri"):
                            open(os.path.join(out, "%s_%s.png" % (kind, t.split()[2])), "wb").write(base64.b64decode(s["uri"].split(",", 1)[1]))
                        d.send("cpu.resume", "cpu.resume")
                    elif t.startswith("tour: no save"):
                        report.write(t[6:] + "\n")
                    elif t.startswith("tour: "):
                        cpu, parts = int(t.split()[1]), t.split()[3:]
                    elif re.search(r"Bad memory|Invalid address|SIGSEGV", t) and room is not None:
                        bad.append(t)
                        if len(bad) < 4:
                            notes.append(t[:200])
                    elif t and not NOISE.search(t) and m.get("channel") not in ("System", "Boot"):
                        notes.append(t[:200])
                if not done:
                    s = d.send("cpu.status")
                    late = time.time() - heard > 60 + stay / 5 + 90 * (kind == "battles") + 240 * (kind == "roam")  # the software renderer is slow; a battle is first read, and ends after the command that runs
                    if s.get("stepping") or late:
                        result = "CRASH" if s.get("stepping") else "STOPS"
                        if late:
                            d.send("cpu.stepping", "cpu.stepping")
                        notes.insert(0, trace(d, name))
                        if room is None:
                            room = "%d (before the first room)" % at
                            at += step
                        done = True
        except (OSError, TimeoutError, StopIteration) as e:
            result = "the emulator does not answer: %s" % e
            if room is None:
                room = "%d (start)" % at
                at += step
        finally:
            p.terminate()
            p.wait()
            stop_emulator(folder)
        finish()


if __name__ == "__main__":
    main()
