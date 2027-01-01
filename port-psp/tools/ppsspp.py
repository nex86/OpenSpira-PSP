#!/usr/bin/env python3
"""Runs the EBOOT in PPSSPP and talks to its debugger (developer option "Allow remote debugger"). For function tests only, not for speed.

usage: ppsspp.py <PPSSPP folder> <seconds> [action ...]      actions run in order after the start:
  wait:<s>             press:<button>[+<button>][:<s>]    shot:<file.png>       threads      regs
  hold:<button>:<button>[:<s>]  (the first one is down before the other)
  player[:<s>] (waits until the player can walk)
  stick:<x>:<y>[:<s>]  profile:<s>             tap:<button>:<n>[:<s> down and up]         turn:<turns>[:<s> each]  (the nub in a circle)
  sample:<n>   (n samples of the main thread in emulated time; needs the first action "sample")      writes:<hex addr>:<size>:<n>   (who writes there: the next n times)
  set:<address>:<n>  (32 bits; address as for read)
  read:<hex addr>:<n>  ee:<PS2 addr>|*<PS2 addr>+<offset>:<n>  back:<thread id>        log (what the program printed; always at the end)
Buttons: cross circle triangle square up down left right start select ltrigger rtrigger, several at once with +
The PPSSPP copy must be portable (no installed.txt) with RemoteDebuggerOnStartup = True and the program in memstick/PSP/GAME/OPENSPIRA.
Only the process started here is ended. With symbols.txt (the makefile writes it) next to the EBOOT, addresses get names.
Without jump or start as the first action, the launcher comes first."""
import random, base64, bisect, json, math, os, re, socket, struct, subprocess, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import emulator

CHR_SIZE = 0x840  # struct Chr
BASE = 0x08804000  # where PPSSPP loads the program; Names.find_base gets the place of OpenSpira.prx behind the boot program


class Debugger:
    def __init__(self, port, timeout=20):
        end = time.time() + timeout
        while True:
            try:
                self.s = socket.create_connection(("127.0.0.1", port), 2)
                break
            except OSError:
                if time.time() > end:
                    raise
                time.sleep(0.3)
        key = base64.b64encode(os.urandom(16)).decode()
        self.s.sendall(("GET /debugger HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: %s\r\n"
                        "Sec-WebSocket-Version: 13\r\nSec-WebSocket-Protocol: debugger.ppsspp.org\r\n\r\n" % (port, key)).encode())
        self.buf = b""
        while b"\r\n\r\n" not in self.buf:
            d = self.s.recv(4096)
            if not d:
                raise OSError("no answer")
            self.buf += d
        head, self.buf = self.buf.split(b"\r\n\r\n", 1)
        if b"101" not in head.split(b"\r\n")[0]:
            raise OSError(head.decode())
        self.ticket, self.log = 0, []
        self.s.settimeout(6)

    def need(self, n):
        while len(self.buf) < n:
            d = self.s.recv(65536)
            if not d:
                raise OSError("closed")
            self.buf += d
        r, self.buf = self.buf[:n], self.buf[n:]
        return r

    def message(self):
        text = b""
        while True:
            a, b = self.need(2)
            n = b & 127
            if n == 126:
                n = struct.unpack(">H", self.need(2))[0]
            elif n == 127:
                n = struct.unpack(">Q", self.need(8))[0]
            d = self.need(n)
            if a & 15 == 9:
                continue
            if a & 15 == 8:
                raise OSError("closed")
            text += d
            if a & 128:
                return json.loads(text)

    def post(self, event, **kw):
        self.ticket += 1
        d = json.dumps(dict(kw, event=event, ticket=self.ticket)).encode()
        mask = os.urandom(4)
        n = len(d)
        head = bytes([0x81]) + (bytes([128 | n]) if n < 126 else bytes([128 | 126]) + struct.pack(">H", n))
        self.s.sendall(head + mask + bytes(c ^ mask[i & 3] for i, c in enumerate(d)))

    def send(self, event, answer=None, **kw):
        """answer: the event that comes instead of a reply with our ticket"""
        self.post(event, **kw)
        while True:
            m = self.message()
            if m.get("event") == "log":
                self.log.append(m)
            elif m.get("event") == answer if answer else m.get("ticket") == self.ticket:
                return m

    def pump(self, seconds):
        """collects log messages"""
        end = time.time() + seconds
        while time.time() < end:
            self.s.settimeout(max(0.05, end - time.time()))
            try:
                m = self.message()
                if m.get("event") == "log":
                    self.log.append(m)
            except (socket.timeout, TimeoutError):
                break
        self.s.settimeout(6)


