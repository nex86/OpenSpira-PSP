#!/usr/bin/env python3
"""Talks to the port on a PSP that has "Debugging" on (launcher or menu, page DEBUG): over WLAN or the USB cable, see src/debug_link.h.

usage: psp_debug.py [address [code]] [command ...]      each command in quotes; without commands it asks for them
  address: the PSP's IP address, or "usb", or a serial port as COM5. Without one: the debug monitor of ffxprep.exe if it runs (it hands everything through),
  otherwise the address and the code that it had the last time. Reading the log needs no code, all else does over WLAN; the PSP's menu shows it.
  log [seconds] [file]          what the program prints, from the oldest text that the PSP still has; connects again when the connection breaks, until the time is over
                                (without a number until Ctrl+C). Reports about faults get the functions' names if SYMBOLS=<symbols.txt> is set
  mem  stat  room  threads  sound   free memory, the renderer's counters, the place, the threads, what the sound costs
  where [thread]                where the CPU is, and who called whom on this thread's stack (without a name: the game's)
  read <address> <n> [file]     hexadecimal address, also of the PS2 program: 00300000..02000000, 70000000 = scratchpad
  write <address> <hex bytes>
  shot <file.png>               the picture on the screen; after a fault the game's last one
  pad <buttons> [frames]        cross+up ...: cross circle triangle square up down left right start select l1 r1 l2 r2
  hold  step [frames]  go       the game stands still between two frames, goes on for some, goes on
  jump <room> [entry]           wait <seconds>          quit
  get <file> <file on the PC>   a file in the program's folder, as logs/record_1.log
  files                         all files in the program's folder, with their sizes
  put <file on the PC> [name]   a new file for the program's folder or its folders config, modules, data, tools, checked; the old one becomes <name>.old. For OpenSpira.prx: then "restart"
  config <line;line;...>        config/debug.cfg for the next start: test commands as in src/debug.c. "config" alone deletes it
  restart  exit                 the program starts anew, straight into the game; it ends
  run <file.pbp>                another program in tools/, for measurements (tools/bench.py); it starts this one again
  measure <folder> <room,...> [seconds]     goes to each room (<room> or <room>/<entry>), profiles it for 20 seconds and takes a picture; WLAN may slow the CPU
                                down, USB does not
  disctest <image.iso> [n]      n random pieces and the places around the ends of the parts: the same bytes as in the unsplit image?
  profile <seconds> [file.csv]  records while nothing is sent, then fetches the list and shows where the time of the frames went;
                                "prof ge" before it: the time of the graphics engine alone ("prof noge" ends that)
without a PSP: psp_debug.py report <file.csv> [symbols.txt]     the same for a file that the PSP wrote to logs/ (line "profile" in
                                config/debug.cfg, then L + START in the game) or that "profile" fetched
               psp_debug.py crash <file> [symbols.txt]    logs/crash.log, hang.log or record_1.log, or a log of the monitor, with the functions' names
               psp_debug.py state <file>                  the "state" lines of a log or a recording as a table for each place"""
import bisect, itertools, os, random, re, socket, struct, sys, time, zlib

PORT, RELAY = 7190, 7191
BUTTONS = {n: 1 << b for b, n in enumerate("l2 r2 l1 r1 triangle circle cross square select l3 r3 start up right down left".split())}


class Failure(Exception):
    pass


def percent(v, p):
    v = sorted(v)
    return v[min(len(v) - 1, int(len(v) * p / 100))] if v else 0


