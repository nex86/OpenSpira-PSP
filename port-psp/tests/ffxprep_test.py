#!/usr/bin/env python3
"""Test of ffxprep.exe with the tester's own disc image (nothing of it is in this repository).

usage: ffxprep_test.py <ffxprep.exe> <empty work folder with 25 GB free> <disc.iso> [another disc.iso] [--vbf FFX_Data.vbf]
       ffxprep_test.py <ffxprep.exe> <empty work folder> none        only the copying of OpenSpira itself
Takes the game's files from the image, damages some, stops and goes on, adds a second disc; converts short movies, damages one, stops, adds the
remaster's, leaves the converted movies' originals out and takes them in again. The bytes are compared by gamedata_check.py."""
import binascii, glob, hashlib, os, shutil, struct, subprocess, sys

args = sys.argv[1:]
vbf = None
if "--vbf" in args:
    i = args.index("--vbf")
    vbf = args[i + 1]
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
damage(name("INDEX.TXT"), 40)
check("a damaged index is made anew, the files stay", "0 files written" in run("--iso", iso, "--to", to, "--game") and open(name("INDEX.TXT")).read() == disc)
if other:
    run("--iso", other, "--to", to, "--game")
    folders = sorted(os.listdir(os.path.dirname(data)))
    check("another disc has its own folder", len(folders) == 2 and open(name("INDEX.TXT")).read() == disc, folders)
    same(other, os.path.join(os.path.dirname(data), [f for f in folders if f != "SCES-50490"][0]))

movies = os.path.join(to, "MOVIES")
only = ["--only", "2,44"]
out = run("--iso", iso, "--to", to, "--ps2", *only, "--stop-after", "4", code=3)
check("stopped: no half movie", not glob.glob(movies + "/PS2/*.tmp"))
out = run("--iso", iso, "--to", to, "--ps2", *only)
check("both movies are there", "0 failed" in out and len(glob.glob(movies + "/PS2/*.mp4")) == 2, out)
check("a second run keeps them", "0 converted, 2 were there" in run("--iso", iso, "--to", to, "--ps2", *only))
damage(sorted(glob.glob(movies + "/PS2/*.mp4"))[0], 50000)
check("a damaged movie is made anew", "1 converted, 1 were there" in run("--iso", iso, "--to", to, "--ps2", *only))
encoder = lambda: open(movies + "/PS2/index.txt").read().split("encoder ")[1].splitlines()[0]
check("the usual rates", " 1500k/3000k " in encoder() and " aac 192k " in encoder(), encoder())
usual = {f: os.path.getsize(f) for f in glob.glob(movies + "/PS2/*.mp4")}
out = run("--iso", iso, "--to", to, "--ps2", *only, "--kbit", "700", "--audio-kbit", "96", "--plan")
check("other rates: told before that both are written", not out.split("PS2 movies")[1].splitlines()[0].endswith(" 0 MB"), out)
out = run("--iso", iso, "--to", to, "--ps2", *only, "--kbit", "700", "--audio-kbit", "96")
small_ones = {f: os.path.getsize(f) for f in glob.glob(movies + "/PS2/*.mp4")}
check("other rates: both are made again, smaller", "2 converted, 0 were there" in out and " 700k/1400k " in encoder() and " aac 96k " in encoder()
      and len(small_ones) == 2 and not set(small_ones) & set(usual) and sum(small_ones.values()) < 0.6 * sum(usual.values()), out)
check("without rates those of the movies stay", "0 converted, 2 were there" in run("--iso", iso, "--to", to, "--ps2", *only))
for wrong in (("--kbit", "20"), ("--kbit", "9000"), ("--audio-kbit", "500"), ("--kbit", "x")):
    check("rates that cannot be used", "Error" in run("--iso", iso, "--to", to, "--ps2", *only, *wrong, code=1))
index = open(movies + "/PS2/index.txt").read()
if other:
    run("--iso", other, "--to", to, "--ps2", *only)
    check("the other disc's movies are added", all(l in open(movies + "/PS2/index.txt").read() for l in ("SCES_504.90", "SCES_504.92")))
if vbf:
    index = open(movies + "/PS2/index.txt").read()
    out = run("--to", to, "--hd", vbf, *only)
    check("the remaster's movies without the image", "0 failed" in out and "2 converted" in out and open(movies + "/PS2/index.txt").read() == index, out)
    check("a wrong archive is refused", "Error" in run("--to", to, "--hd", iso, code=1))
out = run("--iso", iso, "--to", to, "--game", "--no-original-movies")
check("the originals of the two converted movies stay out", "2 left out" in out, out)
check("only those: 9 files of the PS2's modules and these two", "11 left out" in same(iso, data))
os.remove(sorted(glob.glob(movies + "/PS2/044-*.mp4"))[0])
if vbf:
    os.remove(sorted(glob.glob(movies + "/HD/044-*.mp4"))[0])
check("without its converted file an original comes back", "1 left out" in run("--iso", iso, "--to", to, "--game", "--no-original-movies") and "10 left out" in same(iso, data))
run("--iso", iso, "--to", to, "--game")
check("all originals again", listed() == files and open(name("INDEX.TXT")).read() == disc, listed())
after = os.stat(iso)
check("the image is untouched", (before.st_size, before.st_mtime_ns) == (after.st_size, after.st_mtime_ns))
shutil.rmtree(os.path.dirname(to))
print("all right" if not bad else "%d WRONG" % bad)
sys.exit(bad > 0)