class Names:
    def __init__(self, path):
        self.a, self.n, self.base = [], [], BASE
        if os.path.exists(path):
            for l in open(path):
                x = l.split()
                if len(x) == 3 and x[1] in "tTB":
                    self.a.append(int(x[0], 16))
                    self.n.append(x[2])

    def find_base(self, d):
        for m in d.send("hle.module.list").get("modules", []):
            if m.get("name") == "OpenSpira":
                self.base = m["address"]

    def __call__(self, at):
        i = bisect.bisect_right(self.a, at - self.base) - 1
        return "%s+%x" % (self.n[i], at - self.base - self.a[i]) if i >= 0 and at - self.base < 0x400000 else "%08x" % at

    def text(self, s):
        s = re.sub(r"z_un_([0-9a-f]{8})", lambda m: self(int(m[1], 16)), s)
        return re.sub(r"\bpc: ([0-9a-f]{8})", lambda m: "pc: " + self(int(m[1], 16)), s)


# the release the disc in config/settings.ini is of: TARGET=usa or TARGET=jp-intl, else the European ones
TARGET = os.environ.get("TARGET", "pal")
GEN = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "gen", "" if TARGET == "pal" else TARGET)
EE_LO = int(re.search(r"EE_LO (0x[0-9a-fA-F]+)", open(os.path.join(GEN, "ee_layout.h")).read())[1], 16)


def places(*names):
    """PS2 addresses of the game's data"""
    text = open(os.path.join(GEN, "ee_syms.S")).read()
    return [EE_LO + int(re.search(r"\.set %s, ee_mem \+ (0x[0-9a-f]+)" % n, text)[1], 16) for n in names]


class Field:
    """the characters of a room, read from the game's memory, and a walk to one of them"""
    PLAYER, POOL, COUNT = places("g_SgPlayerChr", "g_ChrPool", "g_ChrPoolCount")

    def __init__(self, d, name):
        self.d, self.base = d, name.base + name.a[name.n.index("ee_mem")] - EE_LO

    def read(self, at, form):
        m = self.d.send("memory.read", address=at, size=struct.calcsize(form))
        return struct.unpack(form, base64.b64decode(m["base64"])) if "base64" in m else None

    def one(self, at):
        id, active, _, _, _, _, x, y, z = self.read(at, "<HbBIII3f")
        return id, active, x, y, z

    def player(self):
        at = self.read(self.base + self.PLAYER, "<I")[0]
        return at and self.one(at)

    def all(self):
        """(id, distance to the player, x, y, z), the nearest first"""
        pool, count = self.read(self.base + self.POOL, "<Ii")
        me, own = self.player(), self.read(self.base + self.PLAYER, "<I")[0]
        r = [self.one(pool + i * CHR_SIZE) for i in range(count) if pool + i * CHR_SIZE != own]
        me = me or (0, 0, 0.0, 0.0, 0.0)
        return sorted((c[0], math.hypot(c[2] - me[2], c[4] - me[4]), *c[2:]) for c in r if c[1])

    def walk(self, x, z, near=8.0, seconds=12.0):
        """The stick's direction depends on the camera: it is corrected by the way that the player really went."""
        turn, end, stuck = 0.0, time.time() + seconds, 0
        me, late = self.player(), time.time() + 10
        while not me and time.time() < late:  # an event has taken him
            self.d.pump(0.3)
            me = self.player()
        while me and time.time() < end:
            left = math.hypot(x - me[2], z - me[4])
            if left <= near:
                break
            want = math.atan2(z - me[4], x - me[2])
            a = want + turn
            self.d.send("input.analog.send", x=math.cos(a), y=math.sin(a), stick="left")
            self.d.pump(0.12)
            now = self.player()
            if not now:
                break
            dx, dz = now[2] - me[2], now[4] - me[4]
            if math.hypot(dx, dz) > 0.4:
                went = math.atan2(dz, dx)
                off = (want - went + math.pi) % (2 * math.pi) - math.pi
                turn, stuck = turn + 0.7 * off, 0
            else:
                stuck += 1
                turn += 0.9 * (1 if stuck % 8 < 4 else -1) if stuck > 1 else 0
            me = now
        self.d.send("input.analog.send", x=0.0, y=0.0, stick="left")
        self.d.pump(0.15)
        return me