def report(path, symbols=None):
    """what the PSP recorded (src/profile.c): the head, a table of the parts of a frame, functions and the CPU's counters if it has them"""
    text = open(path, encoding="latin-1").read().split("\n")
    names, addresses, samples, counters, rows, heading = [], [], [], {}, [], ""
    head, misses, tags, parts = None, [], [], []
    for l in text:
        if l.startswith("# samples"):
            heading = l
        elif l.startswith("# counter"):
            counters[l.split()[2][:-1]] = int(l.split()[3])
        elif l.startswith("#m"):
            misses += [int(x, 16) for x in l.split()[1:]]
        elif l.startswith("#p "):
            tags += bytes.fromhex(l[3:])
        elif l.startswith("#n "):
            parts = l.split()[1:]
        elif l.startswith("#"):
            print(l[2:])
        elif l.startswith("frame,"):
            head = l.split(",")
            if "bones" not in head:  # until 6954b057 this name was wrong: it is the work on the bones; skinning was a part of the figures
                head = ["bones" if x == "skin" else x for x in head]
        elif heading and l:
            samples += [int(x, 16) for x in l.split()]
        elif l:
            rows.append(dict(zip(head, map(int, l.split(",")))))
    if not rows:
        return
    rate = next((int(l.split(" pictures")[0].split()[-1]) for l in text if " pictures a second" in l), 30)
    budget = 1e6 / rate
    inner = head[3:head.index("draws")]
    rooms = []
    for r in rows:
        r["work"] = r["total"] - r["idle"] - r["wait"] - r["ge_wait"] - r.get("loading", 0)  # as prof_work in src/profile.c
        if not rooms or rooms[-1][-1]["room"] != r["room"]:
            rooms.append([])
        rooms[-1].append(r)
    for part in rooms:
        n, time_all = len(part), sum(r["total"] for r in part)
        if n < 10:
            continue
        updates, n = sum(r["updates"] for r in part), sum(r.get("shown", 1) for r in part)
        print("\nroom %d: %d pictures in %.1f s = %.1f a second, %.1f updates a second = speed %.0f %%, %d pictures late" %
              (part[0]["room"], n, time_all / 1e6, n * 1e6 / time_all, updates * 1e6 / time_all, updates * 1e8 / time_all / rate,
               sum(r["total"] > budget * 1.25 for r in part)))
        if 0 < n < len(part):
            for drawn, name in ((1, "with"), (0, "without")):
                v = [r["work"] / 1000 for r in part if r["shown"] == drawn]
                print("  steps %s a picture: %d, work %.1f ms on average, %.1f median, %.1f 95 %%" % (name, len(v), sum(v) / len(v), percent(v, 50), percent(v, 95)))
        n = len(part)
        plain = [r for r in part if not r.get("shown", 1)]
        print("  %-13s %8s %8s %8s %8s   ms%s" % ("", "average", "median", "95 %", "99 %", "; average without a picture" if plain else ""))
        for k in ["total", "work"] + sorted(inner, key=lambda k: -sum(r[k] for r in part)):
            v = [r[k] / 1000 for r in part]
            if max(v) >= 0.02:
                clipped = sum(r[k] >= 262140 for r in part) if k in inner or (k == "total" and "sample" not in head) else 0
                print("  %-13s %8.2f %8.2f %8.2f %8.2f" % (k, sum(v) / n, percent(v, 50), percent(v, 95), percent(v, 99)) +
                      ("     %8.2f" % (sum(r[k] for r in plain) / 1000 / len(plain)) if plain else "") + ("     %d times longer than can be noted" % clipped if clipped else ""))
        gaps = sum(r["total"] > 100000 for r in part)
        print("  steps of more than 100 ms: %d" % gaps + ("; the GE got %d pictures, the display changed %d times" % (sum(r["submitted"] for r in part), sum(r["switched"] for r in part))
                                                          if "submitted" in head else ""))
        print("  a picture: " + ", ".join("%d %s" % (sum(r[k] for r in part) / n, k) for k in head[head.index("draws"):head.index("room")]))
        if "sample" in head:
            print("  a step: " + ", ".join("%.1f %s" % (sum(r[k] for r in part) / n, k) for k in head[head.index("sample") + 1:] if any(r[k] for r in part)))
    if counters:
        c = counters
        print("\nthe CPU: %.1f %% of its time it waited for memory, %.2f %% of the loads and stores missed the data cache; misses: %d data, %d instructions" %
              (100 * c["memory"] / max(1, c["cpu"]), 100 * c["d_miss"] / max(1, c["cached_load"] + c["cached_store"]), c["d_miss"], c["i_miss"]))
        print("  " + ", ".join("%s %d" % x for x in c.items()))
    if not samples:
        return
    if not symbols:
        symbols = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(path))), "symbols.txt")
    if os.path.exists(symbols):
        for l in open(symbols):
            x = l.split()
            if len(x) == 3 and x[1] in "tT":
                addresses.append(int(x[0], 16))
                names.append(x[2])
    else:
        print("\nno %s: the functions have no names" % symbols)
    base = int(heading.split()[-1], 16) - (addresses[names.index("debug_frame")] if "debug_frame" in names else 0)
    end = addresses[-1] + 0x1000 if addresses else 0
    if "sample" in head:  # only whole steps whose samples are all there: both lists keep the last ones, and their lengths differ
        lost = int(heading.split()[4].rstrip(",")) - len(samples)
        whole = [i for i in range(1, len(rows)) if rows[i - 1]["sample"] >= lost]
        if not whole:
            return print("\nno step with all of its samples")
        first, last = rows[whole[0] - 1]["sample"] - lost, rows[whole[-1]]["sample"] - lost
        rows, samples, misses, tags = [rows[i] for i in whole], samples[first:last], misses[first:last], tags[first:last]
        print("\nthe functions in the last %d steps, %.1f s" % (len(rows), sum(r["total"] for r in rows) / 1e6), end="")
    count, code, data, by_part, missed = {}, {}, {}, {}, {}
    for a, m, t in itertools.zip_longest(samples, misses, tags, fillvalue=0):
        i = bisect.bisect_right(addresses, a - base) - 1
        f = names[i] if 0 <= i and a - base < end else "(system)" if a >= 0x80000000 or a < 0x08800000 else "(another module)"
        count[f] = count.get(f, 0) + 1
        code[f] = code.get(f, 0) + (m & 0xFFFF)
        data[f] = data.get(f, 0) + (m >> 16)
        if tags:
            part = parts[t] if t < len(parts) else "?"
            own = by_part.setdefault(part, {})
            own[f] = own.get(f, 0) + 1
            missed[part] = missed.get(part, 0) + (m & 0xFFFF) + ((m >> 16) << 32)
    print("\n%d samples%s:" % (len(samples), "; the cache misses in the time before them, a picture: instructions, data" if misses else ""))
    pictures = max(1, len(rows))
    for f, c in sorted(count.items(), key=lambda x: -x[1])[:50]:
        print("  %5.1f %%  %s" % (100 * c / len(samples), f) + ("  %d %d" % (code[f] / pictures, data[f] / pictures) if misses else ""))
    ms = sum(r["total"] for r in rows) / 1000 / pictures / len(samples)  # of a picture, for each sample
    for part, own in sorted(by_part.items(), key=lambda x: -sum(x[1].values())):
        if sum(own.values()) * ms > 0.3:
            print("  %s %.1f ms%s: %s" % (part, sum(own.values()) * ms, ", misses %d %d" % ((missed[part] & 0xFFFFFFFF) / pictures, (missed[part] >> 32) / pictures) if misses else "",
                                         ", ".join("%s %.2f" % (f, c * ms) for f, c in sorted(own.items(), key=lambda x: -x[1])[:40])))


