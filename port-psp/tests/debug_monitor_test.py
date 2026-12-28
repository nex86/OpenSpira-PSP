#!/usr/bin/env python3
"""Test of the debug monitor in ffxprep.exe against a PSP that is made up here and speaks the protocol of src/debug_link.h, over TCP and over a named
pipe, which takes the place of the serial port.
usage: debug_monitor_test.py <ffxprep.exe> <empty work folder> [part of a test's name]
       debug_monitor_test.py show <port>      only the PSP, for a look at the window: a game that runs, and crashes after 15 seconds"""
import atexit, ctypes, glob, os, random, re, select, socket, struct, subprocess, sys, threading, time

kernel = ctypes.WinDLL("kernel32", use_last_error=True)
bad = 0


def check(what, ok, more=""):
    global bad
    print(("ok    " if ok else "WRONG ") + what, flush=True)
    if not ok:
        bad += 1
        print("      " + ascii(more)[:1500])


def until(what, seconds=15):
    end = time.time() + seconds
    while time.time() < end:
        if what():
            return True
        time.sleep(0.02)
    return False


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class Tcp:
    def __init__(self, port):
        self.port, self.address, self.s = port, "127.0.0.1:%d" % port, None
        self.listener = socket.create_server(("127.0.0.1", port))
        self.listener.settimeout(0.05)

    def accept(self):
        try:
            self.s = self.listener.accept()[0]
            self.s.settimeout(20)
            return True
        except TimeoutError:
            return False

    def recv(self):
        if not select.select([self.s], [], [], 0)[0]:
            return b""
        d = self.s.recv(4096)
        if not d:
            raise ConnectionError
        return d

    def send(self, d):
        self.s.sendall(d)

    def close(self):
        """at once: what is still on its way is lost"""
        self.s.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("hh", 1, 0))
        self.s.close()


class Pipe:
    def __init__(self):
        self.address = r"\\.\pipe\openspira_test_%d" % random.getrandbits(32)
        self.h = ctypes.c_void_p(kernel.CreateNamedPipeW(self.address, 3, 1, 1, 8192, 2048, 0, None))  # both ways, PIPE_NOWAIT
        self.n = ctypes.c_uint()

    def accept(self):
        time.sleep(0.02)
        return not kernel.ConnectNamedPipe(self.h, None) and ctypes.get_last_error() == 535  # ERROR_PIPE_CONNECTED

    def recv(self):
        if not kernel.PeekNamedPipe(self.h, None, None, None, ctypes.byref(self.n), None):
            raise ConnectionError
        if not self.n.value:
            return b""
        b = ctypes.create_string_buffer(self.n.value)
        kernel.ReadFile(self.h, b, len(b), ctypes.byref(self.n), None)
        return b.raw[:self.n.value]

    def send(self, d):
        while d:
            if not kernel.WriteFile(self.h, d[:4096], len(d[:4096]), ctypes.byref(self.n), None):
                raise ConnectionError
            d = d[self.n.value:]
            if not self.n.value:
                time.sleep(0.001)

    def close(self):
        kernel.DisconnectNamedPipe(self.h)