def debugger_port(folder):
    """RemoteISOPort of this copy, so that several copies can run side by side"""
    m = re.search(r"^RemoteISOPort = (\d+)", open(os.path.join(folder, "memstick", "PSP", "SYSTEM", "ppsspp.ini"), encoding="utf-8-sig").read(), re.M)
    return int(m[1]) if m else 7777


def main():
    folder, seconds, actions = sys.argv[1], float(sys.argv[2]), sys.argv[3:]
    there = os.environ.get("THERE")  # goes on with the emulator that another ppsspp.py has started with this folder, and leaves it running
    category = os.environ.get("CATEGORY", "")  # a folder of the plugin Game Categories Lite: PSP/GAME/<category>/OPENSPIRA
    eboot = os.path.join(folder, "memstick", "PSP", "GAME", category, os.environ.get("PROGRAM", "OPENSPIRA"), "EBOOT.PBP")
    name = Names(os.path.join(os.path.dirname(eboot), "symbols%s.txt" % ("" if TARGET == "pal" else "-" + TARGET)))
    # first of all: jump:<map>[:<entry>[:<trace frame>]] starts in that room, battle:<field>:<scene>[:<frames after the jump>], full (party, commands, items),
    # auto:<n> presses X every n-th frame, watch logs the battle, fast does not wait for the picture rate,
    # effects:<first>:<last>[:<caster>:<target>], commands,
    # start (to the title without the launcher)
    # overdrive:<command>:<frames after the jump>, movie:<number>:<frames after the jump>, menu:<mode>:<frames after the jump>
    # sound:<KB> (the small form of the sound module), memory:<KB> (that much less is there), usage:<s> (what the memory is used for, in the log)
    # drawlimit:<n> (at most n pictures a second), quick: nothing more (it was a CPU of 1998 MHz): the emulated CPU always runs at the 333 MHz of a PSP
    # profile, profile_ge (L + start then writes logs/profile_<n>.csv), wlan (the debugging connection on 127.0.0.1, code 1234)
    config = os.path.join(os.path.dirname(eboot), "config")
    os.makedirs(config, exist_ok=True)
    note = os.path.join(config, "debug.cfg")
    if os.path.exists(note) and not there:
        os.remove(note)
    lines, quick = [], False
    while actions and actions[0].split(":")[0] in ("jump", "battle", "full", "auto", "watch", "fast", "effects", "commands", "start", "overdrive", "movie", "story", "then", "party", "originals", "smallmovies", "menu", "profile", "profile_ge", "wlan", "drawlimit", "crash", "casts", "nodamage", "limits", "standby", "memory", "usage", "heap", "heapsize", "quick", "tour", "btour", "stour", "lod", "point", "autosave", "roam", "sound", "small_gfx", "forget", "stop", "figures", "mapform") or actions and actions[0] == "sample":  # see src/debug.c
        v = actions.pop(0).split(":")
        if v[0] == "jump":
            v = (v + ["0", "-1"][len(v) - 2:] if len(v) < 4 else v)[1:4]
            lines += ["jump %s %s" % (v[0], v[1]), "trace " + v[2]]
        elif v[0] == "battle":
            lines.append("battle %s %s %s" % (v[1], v[2], v[3] if len(v) > 3 else "150"))
        elif v[0] == "wlan":  # tools/psp_debug.py 127.0.0.1 1234
            lines += ["debugging=wlan", "wlan_address=127.0.0.1", "wlan_code=1234"]
        elif v[0] == "quick":
            quick = True
        elif v[0] == "effects":
            lines.append("effects " + " ".join(v[1:] + ["0", "20"][len(v) - 3:]))
        elif v[0] == "overdrive":
            lines.append("overdrive %s %s" % (v[1], v[2]))
        else:
            lines.append(" ".join(v))
    if lines:
        open(note, "w").write("\n".join(lines) + "\n")
    if not there:
        emulator.settings(folder)
    p = None if there else emulator.start(folder, eboot)
    try:
        d = Debugger(debugger_port(folder))
        start = time.time()
        for a in actions:
            k, _, v = a.partition(":")
            if k == "early":  # early:<button>:<s>: held from the emulator's start on
                b, t = v.split(":")
                for i in range(int(float(t) * 10)):
                    d.send("input.buttons.send", buttons={b: True})
                    d.pump(0.1)
                d.send("input.buttons.send", buttons={b: False})
                continue
            if name.base == BASE:
                name.find_base(d)
            if k == "wait":
                d.pump(float(v))
            elif k == "roaming":  # roaming:<s>:<folder>, after the line roam: until it is done; keeps the empty pictures
                end, seen = time.time() + float(v.split(":")[0]), 0
                while time.time() < end:
                    d.pump(0.1)
                    new, seen = d.log[seen:], len(d.log)
                    for m in new:
                        if re.search("roam: |camera: ", m.get("message", "")):
                            print("%.0f" % (time.time() - start), m["message"].strip(), flush=True)
                        t = re.search(r"tour: picture (\w+)|roam: end", m.get("message", ""))
                        if t and t[1]:
                            d.send("cpu.stepping", "cpu.stepping")
                            u = d.send("gpu.buffer.screenshot", type="uri").get("uri")
                            if u:
                                open(os.path.join(v.split(":", 1)[1], "empty_%s.png" % t[1]), "wb").write(base64.b64decode(u.split(",", 1)[1]))
                            d.send("cpu.resume", "cpu.resume")
                        elif t:
                            end = 0
            elif k == "press":
                b, _, t = v.partition(":")
                d.send("input.buttons.send", buttons={x: True for x in b.split("+")})
                d.pump(float(t or 0.12))
                d.send("input.buttons.send", buttons={x: False for x in b.split("+")})
            elif k == "hold": # hold:<button>:<buttons>[:<s>]: the first one is down before the others
                b, c, t = (v.split(":") + ["0.12"])[:3]
                d.send("input.buttons.send", buttons={b: True})
                d.pump(0.25)
                d.send("input.buttons.send", buttons={x: True for x in c.split("+")})
                d.pump(float(t))
                d.send("input.buttons.send", buttons={x: False for x in [b] + c.split("+")})
            elif k == "tap":
                b, n, t = (v.split(":") + ["0.1"])[:3]
                for i in range(2 * int(n)):
                    d.send("input.buttons.send", buttons={b: i % 2 == 0})
                    d.pump(float(t))
            elif k == "turn":
                n, t = (v.split(":") + ["0.5"])[:2]
                for i in range(int(float(n) * 16) + 1):
                    d.send("input.analog.send", x=math.cos(i * math.pi / 8), y=math.sin(i * math.pi / 8), stick="left")
                    d.pump(float(t) / 16)
                d.send("input.analog.send", x=0.0, y=0.0, stick="left")
            elif k == "ram":  # ram:<file>: the PSP's whole memory, from 0x08800000 on
                with open(v, "wb") as f:
                    for at in range(0x08800000, 0x0C000000, 0x100000):
                        f.write(base64.b64decode(d.send("memory.read", address=at, size=0x100000).get("base64", "")).ljust(0x100000, b"\0"))
            elif k == "vram2":  # how many bytes that are not 0 are in the 2 MB of the GE's memory that a PSP-1000 does not have
                print("vram2: %d bytes" % sum(len(b) - b.count(0) for b in (
                    base64.b64decode(d.send("memory.read", address=at, size=0x40000)["base64"]) for at in range(0x04200000, 0x04400000, 0x40000))))
            elif k == "who":  # the characters of the room: id, distance, place
                f = Field(d, name)
                print("player", f.player())
                for c in sorted(f.all(), key=lambda c: c[1])[:int(v or 12)]:
                    print("  %5d  %6.1f  %8.1f %8.1f %8.1f" % c)
            elif k == "player":  # player[:<s>]: waits until there is one, and 1.5 s more for the picture to fade in
                end, seen = time.time() + float(v or 30), 0
                while seen < 3 and time.time() < end: # three times: the memory holds anything before the game starts
                    d.pump(0.3)
                    name.find_base(d)
                    try:
                        me = Field(d, name).player()
                    except (TypeError, RuntimeError):
                        me = 0
                    seen = seen + 1 if me and me[0] and me[1] == 1 and me[2] else 0
                d.pump(1.5)
            elif k == "track":  # track:<x>:<y>:<s>: as stick, and prints where the player is
                x, y, t = (float(i) for i in v.split(":"))
                f, end = Field(d, name), time.time() + t
                d.send("input.analog.send", x=x, y=y, stick="left")
                while time.time() < end:
                    print("track", f.player())
                    d.pump(0.1)
                d.send("input.analog.send", x=0.0, y=0.0, stick="left")
            elif k == "nan":  # nan:<x>:<y>:<from x>:<s>: as track; from this x on every write to the place stops, until one writes something that is no number
                x, y, line, t = (float(i) for i in v.split(":"))
                f, end = Field(d, name), time.time() + t
                d.send("input.analog.send", x=x, y=y, stick="left")
                while abs(f.player()[2] - line) > 6 and time.time() < end:
                    d.pump(0.05)
                at, before = f.read(f.base + f.PLAYER, "<I")[0] + 16, []
                d.send("memory.breakpoint.add", address=at, size=4, enabled=True, write=True, read=False, change=False)
                while time.time() < end:
                    while d.message().get("event") != "cpu.stepping":
                        pass
                    t = [t for t in d.send("hle.thread.list")["threads"] if t.get("isCurrent")]
                    frames = d.send("hle.backtrace", thread=t[0]["id"]).get("frames", []) if t else []
                    d.send("cpu.stepInto", "cpu.stepping")
                    now = f.read(at, "<3f")
                    before = (before + ["%s %s" % (now, " < ".join(name(i["pc"]) for i in frames[:9]))])[-6:]
                    if now[0] != now[0]:
                        break
                    d.send("cpu.resume", "cpu.resume")
                print("\n".join("nan: " + i for i in before))
                d.send("memory.breakpoint.remove", address=at, size=4)
                d.send("cpu.resume", "cpu.resume")
            elif k == "goto":  # goto:<x>:<z>[:<near>[:<s>]] or goto:#<n-th nearest character, 0..>[::<s>]
                f, a = Field(d, name), v.split(":")
                if a[0][0] == "#":
                    c = sorted(f.all(), key=lambda c: c[1])[int(a[0][1:])]
                    print("to", c)
                    at = f.walk(c[2], c[4], 11.0, float(a[2]) if len(a) > 2 else 12)
                else:
                    at = f.walk(float(a[0]), float(a[1]), float(a[2] or 8) if len(a) > 2 else 8, float(a[3]) if len(a) > 3 else 12)
                print("at", at)
            elif k == "stick":  # stick:<x>:<y>[:<s>], -1..1, y up
                x, y, t = (v.split(":") + ["1"])[:3]
                d.send("input.analog.send", x=float(x), y=float(y), stick="left")
                d.pump(float(t))
                d.send("input.analog.send", x=0.0, y=0.0, stick="left")
            elif k == "profile":  # profile:<s>: where the program counter is, about 100 samples a second
                n, end, at = 0, time.time() + float(v), {}
                while time.time() < end:
                    d.send("cpu.stepping", "cpu.stepping")
                    r = next(c for c in d.send("cpu.getAllRegs")["categories"] if c["name"] == "GPR")
                    d.send("cpu.resume", "cpu.resume")
                    r = dict(zip(r["registerNames"], r["uintValues"]))
                    f = name(r["pc"]).split("+")[0]
                    at[f] = at.get(f, 0) + 1
                    n += 1
                    d.pump(random.uniform(0.002, 0.01))
                print("profile: %d samples" % n)
                for f, c in sorted(at.items(), key=lambda x: -x[1])[:45]:
                    print("  %5.1f %%  %s" % (100.0 * c / n, f))
            elif k == "sample":
                stop = name.base + next(a for a, n in zip(name.a, name.n) if n == "debug_sample")
                d.send("cpu.breakpoint.add", address=stop)
                at, inside, total = {}, {}, int(v)
                for i in range(total):
                    while d.message().get("event") != "cpu.breakpoint.hit":
                        pass
                    for t in d.send("hle.thread.list")["threads"]:
                        if t["name"] == "user_main":
                            f = name(t["pc"]).split("+")[0]
                            if f.startswith("0"):
                                f = "wait or system"
                            at[f] = at.get(f, 0) + 1
                            calls = d.send("hle.backtrace", thread=t["id"]).get("frames", [])
                            for f in {name(c["pc"]).split("+")[0] for c in calls}:
                                inside[f] = inside.get(f, 0) + 1
                    if i + 1 == total:
                        d.send("cpu.breakpoint.remove", address=stop)
                    d.post("cpu.resume")
                print("sample: %d in emulated time" % total)
                for f, c in sorted(at.items(), key=lambda x: -x[1])[:70]:
                    print("  %5.1f %%  %s" % (100.0 * c / total, f))
                print("with everything they call:")
                for f, c in sorted(inside.items(), key=lambda x: -x[1])[:110]:
                    print("  %5.1f %%  %s" % (100.0 * c / total, f))
            elif k == "writes":
                at, size, total = (v.split(":") + ["4", "10"])[:3]
                d.send("memory.breakpoint.add", address=int(at, 16), size=int(size), enabled=True, write=True, read=False, change=False)
                for i in range(int(total)):
                    while d.message().get("event") != "cpu.stepping":
                        pass
                    t = [t for t in d.send("hle.thread.list")["threads"] if t.get("isCurrent")]
                    frames = d.send("hle.backtrace", thread=t[0]["id"]).get("frames", []) if t else []
                    print("write:", " < ".join(name(f["pc"]) for f in frames[:7]))
                    d.send("cpu.resume", "cpu.resume")
                d.send("memory.breakpoint.remove", address=int(at, 16), size=int(size))
            elif k == "shot":
                d.send("cpu.stepping", "cpu.stepping")  # the picture can only be read while the CPU stands
                m = d.send("gpu.buffer.screenshot", type="uri")
                d.send("cpu.resume", "cpu.resume")
                if "uri" in m:
                    open(v, "wb").write(base64.b64decode(m["uri"].split(",", 1)[1]))
                print("shot", v, "ok" if "uri" in m else m)
            elif k == "threads":
                for t in d.send("hle.thread.list").get("threads", []):
                    print(" ".join("%s=%s" % (n, name(x) if n in ("pc", "entry") else x) for n, x in t.items() if n not in ("initialPriority", "stackSize")))
            elif k == "back":
                for f in d.send("hle.backtrace", thread=int(v)).get("frames", []):
                    print("  %s  %s" % (name(f["pc"]), f.get("code", "")))
            elif k == "regs":
                for c in d.send("cpu.getAllRegs").get("categories", []):
                    if c["name"] == "GPR":
                        print(" ".join("%s=%08x" % x for x in zip(c["registerNames"], c["uintValues"])))
            elif k == "turnof":  # turnof:<n>[:<s>]: until that one's turn all others defend
                n, _, s = v.partition(":")
                end, who = time.time() + float(s or 150), -1
                while time.time() < end and who != int(n):
                    if name.base == BASE:
                        name.find_base(d)
                    base = name.base + name.a[name.n.index("ee_mem")] - EE_LO
                    m = [int.from_bytes(base64.b64decode(d.send("memory.read", address=base + x, size=y).get("base64", "")), "little") for x, y in zip(places("g_TOBtlActiveChrMask", "g_TOBtlActiveChrIdx"), (4, 2))]
                    who = m[1] if m[0] else -1  # as in "chooses"
                    if who >= 0 and who != int(n):
                        for down in (True, False):
                            d.send("input.buttons.send", buttons={"triangle": down})
                            d.pump(0.1 if down else 1.0)
                    d.pump(0.2)
                print("turnof: %s after %.0f s" % (who if who >= 0 else "nobody's", time.time() - start))
                d.pump(0.8)
            elif k == "chooses":  # chooses[:<n>[:<s>]]: waits until the player chooses for that one in a battle (as in debug.c's party; -1 = anybody), at most <s> seconds
                n, _, s = v.partition(":")
                n, end, who = int(n or -1), time.time() + float(s or 150), -1
                while time.time() < end:
                    if name.base == BASE:  # the program is not there yet
                        name.find_base(d)
                    base = name.base + name.a[name.n.index("ee_mem")] - EE_LO
                    m = [int.from_bytes(base64.b64decode(d.send("memory.read", address=base + x, size=y).get("base64", "")), "little") for x, y in zip(places("g_TOBtlActiveChrMask", "g_TOBtlActiveChrIdx"), (4, 2))]
                    who = m[1] if m[0] else -1
                    if who >= 0 and n in (-1, who):
                        break
                    d.pump(0.2)
                print("chooses: %s after %.0f s" % (who if who >= 0 else "nobody's", time.time() - start))
                d.pump(0.8)
            elif k in ("ee", "poke"):  # ee:<PS2 address>:<n>, or poke:<PS2 address>:<bytes>[:<count>:<stride>]: writes them so many times
                at, _, n = v.partition(":")
                put, n = (n.split(":") + ["1", "0"][n.count(":"):], 64) if k == "poke" else (None, n)
                base = name.base + name.a[name.n.index("ee_mem")] - EE_LO
                if at[0] == "*":  # *<PS2 address of a pointer>+<offset>
                    x, _, plus = at[1:].partition("+")
                    m = d.send("memory.read", address=base + int(x, 16), size=4)
                    base, at = int.from_bytes(base64.b64decode(m["base64"]), "little"), plus or "0"
                elif int(at, 16) >= 0x1B00000:  # ee_mem leaves out what the PS2 has before it (src/ee_mem.h); the heap is not here at all
                    base -= 0x1B00000 - 0x797000
                if put:
                    new, count, stride = bytes.fromhex(put[0]), int(put[1]), int(put[2], 0)
                    m = d.send("memory.read", address=base + int(at, 16), size=max(stride * count, len(new)))
                    all_ = bytearray(base64.b64decode(m["base64"]))
                    for i in range(count):
                        all_[i * stride:i * stride + len(new)] = new
                    d.send("memory.write", address=base + int(at, 16), base64=base64.b64encode(bytes(all_)).decode())
                    continue
                m = d.send("memory.read", address=base + int(at, 16), size=int(n or 64))
                print(at, base64.b64decode(m.get("base64", "")).hex(" ", 4) or m)
            elif k == "next":  # next:<room>:<field>:<scene>: after the line battle: there, and the next battle as many frames later. NM=<psp-nm's list>: symbols.txt has no data
                room, field, scene = v.split(":")
                listed = [l.split() for l in open(os.environ["NM"]) if len(l.split()) == 3]
                def near(symbol, by):  # several files have statics with these names: src/debug.c's
                    to = next(int(l[0], 16) for l in listed if l[2] == by)
                    return name.base + min((int(l[0], 16) for l in listed if l[2] == symbol), key=lambda x: abs(x - to))
                for symbol, by, new in (("s_field", "debug_frames", field.encode().ljust(8, b"\0")), ("s_scene", "debug_frames", struct.pack("<i", int(scene))),
                                        ("s_entry", "debug_frames", bytes(4)), ("s_map", "s_battleFrame", struct.pack("<i", int(room))), ("s_tries", "debug_frames", struct.pack("<i", 250))):
                    d.send("memory.write", address=near(symbol, by), base64=base64.b64encode(new).decode())
            elif k in ("off", "on"):  # off:<function> makes it return at once, on:<function> undoes that: which one draws this?
                at = name.base + name.a[name.n.index(v)]
                if k == "off":
                    name.saved = dict(getattr(name, "saved", {}), **{v: d.send("memory.read", address=at, size=8)["base64"]})
                d.send("cpu.stepping", "cpu.stepping")
                d.send("memory.write", address=at, base64=name.saved[v] if k == "on" else base64.b64encode(struct.pack("<2I", 0x03E00008, 0)).decode())
                d.send("cpu.resume", "cpu.resume")
            elif k == "set":
                at, _, n = v.partition(":")
                d.send("memory.write_u32", address=int(at, 16) + (name.base if at[0] == "+" else 0), value=int(n, 0))
            elif k == "read":  # read:<address>[:<bytes>]; with a + before the address it is one of the program file, as psp-nm shows it
                at, _, n = v.partition(":")
                m = d.send("memory.read", address=int(at, 16) + (name.base if at[0] == "+" else 0), size=int(n or 64))
                print(at, base64.b64decode(m.get("base64", "")).hex(" ", 4) or m)
        name.find_base(d)
        d.pump(0.1 if there else max(0, seconds - (time.time() - start)))
        name.find_base(d)
    except (OSError, TimeoutError) as e:
        print("the emulator does not answer:", e)
    finally:
        if p:
            p.terminate()
            p.wait()
    seen = {}
    for m in d.log:
        t = m.get("channel", "") + " " + name.text(m.get("message", "").rstrip())
        seen[t] = seen.get(t, 0) + 1
        if seen[t] <= 3:
            print(t)
    for t in seen:
        if seen[t] > 3 and t.startswith("Printf"):
            print("%d times: %s" % (seen[t], t))


if __name__ == "__main__":
    main()