class Names:
    """the functions' names in the text of a report"""
    def __init__(self, symbols):
        self.table = sorted((int(x[0], 16), x[2]) for x in map(str.split, open(symbols)) if len(x) == 3 and x[1] in "tT")
        self.places = [a for a, _ in self.table]
        self.home = next(a for a, n in self.table if n == "debug_frame")
        self.base = None

    def of(self, a):
        i = bisect.bisect_right(self.places, a - self.base) - 1
        if 0 <= i and a - self.base < self.places[-1] + 0x4000:
            return "%s+%x" % (self.table[i][1], a - self.base - self.places[i])
        return "battle effect +%x" % (a - self.overlay) if self.overlay <= a < self.overlay + 0x40000 else "(not in the program)"

    def line(self, l):
        m = re.search(r"debug_frame at (\w+), overlay_code at (\w+)", l)
        if m:
            self.base, self.overlay = int(m.group(1), 16) - self.home, int(m.group(2), 16)
            return l + ("\nsymbols.txt belongs to another build: the names are wrong" if self.base & 0xFF else "")  # where the system loads programs
        if self.base is None:
            return l
        x = re.search(r"(?:^stack \+\w+: |^cpu |^low |, at |A fault at )([0-9a-f]{8})", l)
        l += "   " + self.of(int(x.group(1), 16)) if x else ""
        return l + ("\n  ra: " + self.of(int(l.split()[8], 16)) if l.startswith("r24 ") else "")


def crash(path, symbols=None):
    names = Names(symbols or os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(path))), "symbols.txt"))
    for l in open(path, encoding="latin-1").read().replace("\r", "").split("\n"):
        print(names.line(l))


