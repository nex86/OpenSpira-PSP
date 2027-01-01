#!/usr/bin/env python3
"""Puts the whole source code of the PSP port into one ZIP file, with all that a build needs besides the compilers and the decomp. No game data.

usage: source_zip.py <folder for the ZIP file> [--decomp <git checkout of the decomp>]
Takes what is committed: port-psp/, the C# readers that ffxprep uses, and the licences. Not the decomp, whose sources have tables of the disc in
them, such as two fonts: DECOMP.txt says where it is and which revision. With --decomp it is in the ZIP file, too, ready to
build: not for publishing without a thought about those tables. STAND.txt in it names the commit and the SHA-256 of every file."""
import hashlib, io, os, re, subprocess, sys, tarfile, time, zipfile

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def git(folder, *a, text=True):
    r = subprocess.run(["git", "-C", folder, *a], capture_output=True, text=text)
    if r.returncode:
        sys.exit("git %s: %s" % (a[0], r.stderr))
    return r.stdout.strip() if text else r.stdout


def committed(folder, prefix, *paths, revision="HEAD"):
    """name in the ZIP -> contents"""
    with tarfile.open(fileobj=io.BytesIO(git(folder, "-c", "core.autocrlf=false", "archive", "--format=tar", revision, *paths, text=False))) as t:
        return {prefix + m.name: (t.extractfile(m).read(), m.mode) for m in t.getmembers() if m.isfile()}


decomp = sys.argv.pop() if len(sys.argv) == 4 and sys.argv[2] == "--decomp" and sys.argv.remove("--decomp") is None else None
if len(sys.argv) != 2:
    sys.exit(__doc__)
to = sys.argv[1]
root = git(HERE, "rev-parse", "--show-toplevel")
if git(root, "status", "--porcelain", "--", HERE):
    sys.exit("There are changes that are not committed: the source code belongs to one commit.")
want = [l.strip() for l in open(os.path.join(HERE, "decomp.rev")) if l.strip() and not l.startswith("#")][0]
project = open(os.path.join(HERE, "ffxprep", "ffxprep.csproj"), encoding="utf-8").read()
shared = [p.replace("\\", "/") for p in re.findall(r"\.\.\\\.\.\\(src\\[^;\"]+)", project)]

files = committed(root, "OpenSpira/", "port-psp", "LICENSE", *shared)
files["OpenSpira/THIRD_PARTY_NOTICES.md"] = files["OpenSpira/port-psp/release/SOURCES.md"]  # this port's own, not the list of the version for the PC
files["DECOMP.txt"] = ("The game's code is not in this file. It is the Final Fantasy X decompilation (MIT licence), and this port is built from exactly this revision:\n\n"
                       "  git clone https://github.com/khasinski/final-fantasy-x-decomp\n  git -C final-fantasy-x-decomp checkout %s\n\n"
                       "Then build port-psp with DECOMP=<that folder>, see DOKUMENTATION.md.\n" % want).encode(), 0o644
if decomp:
    files.update(committed(decomp, "final-fantasy-x-decomp/", revision=want))
    files["final-fantasy-x-decomp/REVISION"] = (want + "\n").encode(), 0o644  # tools/prepare_decomp.py asks for it where no .git is
    files["DECOMP.txt"] = ("final-fantasy-x-decomp is the Final Fantasy X decompilation (MIT licence), unchanged, at the revision this port is built from:\n\n"
                           "  https://github.com/khasinski/final-fantasy-x-decomp\n  %s\n\nHow to build: DOKUMENTATION.md, section 5.\n" % want).encode(), 0o644
    n = "OpenSpira/THIRD_PARTY_NOTICES.md"
    files[n] = files[n][0].replace(b"its own sources are not\nin here, `DECOMP.txt` names the revision.", b"its own sources are\nin `final-fantasy-x-decomp`."), 0o644
files["DOKUMENTATION.md"] = files["OpenSpira/port-psp/DOKUMENTATION.md"]
commit = git(root, "rev-parse", "HEAD")
text = "OpenSpira PSP, Quellcode\nCommit %s\n%s\nDecomp %s\nZIP vom %s UTC\n\nSHA-256 der Dateien:\n" % (
    commit, git(root, "log", "-1", "--format=%ci %s"), want, time.strftime("%Y-%m-%d %H:%M", time.gmtime()))
text += "".join("%s  %s\n" % (hashlib.sha256(files[n][0]).hexdigest(), n) for n in sorted(files))
files["STAND.txt"] = text.encode(), 0o644

name = "OpenSpira-PSP-Quellcode-%s-%s" % (time.strftime("%Y%m%d%H%M", time.gmtime()), commit[:8])
path = os.path.join(to, name + ".zip")
with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for n in sorted(files):
        i = zipfile.ZipInfo(name + "/" + n, time.gmtime()[:6])
        i.compress_type, i.external_attr = zipfile.ZIP_DEFLATED, (0o100000 | files[n][1] & 0o777) << 16
        z.writestr(i, files[n][0])
with open(path + ".sha256", "w", newline="\n") as f:
    f.write("%s *%s\n" % (hashlib.sha256(open(path, "rb").read()).hexdigest(), os.path.basename(path)))
print("%s: %d files, %.1f MB" % (path, len(files), os.path.getsize(path) / 1e6))
