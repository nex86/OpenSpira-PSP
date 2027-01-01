#!/usr/bin/env python3
"""Test of ffxprep.exe with the tester's own disc image (nothing of it is in this repository).

usage: ffxprep_test.py <ffxprep.exe> <empty work folder with 25 GB free> <disc.iso> [another disc.iso] [--vbf FFX_Data.vbf] [--at3tool folder]
       ffxprep_test.py <ffxprep.exe> <empty work folder> none        only the copying of OpenSpira itself
Takes the game's files from the image, damages some, stops and goes on, adds a second disc; converts short movies of the remaster, damages one, stops,
moves those of older versions, leaves their originals out and takes them in again. Without --vbf the movies are files that are made up here. The bytes of the
game are compared by gamedata_check.py."""
import binascii, glob, hashlib, mmap, os, re, shutil, struct, subprocess, sys

args = sys.argv[1:]
vbf = at3tool = None
if "--vbf" in args:
    i = args.index("--vbf")
    vbf = args[i + 1]
    del args[i:i + 2]
if "--at3tool" in args: # with at3tool.exe: the movies as PMF, too
    i = args.index("--at3tool")
    at3tool = args[i + 1]
    del args[i:i + 2]
exe, work, iso = os.path.abspath(args[0]), os.path.abspath(args[1]), args[2]
other = args[3] if len(args) > 3 else None
bad = 0


