#!/usr/bin/env python3
"""Builds everything anew from the commit that is checked out and puts a release together: a folder with all that is needed, and its ZIP file.

usage (on Windows, with PSPDEV in WSL and the .NET SDK): package.py <folder for releases> [--ffmpeg <ffmpeg-9.1-essentials_build.zip>] [--distro <WSL>]
  OpenSpira-PSP-<version>-<build>/ffxprep.exe    "OpenSpira PSP Gamedata Prepare Tool", brings all of it to the memory stick
                                  OPENSPIRA/     the program with VERSION.TXT; also right to be copied by hand as PSP/GAME/OPENSPIRA/
                                  README.txt, licenses/, debug/symbols*.txt
With --ffmpeg the movies can be converted without the internet. Only the files named here go in: no disc's data, settings or saves."""
import binascii, hashlib, os, re, shutil, subprocess, sys, tempfile, time, zipfile

PROGRAM = ["EBOOT.PBP", "OpenSpira.prx", "data/overlays.bin", "data/usa.prx", "data/usa.bin", "data/international.prx", "data/international.bin", *("modules/%s.prx" % m for m in "crash freecam iopsound meboot mefirm memory profiler usblink".split())]  # src/paths.h, LAYOUT.md
FFMPEG = "ffmpeg-9.1-essentials_build.zip", "b9bbbb3acece000cbeec994f856649354e52c773807841e78908374b24d658fd" # as in ffxprep/Tools.cs
here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def sha(path):
    with open(path, "rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def run(*a, **k):
    r = subprocess.run(a, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, **k)
    out = r.stdout.decode("utf-8", "replace").replace("\0", "")
    if r.returncode:
        sys.exit("\n".join(out.splitlines()[-30:]) + "\nfailed: " + " ".join(a)[:300])
    return out.strip()


def option(name):
    if name not in args:
        return None
    i = args.index(name)
    args.pop(i)
    return args.pop(i)


args = sys.argv[1:]
ffmpeg, distro = option("--ffmpeg"), option("--distro") or "Ubuntu-24.04"
if len(args) != 1 or args[0].startswith("-"):
    sys.exit(__doc__)
if run("git", "-C", here, "status", "--porcelain", "--", here):
    sys.exit("There are changes that are not committed: a release belongs to one commit.")
if ffmpeg and sha(ffmpeg) != FFMPEG[1]:
    sys.exit("not the FFmpeg that ffxprep.exe knows: " + ffmpeg)
version = re.search(r"^VERSION := (\S+)", open(os.path.join(here, "Makefile"), encoding="utf-8").read(), re.M).group(1)
commit, build = run("git", "-C", here, "rev-parse", "--short=8", "HEAD"), time.strftime("%Y%m%d%H%M", time.gmtime())
name = "OpenSpira-PSP-%s-%s" % (version, build)

with tempfile.TemporaryDirectory() as temp:
    to, licenses, debug = (os.path.join(temp, name, *x) for x in ([], ["licenses"], ["debug"]))
    program = os.path.join(to, "OPENSPIRA")
    for d in (program, licenses, debug):
        os.makedirs(d)
    print("building the program for the PSP ...", flush=True)
    # a folder of its own, where nobody builds with TRACE or other switches
    run("wsl.exe", "-d", distro, "--cd", here, "--exec", "bash", "-lc",
        'B=$HOME/osp/release; make -j12 BUILD=$B COMMIT=$2 all check >$B.log 2>&1 || { tail -30 $B.log; exit 1; }; T=$(wslpath "$1"); cd $B/OPENSPIRA; '
        'cp --parents %s "$T/OPENSPIRA/" && cp symbols*.txt "$T/debug/" && mkdir "$T/MEMORYCHECK" && cp ../MEMORYCHECK/EBOOT.PBP ../MEMORYCHECK/MEMORY.PRX "$T/MEMORYCHECK/" && cd ${PSPDEV:-$HOME/pspdev-v20261203/pspdev}/psp/share/licenses && cp pspsdk/LICENSE "$T/licenses/pspsdk.txt" && '
        'cp newlib/COPYING.NEWLIB "$T/licenses/newlib.txt" && cp psp-cfw-sdk/gpl-3.0.txt "$T/licenses/psp-cfw-sdk.txt" && cp ${DECOMP:-$HOME/osp/decomp}/LICENSE "$T/licenses/decomp.txt"'
        % " ".join(PROGRAM), "package", to.replace("\\", "/"), commit)
    print("building ffxprep.exe ...", flush=True)
    published = os.path.join(temp, "ffxprep")
    run("dotnet", "publish", os.path.join(here, "ffxprep"), "-c", "Release", "-nologo", "-o", published)
    shutil.copyfile(os.path.join(published, "ffxprep.exe"), os.path.join(to, "ffxprep.exe"))
    text = "OPENSPIRA-PSP 2\nversion %s\nbuild %s\ncommit %s\n" % (version, build, commit)
    for n in PROGRAM:
        p = os.path.join(program, *n.split("/"))
        text += "file %s %d %s\n" % (n, os.path.getsize(p), sha(p))
    there = sorted(os.path.relpath(os.path.join(a, f), program).replace(os.sep, "/") for a, _, files in os.walk(program) for f in files)
    if there != sorted(PROGRAM):
        sys.exit("the program's folder has other files than it should: " + " ".join(there))
    text += "end %08x\n" % binascii.crc32(text.encode())
    with open(os.path.join(program, "VERSION.TXT"), "w", newline="\n") as f:
        f.write(text)
    guide = open(os.path.join(here, "release", "README.txt"), encoding="utf-8").read()
    with open(os.path.join(to, "README.txt"), "w", encoding="utf-8", newline="\r\n") as f:
        f.write(guide.replace("@VERSION@", "%s, build %s, commit %s" % (version, build, commit)))
    for source, target in (("release/THIRD_PARTY.md", "README.md"), ("ffxprep/THIRD_PARTY.md", "ffxprep.md"), ("assets/FONT_LICENSE.txt", "font.txt"), ("../LICENSE", "OpenSpira.txt")):
        shutil.copyfile(os.path.join(here, source), os.path.join(licenses, target))
    shutil.copytree(os.path.join(here, "release", "licenses"), licenses, dirs_exist_ok=True)
    for source in ("HARDWARE_TEST.md", "tools/psp_debug.py"):  # what to try on a real PSP, and what reads its reports
        shutil.copyfile(os.path.join(here, source), os.path.join(debug, os.path.basename(source)))
    if ffmpeg:
        shutil.copyfile(ffmpeg, os.path.join(to, FFMPEG[0]))
        with zipfile.ZipFile(ffmpeg) as z:
            for e in z.namelist():
                if e.count("/") == 1 and os.path.basename(e) in ("LICENSE", "README.txt"):
                    with open(os.path.join(licenses, "ffmpeg-" + os.path.basename(e)), "wb") as f:
                        f.write(z.read(e))
    os.makedirs(args[0], exist_ok=True)
    archive = os.path.join(args[0], name + ".zip")
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as z:
        for folder, _, files in sorted(os.walk(to)):
            for f in sorted(files):
                p = os.path.join(folder, f)
                z.write(p, os.path.relpath(p, temp), zipfile.ZIP_STORED if f.endswith(".zip") else None)
    with open(archive + ".sha256", "w", newline="\n") as f:
        f.write("%s  %s\n" % (sha(archive), os.path.basename(archive)))
    with zipfile.ZipFile(archive) as z:  # what the list names is in the archive, with the same bytes, and nothing else
        inside = {n[len(name) + 11:]: hashlib.sha256(z.read(n)).hexdigest() for n in z.namelist() if n.startswith(name + "/OPENSPIRA/")}
    listed = {l.split()[1]: l.split()[3] for l in text.splitlines() if l.startswith("file ")}
    if {**listed, "VERSION.TXT": inside.get("VERSION.TXT")} != inside:
        sys.exit("the archive and VERSION.TXT differ")
    shutil.move(to, args[0])
print("%s\n%.1f MB, commit %s" % (archive, os.path.getsize(archive) / 1048576, commit))
