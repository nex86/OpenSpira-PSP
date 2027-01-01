"""usage: pmf_test.py <pmf_test program> <file.pmf ...>: is what src/movie_pmf.c reads the same as an own reading of the file here?"""
import subprocess, sys, tempfile, os

def read(b):
    sound, packs = bytearray(), []
    for at in range(int.from_bytes(b[8:12], "big"), len(b), 2048):
        p = b[at:at + 2048]
        assert p[:4] == b"\0\0\1\xba" and p[14:17] == b"\0\0\1"
        end = 20 + int.from_bytes(p[18:20], "big")
        if p[17] == 0xE0:
            packs.append(p)
        elif p[17] == 0xBD:
            sound += p[23 + p[22] + 4:end]
        assert end == 2048 or p[end:end + 4] == b"\0\0\1\xbe" and end + 6 + int.from_bytes(p[end + 4:end + 6], "big") == 2048
    return bytes(sound) + b"".join(packs)

bad = 0
for f in sys.argv[2:]:
    out = tempfile.mktemp()
    r = subprocess.run([sys.argv[1], f, out], capture_output=True, text=True)
    same = r.returncode == 0 and open(out, "rb").read() == read(open(f, "rb").read())
    print(os.path.basename(f), r.stdout.strip(), "ok" if same else "WRONG")
    os.path.exists(out) and os.remove(out)
    bad += not same
sys.exit(bad)