class Psp(threading.Thread):
    BLOB = bytes(random.getrandbits(8) for _ in range(1000)) + b"\1ok\n\1error no\n\1reply 5\n\1hello a b free c\n" + b"\1" * 50
    BLOB += bytes(random.getrandbits(8) for _ in range(261120 - len(BLOB)))

    def __init__(self, link, code=None):
        super().__init__(daemon=True)
        self.link, self.code = link, code
        self.lock = threading.Lock()
        self.deaf = self.connections = self.back = self.sent = self.again = 0
        # deaf: so many hellos get no answer; back: the log begins so many bytes earlier than the PC wants; again: bytes that did not arrive before a break
        self.old = b""  # what the PC gets first: the rest of an earlier connection
        self.silent = self.cut = self.ended = self.connected = False
        self.asked = []
        self.restart()

    def restart(self):
        self.cut = True
        until(lambda: not self.connected)
        self.session, self.text, self.oldest, self.holes = "%08x" % random.getrandbits(32), b"", 0, []

    def say(self, text):
        with self.lock:
            self.text += text

    def lose(self, n):
        """n bytes that the PC did not get in time"""
        self.settled()
        with self.lock:
            self.holes.append((len(self.text), len(self.text) + n))
            self.text += b"?" * n

    def settled(self):
        until(lambda: self.at == len(self.text))

    def run(self):
        while not self.ended:
            self.at, self.cut = 0, False
            if not self.link.accept():
                continue
            self.connections += 1
            self.connected = True
            self.known, self.watching, line = self.code is None, False, b""
            try:
                self.link.send(self.old or self.hello(b""))
                while not self.cut and not self.ended:
                    if self.silent:
                        time.sleep(0.01)
                        continue
                    line += self.link.recv()
                    while b"\n" in line and not self.cut:
                        one, line = line.split(b"\n", 1)
                        self.answer(one)
                    if not self.more():
                        time.sleep(0.001)
                if self.cut and self.watching:  # the last piece arrives in part
                    d = self.text[self.at:self.at + 1000]
                    self.link.send(d[:len(d) // 2])
                    self.sent = self.at + len(d)
            except ConnectionError:
                pass
            self.link.close()
            self.connected = False

    def hello(self, word):
        return b"\1hello 0.1.0 %s %s%s\n" % (self.session.encode(), b"free" if self.code is None else b"code", word)

    def more(self, most=4096):
        """some bytes of the log"""
        with self.lock:
            for start, end in self.holes:
                if self.at == start and self.watching:
                    self.at = end
                    self.link.send(b"\1log %s %d\n" % (self.session.encode(), end))
            stop = min([h[0] for h in self.holes if h[0] > self.at] + [len(self.text), self.at + random.choice((1, 7, 300, most))])
            d = self.text[self.at:stop]
        if self.watching and d:
            self.link.send(d)
            self.at += len(d)
            self.sent = self.at
        return self.watching and d

    def reply(self, d):
        while d:
            n = random.choice((1, 100, 5000, 50000))
            self.link.send(b"\1reply %d\n" % len(d[:n]))
            self.link.send(d[:n])
            d = d[n:]
            self.more(50)

    def answer(self, line):
        w = line.split(b" ")
        if w[0] == b"hello":
            self.deaf -= 1
            if self.deaf < 0:
                self.link.send(self.hello(b" " + w[1]))
        elif w[0] == b"watch":
            same = w[1].decode() == self.session
            self.again += self.sent - int(w[2]) if same else 0
            self.at = max(self.oldest, int(w[2]) - self.back if same else 0)
            self.link.send(b"\1log %s %d\n" % (self.session.encode(), self.at))
            self.watching = True
        elif w[0] == b"code":
            self.known = self.code is None or w[1] == self.code
            self.link.send(b"\1ok\n" if self.known else b"\1error wrong code\n")
        elif not self.known:
            self.link.send(b"\1error the code is missing\n")
        else:
            self.asked.append(line)
            if w[0] == b"echo":
                self.reply(line[5:])
            elif w[0] == b"blob":
                self.reply(self.BLOB)
            elif w[0] == b"break":
                self.link.send(b"\1reply 1000\nthe first part")
                raise ConnectionError
            elif w[0] == b"shot":
                self.reply(b"shot 480 272 0 261120\n" + b"".join(struct.pack("<H", x * 31 // 479 | (y * 63 // 271) << 5) for y in range(272) for x in range(480)))
            else:
                self.link.send(b"\1error commands: echo, blob, shot\n")
                return
            self.link.send(b"\1ok\n")


class Monitor:
    """ffxprep.exe monitor"""

    def __init__(self, name, address, *options, relay=None):
        self.folder = os.path.join(work, name)
        os.makedirs(self.folder)
        self.file, self.relay = os.path.join(self.folder, "log ä.txt"), relay or free_port()
        self.out, self.err = os.path.join(self.folder, "out"), os.path.join(self.folder, "err")
        with open(self.out, "wb") as o, open(self.err, "wb") as e:
            self.p = subprocess.Popen([exe, "monitor", address, "--save", self.file, "--relay", str(self.relay), *options], stdout=o, stderr=e)
        atexit.register(self.p.kill)

    def saved(self, name=None):
        with open(name or self.file, "rb") as f:
            return f.read()

    def has(self, text, seconds=15):
        return until(lambda: os.path.exists(self.file) and self.saved() == text, seconds)

    def notes(self):
        return self.saved(self.err).decode()

    def others(self, end):
        return sorted(f for f in glob.glob(self.folder + "/2*") if re.search(r"\d{4}-\d\d-\d\d \d\d-\d\d-\d\d( \d+)?" + end + "$", f))

    def stop(self):
        self.p.kill()
        self.p.wait()


class Client:
    """another program on this PC, at the relay"""

    def __init__(self, port):
        until(lambda: self.open(port))
        self.s.settimeout(20)
        self.buf, self.log, self.places = b"", b"", []
        self.first = self.control()

    def open(self, port):
        try:
            self.s = socket.create_connection(("127.0.0.1", port), 5)
            return True
        except OSError:
            return False

    def fill(self):
        d = self.s.recv(65536)
        if not d:
            raise ConnectionError
        self.buf += d

    def control(self):
        """the next line that is not of the log; the log's bytes before it are kept"""
        while True:
            i = self.buf.find(b"\1")
            if i < 0:
                self.log, self.buf = self.log + self.buf, b""
            elif b"\n" in self.buf[i:]:
                self.log += self.buf[:i]
                line, self.buf = self.buf[i + 1:].split(b"\n", 1)
                if not line.startswith(b"log"):
                    return line.decode()
                self.places.append((len(self.log), line.decode()))
                continue
            self.fill()

    def send(self, line):
        self.s.sendall(line.encode() + b"\n")

    def ask(self, line):
        self.send(line)
        d = b""
        while True:
            l = self.control()
            if not l.startswith("reply "):
                return d, l
            n = int(l[6:])
            while len(self.buf) < n:
                self.fill()
            d, self.buf = d + self.buf[:n], self.buf[n:]

    def until(self, size):
        return until(lambda: self.ask("echo x") and len(self.log) >= size)


def lines(n):
    """a log: any bytes but \\1, long and short lines, empty ones"""
    return b"".join(b"%9.3f " % (i / 30) + bytes(random.choice(b"\0\2\3\t\r\x7f\x80\xe4\xff" + bytes(range(32, 127)) * 3) for _ in range(random.choice((0, 5, 60, 300)))) + b"\n" for i in range(n))


def start(name, *options, code=None, link=None, **more):
    psp = Psp(link or Tcp(free_port()), code)
    return psp, lambda: (psp.start(), Monitor(name, psp.link.address, *options, **more))[1]


def test_log():
    psp, begin = start("log")
    psp.say(lines(2000))
    m = begin()
    c = Client(m.relay)
    until(lambda: "Connected" in m.notes())
    for i in range(30):
        psp.say(lines(50))
        check("an answer between the log's bytes", c.ask("echo %d" % i) == (b"%d" % i, "ok")) if i % 10 == 0 else c.ask("echo x")
    psp.say(b"the last line is not complete")
    check("the file is the log, %d bytes" % len(psp.text), m.has(psp.text))
    check("so is the output", until(lambda: m.saved(m.out).replace(b"\r\n", b"\n") == psp.text[:psp.text.rfind(b"\n") + 1]))
    check("an answer that is an error", c.ask("what") == (b"", "error commands: echo, blob, shot"))
    check("the PSP got the commands", len(psp.asked) == 31, psp.asked)
    m.stop()


def test_break(link=None, name="break"):
    psp, begin = start(name, link=link)
    if link:
        psp.old, psp.deaf = b"rest of a picture \1reply 70000\n\1ok\n\1hello 9 9 free 12345678\n\1log 9 9\nold", 2
        psp.back = 100
    psp.say(lines(300))
    m = begin()
    c = Client(m.relay)
    for i in range(4):
        psp.say(lines(400))
        until(lambda: psp.at > 5000 * i)
        psp.say(lines(3000))
        if i == 2:
            check("an answer that breaks off", c.ask("break") == (b"", "error the connection broke"))
        psp.cut = True
        check("connection %d" % (i + 2), until(lambda: psp.connections == i + 2))
    psp.say(lines(100))
    check("nothing is lost or doubled, %d bytes; %d were on their way when it broke" % (len(psp.text), psp.again), m.has(psp.text) and psp.again > 0, m.notes())
    check("it is one file", m.others(".log") == [])
    check("the next answer", c.ask("blob") == (psp.BLOB, "ok"))
    psp.ended = True
    m.stop()


def test_pipe():
    test_break(Pipe(), "pipe")


def test_pipe_commands():
    psp, begin = start("pipe_commands", "--code", "4711", code=b"4711", link=Pipe())
    psp.say(lines(300))
    m = begin()
    until(lambda: "Connected" in m.notes())
    c = Client(m.relay)
    psp.say(lines(300))
    until(lambda: c.ask("echo a") == (b"a", "ok"))
    check("a binary answer over the pipe", c.ask("blob") == (psp.BLOB, "ok"))
    check("and the log", m.has(psp.text))
    psp.ended = True
    m.stop()


def test_lost():
    psp, begin = start("lost")
    psp.say(lines(100) + b"in the middle of")
    m = begin()
    first = psp.text
    check("the log before", m.has(first))
    psp.lose(1234)
    psp.say(b"a line\n" + lines(10))
    check("a line tells how much is lost", m.has(first + b"\n[1234 bytes lost]\n" + psp.text[len(first) + 1234:]), m.saved()[-300:])
    c = Client(m.relay)
    c.send("watch %s 0" % psp.session)
    c.until(len(psp.text) - 1234)
    check("the relay's client learns it, too", c.log == psp.text.replace(b"?" * 1234, b"") and [p for _, p in c.places] == ["log %s 0" % psp.session, "log %s %d" % (psp.session, len(first) + 1234)], c.places)
    m.stop()
    psp, begin = start("begun")
    psp.say(lines(100))
    psp.oldest = 5000
    m = begin()
    check("the PSP has not all from the beginning", m.has(b"[the first 5000 bytes are not there any more]\n" + psp.text[5000:]))
    m.stop()


def test_session():
    psp, begin = start("session")
    psp.say(lines(200) + b"it ends here")
    m = begin()
    first = psp.text
    m.has(first)
    c = Client(m.relay)
    c.send("watch 0 0")
    c.until(len(first))
    old = psp.session
    psp.restart()
    psp.say(lines(300))
    check("a new session has its own file", until(lambda: [m.saved(f) for f in m.others(".log")] == [psp.text]), m.others(""))
    check("the old one is complete", m.saved() == first)
    check("a note tells it", "started anew" in m.notes())
    check("the output has both logs", until(lambda: m.saved(m.out).replace(b"\r\n", b"\n") == first + b"\n" + psp.text))
    until(lambda: "ok" in c.ask("echo a"))
    c.until(len(first + psp.text))
    check("the relay's client gets both", c.log == first + psp.text and c.places == [(0, "log %s 0" % old), (len(first), "log %s 0" % psp.session)], c.places)
    m.stop()


def test_code():
    psp, begin = start("wrong_code", "--code", "123", code=b"4711")
    psp.say(lines(100))
    m = begin()
    check("a wrong code is told", until(lambda: "does not take the code: wrong code" in m.notes()), m.notes())
    check("the log comes without a code", m.has(psp.text))
    c = Client(m.relay)
    check("the relay asks for a code", c.first == "hello 0.1.0 %s code" % psp.session, c.first)
    check("and has none that is right", c.ask("code 123") == (b"", "error wrong code"))
    check("a command without the code", c.ask("echo a") == (b"", "error the code is missing"))
    psp.cut = True
    until(lambda: psp.connections == 2 and "Connected" in m.notes().split("Not connected")[-1])
    time.sleep(0.5)
    check("it is not sent again", m.notes().count("does not take") == 1, m.notes())
    m.stop()
    psp, begin = start("right_code", "--code", "4711", code=b"4711")
    psp.say(lines(100))
    m = begin()
    m.has(psp.text)
    c = Client(m.relay)
    check("a right code opens the relay for all", until(lambda: c.ask("echo a") == (b"a", "ok")) and Client(m.relay).first == "hello 0.1.0 %s free" % psp.session)
    check("hello with a word", (c.send("hello abc"), c.control())[1] == "hello 0.1.0 %s free abc" % psp.session)
    check("the relay's code: right, wrong, none", [c.ask(l)[1] for l in ("code 4711", "code 4712", "code")] == ["ok", "error wrong code", "error wrong code"])
    check("commands that would stop the queue", [c.ask(l)[1] for l in ("", "watch", "watch x")] == ["error no command for the PSP"] * 3)
    c.send("POST / HTTP/1.1")
    try:
        check("no way in for web pages", c.ask("echo a") is None)
    except ConnectionError:
        check("no way in for web pages", True)
    m.stop()


def test_report():
    psp, begin = start("report")
    report = b"OpenSpira 0.1.0, build 12345678\n\xe4 cause\n\nlog:\n    1.234 state fps=30\n"
    psp.say(lines(20) + b"=== crash.txt\n" + report[:30])
    m = begin()
    until(lambda: psp.at == len(psp.text))
    psp.cut = True
    until(lambda: psp.connections == 2)
    psp.say(report[30:] + b"=== end\n" + lines(5))
    psp.say(b"   12.345 === hang.txt\nhangs\n   12.346 === end\n")
    check("a crash's report is a file of its own, also after a break", until(lambda: [m.saved(f) for f in m.others(" crash.txt")] == [report]), os.listdir(m.folder))
    check("and a hang's", until(lambda: [m.saved(f) for f in m.others(" hang.txt")] == [b"hangs\n"]), os.listdir(m.folder))
    check("both are announced", re.search(r"has crashed. The report: .* crash.txt\s+OpenSpira hangs. The report: .* hang.txt", m.notes()), m.notes())
    check("they are in the log, too", m.has(psp.text))
    m.stop()


def test_relay():
    psp, begin = start("relay")
    psp.say(lines(500))
    m = begin()
    until(lambda: "Connected" in m.notes())
    results = []

    def client(i):
        c = Client(m.relay)
        c.send("watch 0 0")
        for n in range(12):
            text = b"%d: \xe4 %d" % (i, n) * 40
            results.append(c.ask("blob") == (psp.BLOB, "ok") if n % 4 == i else c.ask("echo " + text.decode("latin-1").replace("\xe4", "ae")) == (text.replace(b"\xe4", b"ae"), "ok"))
        while not stop.is_set() or len(c.log) < len(psp.text):
            c.ask("echo x")
        results.append(c.log == psp.text and len(c.places) == 1)

    stop = threading.Event()
    clients = [threading.Thread(target=client, args=(i,)) for i in range(3)]
    for t in clients:
        t.start()
    for i in range(40):
        psp.say(lines(30))
        time.sleep(0.05)
    stop.set()
    for t in clients:
        t.join(60)
    check("three clients at once: their own answers, binary ones of 261120 bytes, and each the whole log", results == [True] * 39, results)
    c = Client(m.relay)
    c.send("watch %s %d" % (psp.session, len(psp.text) - 100))
    c.until(100)
    check("a client goes on where it was", c.log == psp.text[-100:], c.log)
    again = Monitor("relay_taken", psp.link.address, relay=m.relay)
    check("a relay's port that is taken is told", until(lambda: "is taken" in again.notes()), again.notes())
    again.stop()
    psp.ended = True
    psp.link.listener.close()
    until(lambda: "Not connected" in m.notes())
    check("without a PSP", c.ask("echo a") == (b"", "error not connected"))
    m.stop()


def test_memory():
    psp, begin = start("memory")
    psp.say(lines(200) * 260)
    m = begin()
    check("a log of %d bytes" % len(psp.text), m.has(psp.text, 60))
    c = Client(m.relay)
    c.send("watch 0 0")
    c.until(4 << 20)
    check("the relay has its last 4 MB", len(c.log) == 4 << 20 and psp.text.endswith(c.log) and c.places == [(0, "log %s %d" % (psp.session, len(psp.text) - (4 << 20)))], (len(c.log), c.places))
    m.stop()


def test_silence():
    psp, begin = start("silence")
    psp.say(lines(100))
    m = begin()
    m.has(psp.text)
    psp.silent, t = True, time.time()
    psp.say(lines(100))
    until(lambda: "Nothing came for 10 seconds" in m.notes(), 20)
    t = time.time() - t
    check("ten seconds of silence end the connection: %.1f s" % t, 9 < t < 11.5)
    psp.silent, psp.cut = False, True
    check("and it goes on", m.has(psp.text))
    m.stop()


def test_end():
    psp, begin = start("end", "--seconds", "3")
    psp.say(lines(10))
    t = time.time()
    m = begin()
    check("it ends after 3 seconds, exit code 0", m.p.wait(20) == 0 and 2.5 < time.time() - t < 6 and m.saved() == psp.text, time.time() - t)
    m = Monitor("nobody", "127.0.0.1:%d" % free_port(), "--seconds", "5")
    check("nobody there: exit code 1, no file", m.p.wait(20) == 1 and not os.path.exists(m.file) and m.notes().count("ConnectionRefused") == 1, m.notes())
    m = Monitor("no_port", "COM250", "--seconds", "1")
    check("no such serial port", m.p.wait(20) == 1 and "COM250" in m.notes(), m.notes())
    m = Monitor("no_usb", "usb", "--seconds", "1")
    check("no PSP on the cable", m.p.wait(20) == 1 and "No PSP" in m.notes(), m.notes())


def show(port):
    psp = Psp(Tcp(port), b"4711")
    psp.start()
    for i in range(10 ** 6):
        t = b"%9.3f " % i
        psp.say(t + b"state fps=%.1f speed=%d work=%.1fms free=%dKB clock=333/166 battery=%d%% room=%d/0 story=1300\n" % (29.9 - i % 3, 100 - i % 4, 28.2 + i % 5, 5120 - i, 87, 132))
        psp.say(t + b"files: door.bin, 20480 bytes\n" + (t + b"memory card: cluster 12 cannot be read (ECC)\n" if i % 7 == 3 else b""))
        if i == 15:
            psp.say(b"=== crash.txt\nOpenSpira 0.1.0, build 12345678, disc 90\naddress error (load) at 08812345\n=== end\n")
        time.sleep(1)


if sys.argv[1] == "show":
    show(int(sys.argv[2]))
exe, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
random.seed(7)
for name, test in list(globals().items()):
    if name.startswith("test_") and (len(sys.argv) < 4 or sys.argv[3] in name):
        print("--", name[5:])
        test()
print("%d wrong" % bad)
sys.exit(bad != 0)