def state(path):
    """for each place: the seconds, and average, lowest and highest value of what the PSP noted each second (src/record.c)"""
    places = []
    for l in open(path, encoding="latin-1"):
        m = re.match(r"\s*[\d.]+ state (.*)", l)
        if not m:
            continue
        v = dict(x.split("=") for x in m.group(1).split("|")[0].split() if "=" in x)
        if "room" not in v:
            continue
        key = v["room"].split("/")[0], v.get("battle", "")
        if not places or places[-1][0] != key:
            places.append((key, []))
        places[-1][1].append(v)
    print("%-6s %-10s %5s  %18s  %18s  %18s  %8s %6s  %s" % ("room", "battle", "s", "pictures a second", "speed %", "work ms", "longest", "late", "free KB, clocks"))
    for (room, battle), rows in places:
        def three(k):
            n = [float(r[k]) for r in rows]
            return "%5.1f %5.1f %5.1f" % (sum(n) / len(n), min(n), max(n))
        print("%-6s %-10s %5d  %18s  %18s  %18s  %8d %6d  %d, %s" % (room, battle, len(rows), three("fps"), three("speed"), three("work"), max(int(r["longest"]) for r in rows),
              sum(int(r["late"]) for r in rows), min(int(r["free"]) for r in rows), " ".join(sorted({r["cpu"] for r in rows}))))


class Serial:
    """a serial port, or a named pipe, as a socket"""
    def __init__(self, name):
        import ctypes
        from ctypes import wintypes as w
        self.c, self.w = ctypes, w
        self.k = k = ctypes.WinDLL("kernel32", use_last_error=True)
        k.CreateFileW.restype = w.HANDLE
        path = name if name.startswith("\\\\") else "\\\\.\\" + name
        self.h = w.HANDLE(k.CreateFileW(path, 0xC0000000, 0, None, 3, 0, None))
        if self.h.value == w.HANDLE(-1).value:
            raise OSError("%s: error %d%s" % (name, ctypes.get_last_error(), " (another program has it, as the debug monitor)" if ctypes.get_last_error() == 5 else ""))
        self.pipe = "pipe" in path.lower()
        if not self.pipe:
            dcb = ctypes.create_string_buffer(28)
            struct.pack_into("<I", dcb, 0, 28)
            k.BuildCommDCBW("baud=115200 parity=N data=8 stop=1 dtr=on rts=on", dcb)
            k.SetCommState(self.h, dcb)
            k.SetCommTimeouts(self.h, struct.pack("<5I", 0xFFFFFFFF, 0xFFFFFFFF, 50, 0, 5000))  # a read returns what is there, or after 50 ms
        self.limit = 30

    def settimeout(self, s):
        self.limit = s

    def recv(self, most):
        c, end = self.c, time.time() + self.limit
        buf, n = c.create_string_buffer(most), self.w.DWORD()
        while True:
            if self.pipe:
                if not self.k.PeekNamedPipe(self.h, None, 0, None, c.byref(n), None):
                    return b""
                if n.value and not self.k.ReadFile(self.h, buf, min(most, n.value), c.byref(n), None):
                    return b""
            elif not self.k.ReadFile(self.h, buf, most, c.byref(n), None):
                return b""
            if n.value:
                return buf.raw[:n.value]
            if time.time() >= end:
                raise TimeoutError
            time.sleep(0.01)

    def sendall(self, data):
        n = self.w.DWORD()
        if not self.k.WriteFile(self.h, data, len(data), self.c.byref(n), None) or n.value != len(data):
            raise OSError("the port takes nothing")

    def close(self):
        self.k.CloseHandle(self.h)


def usb_port():
    """the serial port that Windows gave to the PSP (usblink/usblink.h)"""
    import winreg
    def names(key, get):
        for i in range(1000):
            try:
                yield get(key, i)
            except OSError:
                return
    try:
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"HARDWARE\DEVICEMAP\SERIALCOMM") as k:
            there = {v[1] for v in names(k, winreg.EnumValue)}
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"SYSTEM\CurrentControlSet\Enum\USB") as usb:
            for d in names(usb, winreg.EnumKey):
                if d.upper().startswith("VID_054C&PID_0CDC"):
                    with winreg.OpenKey(usb, d) as k:
                        for i in names(k, winreg.EnumKey):
                            try:
                                with winreg.OpenKey(k, i + r"\Device Parameters") as p:
                                    port = winreg.QueryValueEx(p, "PortName")[0]
                            except OSError:
                                continue
                            if port in there:
                                return port
    except OSError:
        pass
    raise OSError("no PSP on the USB cable: Debugging: USB on the PSP?")


