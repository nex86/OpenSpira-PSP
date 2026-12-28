#!/usr/bin/env python3
"""Test of the debugging connection (src/debug_net.c) against a running program, in the emulator or on a PSP.
usage: net_test.py <address> <code> <unsplit image of the same disc>        (the game goes on afterwards)
       net_test.py <address> <code> files <OPENSPIRA in the emulator>       (only the commands for files; what it writes there goes away again)"""
import os, shutil, socket, struct, sys, tempfile, time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
from psp_debug import PORT, Failure, Psp

failed = 0


def check(ok, what):
    global failed
    print(("ok      " if ok else "FAILED  ") + what)
    failed += not ok


def fails(psp, command, text):
    try:
        psp.ask(command)
        check(False, command)
    except Failure as e:
        check(text in str(e), "%s: %s" % (command[:40], str(e)[:60]))


def files(psp, home):
    """what a PC may write, under the present names and the ones that programs on the PC used before (LAYOUT.md)"""
    at = lambda name: os.path.join(home, *name.split("/"))
    read = lambda name: open(at(name), "rb").read() if os.path.exists(at(name)) else None
    source = os.path.join(tempfile.mkdtemp(), "source.bin")

    def put(data, name):
        open(source, "wb").write(data)
        psp.put(source, name)
    made = ["tools/test.bin", "tools/test.bin.old", "tools/x.pbp", "modules/x.prx", "data/x.bin", "config/x.bin", "x.bin", "logs/bench~test.log"]
    there = [n for n in made + ["config/put.tmp", "put.tmp"] if os.path.exists(at(n))]
    if there:
        sys.exit("already there: %s" % there)
    first, second = os.urandom(70000), b"2" * 100
    try:
        for name in made[2:7]:
            put(second, name)
            check(read(name) == second, "written: " + name)
        put(first, "TEST.BIN")
        put(second, "TEST.BIN")
        check(read("tools/test.bin") == second and read("tools/test.bin.old") == first, "an older name: the file is in tools/, the one before beside it")
        check(psp.raw("get test.bin").split(b"\n", 1)[1] == second and psp.raw("get tools/test.bin").split(b"\n", 1)[1] == second, "read by both names")
        check(not [a for a, _, f in os.walk(home) if "put.tmp" in f] and not os.path.exists(at("TEST.BIN")), "nothing left over")
        for name in ("saves/x", "Saves/x", "memorycards/Mcd001.ps2", "gamedata/x", "MOVIES/x", "logs/x", "../x", "modules/../saves/x", "modules/a/x", "ms0:/x", "/x", "data/"):
            fails(psp, "over " + name, "only files beside")
        for name in ("config/x.bin", "data/x.bin", "modules/x.prx", "saves/x", "../x"):
            fails(psp, "run " + name, "")
        fails(psp, "get ../OPENSPIRA/VERSION.TXT", "no such file")
        settings = read("config/settings.ini")
        check(psp.raw("get config/settings.ini").split(b"\n", 1)[1] == settings, "the settings")
        names = {l.split(" ", 1)[1].lower() for l in psp.ask("files")}  # a PSP lists short names in capitals
        check({"modules/crash.prx", "data/overlays.bin", "tools/x.pbp"} <= names, "the list of files has the folders")
        commands = read("config/debug.cfg")
        psp.ask("config " + b"trace -1\n".hex())
        check(read("config/debug.cfg") == b"trace -1\n", "the commands for the next start")
        psp.ask("config " + commands.hex())
        check(read("config/debug.cfg") == commands, "and back")
    finally:
        for name in made:
            if os.path.exists(at(name)):
                os.remove(at(name))
        shutil.rmtree(os.path.dirname(source))
    print("%d failed" % failed)
    sys.exit(failed != 0)


def raw(address):
    s = socket.create_connection((address, PORT), 10)
    s.settimeout(30)
    s.recv(100)
    return s


def closed(s):
    """everything until the program ends the connection"""
    d = b""
    try:
        while True:
            n = s.recv(65536)
            if not n:
                return d
            d += n
    except ConnectionError:
        return d


def main():
    address, code, image = sys.argv[1:4]
    if image == "files":
        files(Psp(address, code), sys.argv[4])
    f = open(image, "rb")
    f.seek(345 * 2048)
    head = struct.unpack("<8I", f.read(0x54)[0x34:0x54])  # the executable: type, offset, address ...
    f.seek(345 * 2048 + head[1] + 0x300500 - 0x100000)
    data = f.read(32)

    for first in (b"wrong\n", b"\n", b"mem\n", b"x" * 5000):
        s = raw(address)
        t = time.time()
        s.sendall(first)
        d = closed(s)
        check(b"ok" not in d and b"free" not in d, "code %s: no entry (%d s)" % (first[:8], time.time() - t))
    psp = Psp(address, code)
    check(True, "the right code")
    lines = psp.ask("mem")
    check(lines[0].startswith("free "), " / ".join(lines))
    check(psp.ask("read 300500 32")[0] == "00300500 " + data.hex(), "PS2 memory is the executable's data")
    check(len(psp.ask("read 08804001 5000")) == 157, "a read of many lines, odd address")
    was = psp.ask("read 70003F01 9")[0].split()[1]
    psp.ask("write 70003F01 00 11 2233 445566778f")
    check(psp.ask("read 70003f01 9")[0].split()[1] == "00112233445566778f", "write, and read again")
    psp.ask("write 70003f01 " + was)
    for command, text in (("read 0 4", "memory"), ("read 08804000 -1", "memory"), ("read 0bbffff0 32", "memory"), ("read ffffffff 4", "memory"),
                          ("write 300500", "hex"), ("write 300500 123", "hex"), ("write 300500 zz", "hex"), ("write 20 00", "memory"), ("jump", "jump"),
                          ("what", "commands"), ("readreadreadread 1 2", "commands")):
        fails(psp, command, text)
    check(psp.ask("read 300500 0") == [], "a read of nothing")
    psp.s.sendall(b"ro")
    time.sleep(0.3)
    psp.s.sendall(b"om\r\n")
    check(psp.line().startswith("room ") and psp.line() == "ok", "a line in two pieces, line end of Windows")
    psp.s.sendall(b"log\n")  # a program's text may end anywhere
    psp.s.recv(1)
    psp.s.sendall(b"\n")
    while psp.line() != "ok":
        pass
    check(psp.ask("room")[0].startswith("room "), "the log, stopped in the middle of a line, ends with a line ok")
    check(psp.disctest(image, 300) == 0, "the disc, read by the program, is the image")

    psp.s.sendall(b"shot\n")  # and away in the middle of the picture
    psp.s.recv(1000)
    psp.s.close()
    psp = Psp(address, code)
    a = psp.ask("stat")[0]
    time.sleep(1)
    check(psp.ask("stat")[0] != a, "the game goes on after a picture that broke off: " + a)
    try:
        other = socket.create_connection((address, PORT), 3)
        other.settimeout(2)
        d = other.recv(100)
        check(False, "a second client at the same time: %s" % d)
    except (socket.timeout, TimeoutError, OSError):
        check(True, "a second client at the same time waits")
    other.close()
    psp.s.sendall(b"y" * 6000)
    check(closed(psp.s) == b"", "a line that is too long ends the connection")
    psp = Psp(address, code)
    psp.s.sendall(b"quit\n")
    check(closed(psp.s) == b"", "quit")
    print("%d failed" % failed)
    sys.exit(failed != 0)


main()