def run(*options, code=0):
    p = subprocess.run([exe, *options], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    out = p.stdout.decode("utf-8", "replace")
    check("exit code %d" % code, p.returncode == code, out)
    return out


def check(what, ok, more=""):
    global bad
    print(("ok    " if ok else "WRONG ") + what)
    if not ok:
        bad += 1
        print(ascii(more))


def file_of(image):
    """SCES_504.90"""
    with open(image, "rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as b:
        return re.search(rb"BOOT2 *= *cdrom0:\\(\w{4}_\d{3}\.\d\d)", b)[1].decode()


def serial_of(image):
    return file_of(image).replace("_", "-").replace(".", "")


def sha(path, start=0, size=None):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        f.seek(start)
        left = size if size is not None else os.path.getsize(path) - start
        while left:
            b = f.read(min(left, 1 << 22))
            h.update(b)
            left -= len(b)
    return h.hexdigest()


def pictures(path):
    """PSP.BIN as src/psp_bin.c reads it: the keys of its pictures, or what is wrong"""
    b = open(path, "rb").read()
    count, size = struct.unpack_from("<2I", b, 8)
    if b[:8] != b"OPSBIN 1" or size != len(b):
        return "head"
    keys, end = [], 16 + 16 * count
    for i in range(count):
        kind, key, at, length = struct.unpack_from("<4I", b, 16 + 16 * i)
        colors = 1024 if kind == 0x54434950 or key == 0x121700 else 1040 if length == 1040 + 512 * 192 else 0 # title and logos, map; the keys; the help's grounds
        rows = 192 if colors == 1040 else 272
        if kind not in (0x54434950, 0x45474150) or at % 64 or at < end or at + length > size or length != colors + 512 * rows:
            return "entry %d" % i
        end = at + length
        lines = [b[at + colors + 512 * y:at + colors + 512 * (y + 1)] for y in range(rows)]
        if any(l[480:] != l[479:480] * 32 for l in lines) or len(set(b"".join(lines))) < 8:
            return "picture %d" % i
        keys.append(key)
    return keys if len(set(keys)) == count else "keys"


def damage(path, at):
    with open(path, "r+b") as f:
        f.seek(at, 0 if at >= 0 else 2)
        b = f.read(20)
        f.seek(at, 0 if at >= 0 else 2)
        f.write(bytes(x ^ 0x55 for x in b))


def same(iso, folder, *more):
    p = subprocess.run([sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), "gamedata_check.py"), iso, folder, *more], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    out = p.stdout.decode()
    check("each file of the game is the same and in one piece", p.returncode == 0, out)
    return out


to = os.path.join(work, "Stück ä 日本", "OPENSPIRA")
data = os.path.join(to, "gamedata", "SCES-50490")
name = lambda n: os.path.join(data, n)
listed = lambda: sorted(os.path.basename(f) for f in glob.glob(data + "/*"))
before = iso != "none" and os.stat(iso)


# the program that the tool brings along, with files made up here
def bundle(folder, build, **files):
    return release(folder, build, {n.replace("_", "."): data for n, data in files.items()}, 1)


def release(folder, build, files, kind=2, more=""):
    """kind 1: as the versions before December 2026, without folders"""
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    text = "OPENSPIRA-PSP %d\nversion 0.1.0\nbuild %d\ncommit 01234567\n" % (kind, build)
    for n, content in files.items():
        os.makedirs(os.path.dirname(os.path.join(folder, n)), exist_ok=True)
        with open(os.path.join(folder, n), "wb") as f:
            f.write(content)
        text += "file %s %d %s\n" % (n, len(content), hashlib.sha256(content).hexdigest())
    text += more
    text += "end %08x\n" % binascii.crc32(text.encode())
    with open(os.path.join(folder, "VERSION.TXT"), "w", newline="\n") as f:
        f.write(text)
    return folder


def content(n):
    return open(os.path.join(to, n), "rb").read() if os.path.exists(os.path.join(to, n)) else None


def layout():
    """the folders of the program (LAYOUT.md): from a version without them, again, broken off, and lists that no release has"""
    home = os.path.join(work, "Stick \u00fc", "PSP", "GAME", "Homebrew", "OPENSPIRA")
    path = lambda n: os.path.join(home, *n.split("/"))
    read = lambda n: open(path(n), "rb").read() if os.path.exists(path(n)) else None
    shutil.rmtree(os.path.join(work, "Stick \u00fc"), ignore_errors=True)
    first = {"EBOOT.PBP": b"boot1" * 99, "OpenSpira.prx": b"one" * 5000, "OVERLAYS.BIN": b"effects1" * 3000, "CRASH.PRX": b"crash1" * 50, "meboot.prx": b"boot" * 70}
    second = {"EBOOT.PBP": b"boot2" * 99, "OpenSpira.prx": b"two" * 6000, "data/overlays.bin": b"effects2" * 3000, "modules/crash.prx": b"crash2" * 50, "modules/meboot.prx": b"boot" * 70}
    third = {**second, "EBOOT.PBP": b"boot3" * 99, "OpenSpira.prx": b"three" * 5000, "data/overlays.bin": b"effects3" * 3000, "modules/crash.prx": b"crash3" * 50}
    one, two, three = (release(os.path.join(work, "layout%d" % i), 202612260000 + i, f, min(i, 2)) for i, f in enumerate((first, second, third), 1))
    own = {"Config/settings.txt": b"save_mode=card\r\nunknown=1\r\n", "Config/debug.txt": b"jump 69 0\r\n", "Config/crash.txt": b"a report", "Config/saving": b"", "me_test.tmp": b"",
           "Saves/SCES-50490/ffx_001": b"saved" * 999, "Memorycards/Mcd001.ps2": b"card" * 9999, "MOVIES/PS2/index.txt": b"movies", "Gamedata/SCES-50490/DATA_00.BIN": b"game" * 9999,
           "BENCH.PBP": b"mine", "OpenSpira.prx.old": b"from the debugging connection"}
    for n, b in own.items():  # first: the folders have the names that older versions gave them
        os.makedirs(os.path.dirname(path(n)), exist_ok=True)
        open(path(n), "wb").write(b)
    run("--to", home, "--program", one)
    untouched = lambda but=(): all(read(n) == b for n, b in own.items() if n not in but)
    names = lambda: sorted(os.path.relpath(os.path.join(a, f), home).replace(os.sep, "/") for a, _, x in os.walk(home) for f in x)
    # what is open cannot be renamed: the update fails in its middle, the version before is whole again
    before = {n: read(n) for n in names()}
    with open(path("OpenSpira.prx"), "rb"):
        out = run("--to", home, "--program", two, code=1)
    check("an update that fails: all is as before", {n: read(n) for n in names()} == before and "in its place again" in out, (out, names()))
    out = run("--to", home, "--program", two, "--free", "1000", code=1)
    check("no space: nothing is changed", "Not enough space" in out and {n: read(n) for n in names()} == before, out)
    out = run("--to", home, "--program", two)
    kept = [n for n in own if n != "OpenSpira.prx.old"]
    check("from a version without folders", "5 files copied, in the place of" in out and all(read(n) == b for n, b in second.items()), out)
    check("nothing old of the program is left, nothing of the player's is gone", names() == sorted([*second, *kept, "VERSION.TXT"]) and untouched(["OpenSpira.prx.old"]), names())
    check("the older folders are used, not doubled", sorted(f for f in os.listdir(home) if os.path.isdir(path(f))) == ["Config", "Gamedata", "MOVIES", "Memorycards", "Saves", "data", "logs", "modules"], os.listdir(home))
    state = {n: (read(n), os.stat(path(n)).st_mtime_ns) for n in names()}
    check("a second time: nothing is written", "is there already" in run("--to", home, "--program", two) and {n: (read(n), os.stat(path(n)).st_mtime_ns) for n in names()} == state)
    check("found in its category", run("--to", os.path.join(work, "Stick \u00fc"), "--program", two, "--plan").splitlines()[0] == home)
    # the power went off between the new names: some files are new, the ones before still lie beside them, one is half written
    for n in ("modules/crash.prx", "data/overlays.bin"):
        os.rename(path(n), path(n) + ".old")
        open(path(n), "wb").write(third[n])
    open(path("OpenSpira.prx.tmp"), "wb").write(third["OpenSpira.prx"][:777])
    out = run("--to", home, "--program", three)
    check("an update that was broken off is completed", "2 files copied" in out and all(read(n) == b for n, b in third.items()) and names() == sorted([*second, *kept, "VERSION.TXT"]) and untouched(["OpenSpira.prx.old"]), (out, names()))
    check("an older one does not take its place", "It stays" in run("--to", home, "--program", two) and read("OpenSpira.prx") == third["OpenSpira.prx"])
    damage(path("modules/crash.prx"), 7)
    check("a damaged module is made good", "1 files copied" in run("--to", home, "--program", three) and read("modules/crash.prx") == third["modules/crash.prx"])
    # a file that a release has no more, once as it was and once changed by somebody
    fourth = {n: b for n, b in third.items() if n not in ("modules/crash.prx", "modules/meboot.prx")}
    damage(path("modules/crash.prx"), 7)
    changed = read("modules/crash.prx")
    out = run("--to", home, "--program", release(os.path.join(work, "layout4"), 202612260009, fourth))
    check("only what is still the release's own goes away", read("modules/meboot.prx") is None and read("modules/crash.prx") == changed and "so they stay: modules/crash.prx" in out, out)
    # lists that lead somewhere else, with a checksum that is right
    good = {"EBOOT.PBP": b"x", "OpenSpira.prx": b"y"}
    line = "file %s 1 " + hashlib.sha256(b"x").hexdigest() + "\n"
    state = {n: read(n) for n in names()}
    for wrong in ("../evil.prx", "/evil.prx", "C:/evil.prx", "C:evil.prx", "modules/../evil.prx", "modules\\evil.prx", "modules/a/evil.prx", "saves/evil", "Saves/evil", "config/settings.ini", "gamedata/x",
                  "memorycards/Mcd001.ps2", "MOVIES/x", "Modules/x.prx", "modules/", "modules", "eboot.pbp", "VERSION.TXT", "nul", "modules/con.prx", "x.", "EBOOT.PBP.old", "logs", ".x"):
        bad_one = release(os.path.join(work, "wrong"), 202612270000, good, 2, line % wrong)
        out = run("--to", home, "--program", bad_one, code=1)
        if "OPENSPIRA is missing" not in out or {n: read(n) for n in names()} != state:
            check("a list with " + wrong, False, out)
    for more in (line % "a.prx" + line % "A.PRX", "file a.prx -1 " + "0" * 64 + "\n", "file a.prx 1 xyz\n", "file a.prx\n"):
        check("a list with " + ascii(more)[:30], "OPENSPIRA is missing" in run("--to", home, "--program", release(os.path.join(work, "wrong"), 202612270000, good, 2, more), code=1))
    check("folders need the new kind of list", "OPENSPIRA is missing" in run("--to", home, "--program", release(os.path.join(work, "wrong"), 202612270000, second, 1), code=1))
    # a file system on which capitals make a difference (Windows can do that for one folder)
    strict = os.path.join(work, "strict", "OPENSPIRA")
    shutil.rmtree(os.path.dirname(strict), ignore_errors=True)
    os.makedirs(strict)
    told = subprocess.run(["fsutil", "file", "setCaseSensitiveInfo", strict, "enable"], capture_output=True).returncode
    open(os.path.join(strict, "x"), "w").close()
    same_name = os.path.exists(os.path.join(strict, "X")) # fsutil may say yes and change nothing
    os.remove(os.path.join(strict, "x"))
    if told or same_name:
        print("not run: folders whose names differ in capitals only (fsutil does not allow it here)")
    else:
        for d in ("Config", "Gamedata", "Saves", "Memorycards", "saves"):
            os.makedirs(os.path.join(strict, d))
            open(os.path.join(strict, d, "x"), "w").close()
        out = run("--to", strict, "--program", two)
        check("both spellings: the older one is used, a conflict is told, both stay", sorted(f for f in os.listdir(strict) if os.path.isdir(os.path.join(strict, f))) ==
              ["Config", "Gamedata", "Memorycards", "Saves", "data", "logs", "modules", "saves"] and out.count("two folders with the name") == 1 and "Saves stays as it is" in out, (out, os.listdir(strict)))
    shutil.rmtree(os.path.dirname(strict))
    shutil.rmtree(os.path.join(work, "Stick \u00fc"))


old = bundle(os.path.join(work, "old"), 202612250900, EBOOT_PBP=b"boot" * 999, OpenSpira_prx=b"one" * 5000, OLD_PRX=b"old")
new = bundle(os.path.join(work, "new"), 202612251000, EBOOT_PBP=b"boot" * 999, OpenSpira_prx=b"two" * 6000, NEW_PRX=b"new")
shutil.rmtree(os.path.dirname(to), ignore_errors=True) # of a test that was broken off
out = run("--to", to, "--program", os.path.join(work, "nothing"), code=1)
check("without a program there is nothing to do", "OPENSPIRA is missing" in out and not os.path.exists(to), out)
for more in ((), ("--psp1000",), ("--game", "--hd", "x.vbf")):
    out = run("--iso", "x.iso", "--to", to, "--ps2", *more, "--program", old, code=1)
    check("--ps2 is an error that says why", "no longer converted" in out and not os.path.exists(to), out)
for more in (("--no-original-movies",), ("--optimize", "2000")):
    check("what does not go with --psp1000", "--psp1000 goes without" in run("--iso", "x.iso", "--to", to, "--psp1000", *more, code=1))
check("the program alone", "3 files copied" in run("--to", to, "--program", old) and content("OLD.PRX") == b"old" and os.path.isdir(os.path.join(to, "memorycards")))
for n in ("config/settings.ini", "saves/mine", "memorycards/Mcd001.ps2"):
    open(os.path.join(to, n), "wb").write(n.encode())
check("again: nothing to do", "is there already" in run("--to", to, "--program", old))
damage(os.path.join(to, "OpenSpira.prx"), 777)
check("a damaged file is made good", "1 files copied" in run("--to", to, "--program", old) and content("OpenSpira.prx") == b"one" * 5000)
out = run("--to", to, "--program", new)
check("a new version: only what is new, the old one's own file goes", "2 files copied, in the place of" in out and content("OpenSpira.prx") == b"two" * 6000 and content("NEW.PRX") == b"new" and content("OLD.PRX") is None, out)
check("a newer version stays", "It stays" in run("--to", to, "--program", old) and content("OpenSpira.prx") == b"two" * 6000)
check("settings and saves are untouched", all(content(n) == n.encode() for n in ("config/settings.ini", "saves/mine", "memorycards/Mcd001.ps2")))
damage(os.path.join(new, "NEW.PRX"), 1)
check("a damaged archive is refused", "damaged" in run("--to", to, "--program", new, code=1) and content("NEW.PRX") == b"new")
own = bundle(os.path.join(work, "own", "OPENSPIRA"), 202612251000, EBOOT_PBP=b"boot")
layout()
check("the program's own folder as the target", "in this folder already" in run("--to", own, "--program", own))

# a memory stick with categories (Game Categories Lite: PSP/GAME/category/program)
stick = os.path.join(work, "stick")
game = os.path.join(stick, "PSP", "GAME")
place = lambda *more: run("--to", stick, "--program", new2, "--plan", *more).splitlines()[0]
new2 = bundle(os.path.join(work, "new2"), 202612251100, EBOOT_PBP=b"boot2", OpenSpira_prx=b"four" * 700)
for f in ("CAT_RPG/Other/EBOOT.PBP", "Homebrew/Tool/EBOOT.PBP", "Player/EBOOT.PBP", "Player/data/x", ".hidden/a/b"):
    os.makedirs(os.path.dirname(os.path.join(game, f)), exist_ok=True)
    open(os.path.join(game, f), "wb").close()
check("a memory stick: right in PSP/GAME", place() == os.path.join(game, "OPENSPIRA"))
check("a category that is there", place("--category", "CAT_RPG") == os.path.join(game, "CAT_RPG", "OPENSPIRA"))
check("a program is no category", "holds a program" in run("--to", stick, "--program", new2, "--category", "Player", code=1))
for wrong in ("a/b", "..", "x" * 52, "no.", "J\u00f6rg"):
    check("a name that cannot be used", "Error" in run("--to", stick, "--program", new2, "--category", wrong, code=1))
run("--to", stick, "--program", new2, "--category", "Homebrew")
check("it is copied into the category", os.path.exists(os.path.join(game, "Homebrew", "OPENSPIRA", "EBOOT.PBP")) and not os.path.exists(os.path.join(game, "OPENSPIRA")))
check("and found there the next time", place() == os.path.join(game, "Homebrew", "OPENSPIRA"))
check("from PSP and PSP/GAME, too", all(run("--to", p, "--program", new2, "--plan").splitlines()[0] == place() for p in (game, os.path.dirname(game))))
check("the category's folder itself", run("--to", os.path.join(game, "CAT_RPG"), "--program", new2, "--plan").splitlines()[0] == os.path.join(game, "CAT_RPG", "OPENSPIRA"))
check("a second copy elsewhere is said", "already, in" in run("--to", stick, "--program", new2, "--category", "", "--plan"))
shutil.rmtree(stick)
if iso == "none":
    shutil.rmtree(os.path.dirname(to))
    print("all right" if not bad else "%d WRONG" % bad)
    sys.exit(bad > 0)

out = run("--iso", iso, "--to", to, "--game", "--free", "1000000", code=1)
check("too little space is said and nothing is written", "Not enough space" in out and not os.path.exists(data), out)
check("the sizes are told before", "Original PS2 movies" in out and "which is not enough" in out, out)
run("--iso", iso, "--to", to, "--game", "--stop-after", "3", code=3)
check("stopped: no index, no half file", not os.path.exists(name("INDEX.TXT")) and not glob.glob(data + "/*.tmp"))
run("--iso", iso, "--to", to, "--game")
check("no folder OPENSPIRA in OPENSPIRA", not os.path.exists(os.path.join(to, "OPENSPIRA")))
files = listed()
keys = pictures(name("PSP.BIN"))
check("PSP.BIN: 16 title, logo and end pictures, 8 pages of the menus, each one once", len(keys) == 24, keys)
out = run("--iso", iso, "--to", to, "--game", "--plan")
check("all is there: nothing to be written", all(l.split()[-2:] == ["0", "MB"] for l in out.splitlines() if l.startswith(("Game data", "Original PS2"))), out)
check("the files", files == sorted(["INDEX.TXT", "PSP.BIN", "CDROM.MDG", "CDROM.FID", "SIZETBL.BIN", "MODULESIZE.BIN"] + ["DATA_%02d.BIN" % i for i in range(2)] + ["MOVIE_%02d.BIN" % i for i in range(3)]), files)
same(iso, data)
disc = open(name("INDEX.TXT")).read()
check("a second run writes nothing", "0 files written, 9" in run("--iso", iso, "--to", to, "--game"))
damage(name("DATA_01.BIN"), -100)
check("a damaged end is found and made good", "1 files written" in run("--iso", iso, "--to", to, "--game"))
damage(name("MOVIE_01.BIN"), 123456789)
check("a damaged byte is found when each is compared", "1 files written" in run("--iso", iso, "--to", to, "--game", "--every-byte"))
os.remove(name("MOVIE_02.BIN"))
check("a missing file comes back", "1 files written" in run("--iso", iso, "--to", to, "--game"))
damage(name("PSP.BIN"), 99999)
check("a damaged PSP.BIN is made anew without the game's data", "PSP.BIN: written" in run("--iso", iso, "--to", to) and pictures(name("PSP.BIN")) == keys)
check("and stays when it is right", "PSP.BIN: there and right" in run("--iso", iso, "--to", to))
os.remove(name("PSP.BIN"))
check("it is not made when it is not wanted", "PSP.BIN" not in run("--iso", iso, "--to", to, "--game", "--no-psp-graphics") and not os.path.exists(name("PSP.BIN")))
run("--iso", iso, "--to", to)
was = {f: hashlib.sha256(open(name(f), "rb").read()).hexdigest() for f in files if not f.startswith("MOVIE_")}
small = lambda *o: run("--iso", iso, "--to", to, "--no-psp-graphics", *o)
check("PSP_OPTIMIZED.BIN is made without the game's data", "PSP_OPTIMIZED.BIN: written" in small("--optimize", "1000"))
b = open(name("PSP_OPTIMIZED.BIN"), "rb").read()
form, count, sectors, crc = struct.unpack_from("<4I", b, 24)
rows = [struct.unpack_from("<3I", b, 40 + 12 * i) for i in range(count)]
check("its head and list", b[:8] == b"OPSOPT 1" and b[8:24].rstrip(b"\0").decode() == serial_of(iso) and form == 1000 and sectors * 2048 == len(b) and binascii.crc32(b[40:40 + 12 * count]) == crc
      and count > 300 and all(a[0] + a[1] <= c[0] and a[2] + a[1] == c[2] for a, c in zip(rows, rows[1:])), (form, count, sectors))
check("and stays when it is right", "PSP_OPTIMIZED.BIN: there and right" in small("--optimize", "1000"))
check("the other form is another file", "PSP_OPTIMIZED.BIN: written" in small("--optimize", "2000") and len(open(name("PSP_OPTIMIZED.BIN"), "rb").read()) < len(b))
check("the game's data are as before", all(hashlib.sha256(open(name(f), "rb").read()).hexdigest() == h for f, h in was.items()))
os.remove(name("PSP_OPTIMIZED.BIN"))
damage(name("INDEX.TXT"), 40)
check("a damaged index is made anew, the files stay", "0 files written" in run("--iso", iso, "--to", to, "--game") and open(name("INDEX.TXT")).read() == disc)
if other:
    run("--iso", other, "--to", to, "--game")
    folders = sorted(os.listdir(os.path.dirname(data)))
    folders = [f for f in folders if f != "movies"]
    check("another disc has its own folder", len(folders) == 2 and open(name("INDEX.TXT")).read() == disc, folders)
    same(other, os.path.join(os.path.dirname(data), [f for f in folders if f != "SCES-50490"][0]))

movies = os.path.join(to, "gamedata", "movies")
HD = movies + "/HD/SHARED"
old = to + "/MOVIES"
only = ["--only", "2,44"]
all_discs = "SCES,SLUS,SLPS_250.88"
images = [iso] + [other] * bool(other)
names = lambda f: sorted(os.path.basename(n) for n in glob.glob(f))
tree = lambda *folders: {f: (sha(f), os.stat(f).st_mtime_ns) for d in folders for a, _, x in os.walk(d) for f in (os.path.join(a, n) for n in x)}
text_of = lambda folder: open(folder + "/index.txt").read()


def indexed(folder, text):
    with open(folder + "/index.txt", "w", newline="") as f:
        f.write(text + "end %08x\n" % binascii.crc32(text.encode()))


def make_up(folder, kind="HD", kbit=900):
    """files that are called as the movies 2 and 44, with their index"""
    os.makedirs(folder, exist_ok=True)
    text = "OPENSPIRA-MOVIES 1\nset %s\nencoder ffmpeg-9.1 libx264 slow main 2.1 %dk/%dk refs 2 aac 96k format 2\n" % (kind, kbit, kbit * 2)
    for n in (2, 44):
        b = b"%s movie %d" % (kind.encode(), n) * 99999
        name = "%03d-%s.mp4" % (n, hashlib.sha256(b).hexdigest()[:8])
        open(folder + "/" + name, "wb").write(b)
        text += "movie %d %s %s %d %08x 336 30 1 44100 1024 0 %s\n" % (n, all_discs, name, len(b), binascii.crc32(b), hashlib.sha256(b).hexdigest()[:16])
    indexed(folder, text)


def remake(old, folder, discs):
    """copies the movies of a folder to where an older version had them"""
    os.makedirs(old, exist_ok=True)
    for f in glob.glob(folder + "/*.mp4"):
        shutil.copy(f, old)
    indexed(old, text_of(folder).split("end ")[0].replace(all_discs, discs))


# the disc's movies as MP4 of earlier versions: not used any more, not touched
unused = [os.path.join(to, "gamedata", "movies", "PS2"), os.path.join(to, "MOVIES", "PS2")]
told = lambda out, folders: out.count("not used by OpenSpira any more and can be deleted by hand.") == 1 and all(f in out for f in folders)
check("without such a folder nothing is said", "not used by OpenSpira" not in run("--iso", iso, "--to", to))
make_up(HD)
check("the originals of two HD movies stay out", "2 left out" in run("--iso", iso, "--to", to, "--game", "--no-original-movies") and listed() == files and open(name("INDEX.TXT")).read() != disc)
shutil.rmtree(movies + "/HD")
make_up(unused[0] + "/SHARED", "PS2")
make_up(unused[1] + "/SCES-50490", "PS2")
kept = tree(*unused)
out = run("--iso", iso, "--to", to, "--game", "--no-original-movies")
check("an original whose movie is there as a PS2 MP4 only comes back", "0 left out" in out and open(name("INDEX.TXT")).read() == disc and ", 9 left out" in same(iso, data), out)
size = sum(os.path.getsize(f) for f in kept)
check("one sentence says where the PS2 MP4s are, and their size", told(out, unused) and "(%d MB)" % -(-size >> 20) in out, out)
check("also when only OpenSpira itself is copied", told(run("--to", to, "--program", new2), unused))
if other:
    check("and once for two discs", told(run("--iso", iso, "--iso", other, "--to", to), unused))
check("they are as before", len(kept) == 6 and tree(*unused) == kept)
shutil.rmtree(unused[0] + "/SHARED")
os.remove(glob.glob(unused[1] + "/SCES-50490/044-*")[0])
kept = tree(*unused)
check("a folder without movies is not named", told(out := run("--iso", iso, "--to", to), unused[1:]) and unused[0] not in out, out)

if vbf:
    hd = lambda *more, image=iso, code=0: run("--iso", image, "--to", to, "--hd", vbf, *only, *more, code=code)
    encoder = lambda: text_of(HD).split("encoder ")[1].splitlines()[0]
    hd("--stop-after", "6", code=3)
    check("stopped: no half movie", not glob.glob(HD + "/*.tmp"))
    out = hd()
    check("both movies are there", "0 failed" in out and len(names(HD + "/*.mp4")) == 2, out)
    check("a second run keeps them", "0 converted, 2 were there" in hd())
    damage(HD + "/" + names(HD + "/*.mp4")[0], 50000)
    check("a damaged movie is made anew", "1 converted, 1 were there" in hd())
    check("the usual rates, not those of the PS2 MP4s", " 1500k/3000k " in encoder() and " aac 192k " in encoder(), encoder())
    os.remove(HD + "/index.txt")
    check("without their index the files are found again", "HD movie 2:" not in (out := hd()) and len(names(HD + "/*.mp4")) == 2 and "0 failed" in out and "0 converted, 2 were there" in hd(), out)
    usual = {f: os.path.getsize(f) for f in glob.glob(HD + "/*.mp4")}
    out = hd("--kbit", "700", "--audio-kbit", "96", "--plan")
    check("other rates: told before that both are written", not out.split("HD Remaster movies")[1].splitlines()[0].endswith(" 0 MB"), out)
    out = hd("--kbit", "700", "--audio-kbit", "96")
    small_ones = {f: os.path.getsize(f) for f in glob.glob(HD + "/*.mp4")}
    check("other rates: both are made again, smaller", "2 converted, 0 were there" in out and " 700k/1400k " in encoder() and " aac 96k " in encoder()
          and len(small_ones) == 2 and not set(small_ones) & set(usual) and sum(small_ones.values()) < 0.6 * sum(usual.values()), out)
    check("without rates those of the movies stay", "0 converted, 2 were there" in hd())
    check("PMF without at3tool.exe is refused", "at3tool.exe" in hd("--movie-format", "pmf", "--at3tool", work, code=1) and len(names(HD + "/*.mp4")) == 2)
    if at3tool:
        as_pmf = ("--at3tool", at3tool)
        out = hd("--movie-format", "pmf", "--audio-kbit", "100", "--kbit", "700", *as_pmf)
        check("PMF: both are made, the MP4 files are gone", "2 converted" in out and len(names(HD + "/*.pmf")) == 2 and not names(HD + "/*.mp4") and " at3+ 96k pmf " in encoder(), out)
        check("without a format that of the movies stays", "0 converted, 2 were there" in hd(*as_pmf))
        damage(HD + "/" + names(HD + "/*.pmf")[0], 50000)
        check("a damaged PMF is made anew", "1 converted, 1 were there" in hd(*as_pmf))
        os.remove(HD + "/index.txt")
        check("without their index the PMF files are found again", "0 converted" not in (out := hd("--movie-format", "pmf", "--audio-kbit", "96", "--kbit", "700", *as_pmf)) and "HD movie 2:" not in out and len(names(HD + "/*.pmf")) == 2, out)
        out = hd("--movie-format", "mp4", "--audio-kbit", "96", "--kbit", "700")
        check("back to MP4", "2 converted" in out and len(names(HD + "/*.mp4")) == 2 and not names(HD + "/*.pmf") and " aac 96k " in encoder(), out)
    for wrong in (("--movie-format", "avi"), ("--kbit", "20"), ("--kbit", "9000"), ("--audio-kbit", "500"), ("--kbit", "x")):
        check("rates that cannot be used", "Error" in hd(*wrong, code=1))
    check("a wrong archive is refused", "Error" in run("--to", to, "--hd", iso, code=1))
    out = run("--iso", iso, "--to", to, "--psp1000", "--hd", vbf, *only, "--plan")
    check("--psp1000 goes with the HD movies", all(p in out for p in ("HD Remaster movies", "Optimized assets", "Original PS2 movies")), out)
else:
    make_up(HD)
index = text_of(HD)
check("a movie is for all discs", all(l.split()[2] == all_discs for l in index.splitlines() if l.startswith("movie ")), index)
if vbf and other:
    out = hd(image=other)
    check("another disc uses the same movies", "0 converted, 2 were there" in out and text_of(HD) == index and os.listdir(movies + "/HD") == ["SHARED"], out)
before_move = names(HD + "/*.mp4")
for case in ("0.1.8", "0.1.5"): # a folder for each disc; all in one
    if case == "0.1.8":
        for image in images:
            remake("%s/HD/%s" % (old, serial_of(image)), HD, file_of(image))
    else:
        shutil.rmtree(old) # now without PS2 MP4s in it
        os.makedirs(old)
        remake(old + "/HD", HD, "SCES,SLUS")
    os.replace("%s/%s.CAM" % (movies, file_of(iso)), "%s/%s.CAM" % (old, file_of(iso)))
    shutil.rmtree(movies)
    out = run("--iso", iso, "--to", to)
    check(case + ": the older movies are in the new folder once, the old ones are gone", not os.path.exists(old + "/HD") and os.path.exists("%s/%s.CAM" % (movies, file_of(iso)))
          and names(HD + "/*.mp4") == before_move and [l for l in text_of(HD).splitlines() if l.startswith("movie ")] == [l for l in index.splitlines() if l.startswith("movie ")], out)
    if case == "0.1.8":
        check("but not the PS2 MP4s", os.listdir(old) == ["PS2"] and tree(*unused) == kept, out)
        check("told how much is saved", (" less, because" in out) == bool(other), out)
    else:
        check("nothing is left of the older folder", not os.path.exists(old))
    if vbf:
        check("and stay as they are", all("0 converted, 2 were there" in hd(image=d) for d in images))
out = run("--iso", iso, "--to", to, "--game", "--no-original-movies")
check("the originals of the two HD movies stay out", "2 left out" in out, out)
check("only those: 9 files of the PS2's modules and these two", "11 left out" in same(iso, data))
originals = lambda *more: [l for l in run("--iso", iso, "--to", to, "--game", "--no-original-movies", *more, "--plan").splitlines() if l.startswith("Original PS2")][0].split()[3:5]
check("for a PSP-1000 they are always there", float(originals("--optimize", "1000")[0]) > float(originals()[0]))
os.remove(glob.glob(HD + "/044-*.mp4")[0])
check("without its HD file an original comes back", "1 left out" in run("--iso", iso, "--to", to, "--game", "--no-original-movies") and "10 left out" in same(iso, data))
run("--iso", iso, "--to", to, "--game")
check("all originals again", listed() == files and open(name("INDEX.TXT")).read() == disc, (listed(), files, open(name("INDEX.TXT")).read(), disc))
after = os.stat(iso)
if other:
    both = ["--iso", iso, "--iso", other, "--to", to, "--game"] + ["--hd", vbf, *only] * bool(vbf)
    shutil.rmtree(to)
    out = run(*both, "--plan")
    check("two images: a plan for both, shared movies once", all("Game data " + serial_of(i) in out for i in (iso, other)) and out.count("HD Remaster movies") == bool(vbf) and "Together" in out, out)
    out = run(*both)
    check("one after the other", "Disc 1 of 2" in out and "Disc 2 of 2" in out and "Done, all 2 discs." in out and (not vbf or "2 converted, 0 were there" in out and "0 converted, 2 were there" in out), out)
    for i in (iso, other):
        same(i, os.path.join(os.path.dirname(data), serial_of(i)))
        check("PSP.BIN of each", len(pictures(os.path.join(os.path.dirname(data), serial_of(i), "PSP.BIN"))) == {"SCES": 24, "SLPS": 22, "SLUS": 15}[serial_of(i)[:4]])
    check("a second run keeps all", run(*both).count(": 0 files written") == 2)
    copy = os.path.join(work, "copy.iso")
    os.link(iso, copy) if os.path.splitdrive(iso)[0] == os.path.splitdrive(copy)[0] else open(copy, "wb").write(b"no disc" * 999)
    check("a wrong or doubled image is named before anything is written", "copy.iso" in run(*both, "--iso", copy, code=1))
    os.remove(copy)
check("the image is untouched", (before.st_size, before.st_mtime_ns) == (after.st_size, after.st_mtime_ns))
shutil.rmtree(os.path.dirname(to))
print("all right" if not bad else "%d WRONG" % bad)
sys.exit(bad > 0)