class Psp:
    def __init__(self, address, code):
        self.address, self.code, self.session, self.position, self.names = address, code, "0", 0, None
        self.connect()

    def connect(self):
        a = usb_port() if self.address.lower() == "usb" else self.address
        self.log_text, self.reply, self.end, self.ends, self.greeting, self.buf, self.left = b"", b"", None, [], None, b"", 0
        if a.upper().startswith("COM") or a.startswith("\\\\"):
            self.s, word = Serial(a), "%06x" % random.getrandbits(24)
        else:
            host, _, port = a.partition(":")
            self.s, word = socket.create_connection((host, int(port or PORT)), 10), ""
        self.s.settimeout(1)
        end = time.time() + 10
        while not self.greeting or (self.greeting[3:] or [""]) != [word]:  # the answer to our word: what came before is another program's
            if time.time() > end:
                raise Failure("no answer from the port's debugging connection")
            if word:
                self.s.sendall(b"\nhello %s\n" % word.encode())
            try:
                self.more()
            except TimeoutError:
                pass
        self.s.settimeout(30)
        if self.greeting[2] == "code" and self.code:
            self.ask("code " + self.code)

    def more(self):
        """takes in what has arrived: bytes of the log, pieces of an answer, control lines"""
        d = self.s.recv(65536)
        if not d:
            raise ConnectionError("the PSP closed the connection")
        self.buf += d
        while self.buf:
            if self.left:
                n = min(self.left, len(self.buf))
                self.reply += self.buf[:n]
                self.left -= n
                self.buf = self.buf[n:]
                continue
            i = self.buf.find(b"\1")
            text = self.buf if i < 0 else self.buf[:i]
            self.log_text += text
            self.position += len(text)
            self.buf = self.buf[len(text):]
            if not self.buf:
                return
            i = self.buf.find(b"\n")
            if i < 0:
                return
            w, self.buf = self.buf[1:i].decode("latin-1").split(" "), self.buf[i + 1:]
            if w[0] == "hello":
                self.greeting, self.log_text = w[1:], b""
            elif w[0] == "log":
                lost = int(w[2]) - self.position if w[1] == self.session else 0
                if w[1] != self.session and self.session != "0":
                    self.log_text += b"[the program was started anew]\n"
                if lost > 0:
                    self.log_text += b"[%d bytes lost]\n" % lost
                self.session, self.position = w[1], int(w[2])
            elif w[0] == "reply":
                self.left = int(w[1])
            elif w[0] == "wait":  # it still works, e.g. checks a large file
                continue
            else:  # ok, error
                self.end = " ".join(w)
                self.ends.append(self.end)

    def raw(self, text):
        """sends a command, returns its answer's bytes"""
        self.reply, self.end = b"", None
        self.s.sendall(text.encode() + b"\n")
        while self.end is None:
            self.more()
        if self.end != "ok":
            raise Failure(self.end)
        return self.reply

    def ask(self, text):
        return self.raw(text).decode("latin-1").splitlines()

    def log(self, seconds, name=None):
        end, out, half = time.time() + seconds if seconds else None, open(name, "ab") if name else None, b""
        symbols = Names(os.environ["SYMBOLS"]) if os.environ.get("SYMBOLS") else None
        try:
            self.s.sendall(b"watch %s %d\n" % (self.session.encode(), self.position))
            self.s.settimeout(0.5)
            heard = time.time()
            while not end or time.time() < end:
                try:
                    try:
                        self.more()
                        heard = time.time()
                    except TimeoutError:
                        if time.time() > heard + 10:
                            raise ConnectionError("nothing for ten seconds")
                except OSError as e:
                    print("[%s]" % e, flush=True)
                    self.s.close()
                    while not end or time.time() < end:
                        time.sleep(2)
                        try:
                            self.connect()
                            self.s.sendall(b"watch %s %d\n" % (self.session.encode(), self.position))
                            self.s.settimeout(0.5)
                            heard = time.time()
                            break
                        except (OSError, Failure):
                            pass
                text, self.log_text = self.log_text, b""
                if out:
                    out.write(text)
                    out.flush()
                lines = (half + text).split(b"\n")
                half = lines.pop()
                for l in lines:
                    l = l.decode("latin-1")
                    print(symbols.line(l) if symbols else l, flush=True)
        except KeyboardInterrupt:
            pass
        self.s.settimeout(30)

    def shot(self, name):
        head, data = self.raw("shot").split(b"\n", 1)
        width, height, form, size = map(int, head.split()[1:])
        n = width * height
        if form == 3:
            rgb = bytearray(n * 3)
            for i in range(3):
                rgb[i::3] = data[i::4]
        else:
            bits = [(5, 6, 5), (5, 5, 5), (4, 4, 4)][form]
            rgb = bytearray()
            for v in struct.unpack("<%dH" % n, data):
                for b in bits:
                    rgb.append((v & (1 << b) - 1) * 255 // ((1 << b) - 1))
                    v >>= b
        rows = b"".join(b"\0" + bytes(rgb[y * width * 3:(y + 1) * width * 3]) for y in range(height))
        chunk = lambda kind, d: struct.pack(">I", len(d)) + kind + d + struct.pack(">I", zlib.crc32(kind + d))
        with open(name, "wb") as f:
            f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
                    chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))
        print("%s: %d x %d" % (name, width, height))

    def put(self, path, name):
        import base64
        data, start = open(path, "rb").read(), time.time()
        waiting = 0
        self.ask("put 0")
        try:
            self.ask("over " + name)  # the folder, too: the file is collected there
        except Failure:
            pass  # an older program does not know it, or only for files beside it
        self.ends = []
        for at in [*range(0, len(data), 512), len(data)]:  # up to 48 pieces are under way; the last step sends nothing
            piece = data[at:at + 512]
            if piece:
                self.s.sendall(b"put %x %s\n" % (at, base64.b64encode(piece)))
                waiting += 1
            while waiting > (47 if piece else 0):
                while not self.ends:
                    self.more()
                if self.ends.pop(0) != "ok":
                    raise Failure(self.end)
                waiting -= 1
        self.ask("place %s %d %x" % (name, len(data), zlib.crc32(data)))
        print("%s: %d bytes in %.0f s" % (name, len(data), time.time() - start))

    def disctest(self, image, count):
        size, part = os.path.getsize(image), 1 << 30
        ends = list(range(part, size, part)) + [size]
        pieces = [(e - back, n) for e in ends for back, n in ((1, 2), (3, 4099), (2048, 4096), (4097, 65537), (1 << 20, (2 << 20) + 5))]
        pieces += [(size - 1, 1), (size, 100), (size + (5 << 30), 100)]
        rnd = random.Random(1)
        pieces += [(rnd.randrange(size), 1 << rnd.randrange(18)) for _ in range(count)]
        bad = 0
        with open(image, "rb") as f:
            for at, n in pieces:
                f.seek(at)
                d = f.read(n)
                want = "crc %08x of %d bytes" % (zlib.crc32(d), len(d))
                got = self.ask("disc %x %d" % (at, n))[0]
                if got != want:
                    bad += 1
                    print("position %d, %d bytes: %s, the image has %s" % (at, n, got, want))
        print("%d pieces compared, %d wrong" % (len(pieces), bad))
        return bad

    def run(self, text):
        w = text.split()
        if not w:
            return
        name, a = w[0], w[1:]
        if name == "log":
            self.log(float(a[0]) if a else 0, a[1] if len(a) > 1 else None)
        elif name == "measure":  # each place anew, or the one before would count
            seconds = a[2] if len(a) > 2 else "20"
            os.makedirs(a[0], exist_ok=True)
            for place in a[1].split(","):
                room, _, entry = place.partition("/")
                self.ask("jump %s %s" % (room, entry or 0))
                for i in range(60):
                    time.sleep(1)
                    try:
                        now = self.ask("room")[0]
                        if now.startswith("room=%s/" % room) and " at=" in now:
                            break
                    except Failure:
                        pass  # the game has not begun
                else:
                    print("room %s: not reached" % room)
                    continue
                time.sleep(5)
                self.run("profile %s %s" % (seconds, os.path.join(a[0], "room%s.csv" % room)))
                self.run("shot " + os.path.join(a[0], "room%s.png" % room))
        elif name == "get":
            head, data = self.raw("get " + a[0]).split(b"\n", 1)
            open(a[1], "wb").write(data)
            print("%s: %d bytes" % (a[1], len(data)))
        elif name == "put":
            self.put(a[0], a[1] if len(a) > 1 else os.path.basename(a[0]))
        elif name == "config":
            lines = [l.strip() for l in text[len("config"):].split(";") if l.strip()]
            self.ask("config " + "".join(l + "\n" for l in lines).encode().hex())
        elif name == "where" and os.environ.get("SYMBOLS"):
            names = Names(os.environ["SYMBOLS"])
            print("\n".join(map(names.line, self.ask(text))))
        elif name in ("restart", "exit", "run"):
            self.ask(text)
            raise EOFError
        elif name == "shot":
            self.shot(" ".join(a) or "psp.png")
        elif name == "profile":
            path = " ".join(a[1:]) or "profile.csv"
            self.ask("prof on")
            time.sleep(float(a[0]))
            self.ask("prof off")
            lines = self.ask("prof get")
            with open(path, "w", newline="\n") as f:
                f.write("\n".join(lines) + "\n")
            report(path, os.environ.get("SYMBOLS"))
        elif name == "wait":
            time.sleep(float(a[0]))
        elif name == "disctest":
            count = int(a.pop()) if a[-1].isdigit() else 200
            self.disctest(" ".join(a), count)
        elif name == "pad":
            bits = 0
            for b in a[0].split("+"):
                if b not in BUTTONS:
                    raise Failure("no button " + b)
                bits |= BUTTONS[b]
            self.ask("pad %x %s" % (bits, a[1] if len(a) > 1 else 3))
        elif name == "read":
            lines = self.ask("read %s %s" % (a[0], a[1]))
            if len(a) > 2:
                open(" ".join(a[2:]), "wb").write(bytes.fromhex("".join(l.split()[1] for l in lines)))
            else:
                for l in lines:
                    at, _, d = l.partition(" ")
                    print(at, " ".join(d[i:i + 8] for i in range(0, len(d), 8)))
        elif name == "jump":
            self.ask("jump %s %s" % (a[0], a[1] if len(a) > 1 else 0))
        elif name == "quit":
            raise EOFError
        else:
            print("\n".join(self.ask(text)) or "ok")


