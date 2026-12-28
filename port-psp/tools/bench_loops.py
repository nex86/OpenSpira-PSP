#!/usr/bin/env python3
"""Loops for OpenSpira Bench that need no new program: "bench_loops.py <loops.txt> <loops.bin> [runs]" (in WSL or wherever psp-as is).
Put the result beside the benchmark as config/loops.bin: it then measures only these and deletes the file.

A line of loops.txt: "name | before | body"; ";" separates instructions, "#" starts a comment. The body stands 32 times in the loop (fewer if it is long), the result is the cycles for one.
Free are $2 $3 $8..$15 $24 $25, $f0..$f19 and the VFPU. $5 and $6: 4 KB each that lie in the cache; $7: 2 MB of RAM. $4 counts, $31 may be changed."""
import os, struct, subprocess, sys, tempfile


def repeats(body):
    """so many of them that the loop stays below 8 KB: half of the instruction cache"""
    n, times = 0, 1
    for w in body.split(";"):
        w = w.strip()
        if w.startswith(".rept"):
            times = int(w.split()[1])
        elif w == ".endr":
            times = 1
        elif w and not w.endswith(":"):
            n += times
    return max(4, min(32, 1900 // max(n, 1)))


def main(source, out, runs="5"):
    items = []
    for n, line in enumerate(open(source, encoding="utf-8"), 1):
        line = line.split("#")[0].strip()
        if line:
            w = [x.strip() for x in line.split("|")]
            if len(w) != 3 or len(w[0]) > 31:
                sys.exit("%s:%d: name | before | body" % (source, n))
            items.append(w)
    text = [".set noreorder", ".set noat", ".text"]
    for i, w in enumerate(items):
        name, before, body = w
        count = repeats(body)
        w.append(count)
        text += [".p2align 6", "f%d:" % i, "addiu $29,$29,-16", "sw $31,8($29)", before, ".p2align 6", "1:", ".rept %d" % count, body, ".endr", "addiu $4,$4,-1", "bnez $4,1b", "nop", "lw $31,8($29)", "nop", "jr $31", "addiu $29,$29,16"]
    text += [".p2align 6", "end:"]
    with tempfile.TemporaryDirectory() as d:
        s, o, e, b = (os.path.join(d, x) for x in ("a.s", "a.o", "a.elf", "a.bin"))
        open(s, "w").write("\n".join(text).replace(";", "\n") + "\n")
        subprocess.run(["psp-as", "-march=allegrex", s, "-o", o], check=True)
        subprocess.run(["psp-ld", "-Ttext=0", "-e", "0", "--no-warn-mismatch", o, "-o", e], check=True)
        subprocess.run(["psp-objcopy", "-O", "binary", "-j", ".text", e, b], check=True)
        at = {}
        for line in subprocess.run(["psp-nm", e], check=True, capture_output=True, text=True).stdout.splitlines():
            w = line.split()
            at[w[2]] = int(w[0], 16)
        code = open(b, "rb").read()
    with open(out, "wb") as f:
        f.write(struct.pack("<4sIII", b"LOOP", len(items), int(runs), len(code)))
        for i, w in enumerate(items):
            f.write(struct.pack("<32sI", w[0].encode(), at["f%d" % i] | w[3] << 24))
        f.write(code)
    print("%d loops, %d bytes" % (len(items), len(code)))


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