def last_connection():
    """the debug monitor that runs now, or where it was the last time"""
    try:
        socket.create_connection(("127.0.0.1", RELAY), 1).close()
        return "127.0.0.1:%d" % RELAY, ""
    except OSError:
        pass
    try:
        with open(os.path.join(os.environ.get("APPDATA", ""), "OpenSpira PSP", "debug.txt"), encoding="utf-8-sig") as f:
            v = dict(l.strip().split("=", 1) for l in f if "=" in l)
        return v["address"], v.get("code", "")
    except (OSError, KeyError):
        sys.exit("The debug monitor does not run and has no address from before: give the PSP's address.")


def main():
    args = sys.argv[1:]
    if len(args) > 1 and args[0] in ("crash", "report", "state"):
        return {"crash": crash, "report": report, "state": state}[args[0]](*args[1:3])
    if args and args[0] in ("-h", "--help"):
        sys.exit(__doc__)
    if args and re.match(r"(?i)usb$|com\d+$|\\\\|[\w-]*[.:]\S*$|localhost$", args[0]):
        address = args.pop(0)
        code = args.pop(0) if args and re.match(r"\w*\d\w*$", args[0]) else ""
    else:
        address, code = last_connection()
    try:
        psp = Psp(address, code)
        failed = 0
        for c in args:  # one that fails does not keep the others from running
            try:
                psp.run(c)
            except (Failure, IndexError, ValueError) as e:
                print("%s: %s" % (c, e))
                failed = 1
        if failed:
            sys.exit(1)
        while not args:
            try:
                psp.run(input("> "))
            except (Failure, IndexError, ValueError) as e:
                print(e)
    except EOFError:
        pass
    except (Failure, OSError) as e:
        sys.exit(str(e))


if __name__ == "__main__":
    main()
