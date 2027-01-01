#!/usr/bin/env python3
"""Looks in a finished program whether src/ulv.c can keep the PSP-1000's fault with ulv.q (src/ulv.h) from it.

usage: check_ulv.py <OpenSpira.elf> <overlays.bin>        returns 1 and the places if something is wrong. psp-objdump is in the PATH, or OBJDUMP names it

Each lvl.q has to have its lvr.q behind it, and nothing jumps between them or has one of them in its delay slot: then a jump can take their place. ulv.c leaves out those that
spoil $f4 to $f19: here all ways through the code are followed from there until the register is written again. It is needed if it is read before that, if a function
that it is given to as an argument reads it, or if it is one that belongs to the caller ($f20 to $f31) and the function ends without having put it back."""
import os, re, struct, subprocess, sys

LINE = re.compile(r"^\s*([0-9a-f]+):\s+[0-9a-f]{8}\s+(\S+)\s*(.*)$")
NAME = re.compile(r"^([0-9a-f]+) <(.+)>:$")
TARGET = re.compile(r"(?:^|,)([0-9a-f]+) <")
BRANCH = re.compile(r"^(b|b[a-z0-9.]*l?|bc1[tf]l?|bv[tf]l?)$")
NOT_BRANCH = {"bitrev", "break"}

code, order, starts, switch = {}, [], {}, {}


def load(path):
    """the program's instructions, and where its switches go: the words of its data that are places in a function"""
    name = ""
    for d in (code, starts, switch):
        d.clear()
    order.clear()
    text = subprocess.run([os.environ.get("OBJDUMP", "psp-objdump"), "-d", path], stdout=subprocess.PIPE, check=True).stdout.decode("latin-1")
    for l in text.splitlines():
        m = LINE.match(l)
        if m:
            a = int(m.group(1), 16)
            code[a] = (m.group(2), m.group(3))
            order.append(a)
            starts[a] = name
            continue
        m = NAME.match(l)
        if m:
            name = m.group(2)
    data = open(path, "rb").read()
    at, size, count = struct.unpack_from("<I", data, 32)[0], *struct.unpack_from("<HH", data, 46)
    head = [struct.unpack_from("<10I", data, at + i * size) for i in range(count)]
    for h in head:
        if h[1] != 9 or not head[h[7]][2] & 2 or head[h[7]][2] & 4:
            continue
        to = head[h[7]]                         # relocations of data: the words that are addresses
        for i in range(h[4], h[4] + h[5], 8):
            place, how = struct.unpack_from("<II", data, i)
            if how & 255 == 2 and to[1] == 1:
                w = struct.unpack_from("<I", data, to[4] + place - to[3])[0]
                if w in code and starts.get(w - 4) == starts[w]:    # not a function's own address
                    switch.setdefault(starts[w], set()).add(w)


def fpu(text):
    return [int(x) for x in re.findall(r"\$f(\d+)\b", text)]


def use(a, r):
    """'read', 'write' or None: what the instruction does first with the register"""
    op, text = code[a]
    f = fpu(text)
    if r not in f:
        return None
    if op in ("swc1", "mfc1", "s.s") or op.startswith("c."):
        return "read"
    if op in ("lwc1", "mtc1", "l.s", "li.s"):
        return "write"
    return "read" if r in f[1:] else "write"


def branch(op):
    return op not in NOT_BRANCH and BRANCH.match(op)


def follow(start, r, called=False, seen=None, depth=0):
    """the place where the register's number is needed, or None"""
    seen, todo = set() if seen is None else seen, [start]
    while todo:
        a = todo.pop()
        name = starts.get(a)
        while a in code and a not in seen and starts[a] == name:   # it does not run on into the next function: the last call does not return
            seen.add(a)
            op, text = code[a]
            u = use(a, r)
            if u == "read":
                return a
            if u == "write":
                break
            jump = op in ("j", "b", "jr", "jal", "jalr", "bal") or branch(op)
            if not jump:
                a += 4
                continue
            slot, likely = use(a + 4, r) if a + 4 in code else None, op.endswith("l") and branch(op) and op != "bal"
            if slot == "read":
                return a + 4
            t = TARGET.search(text)
            t = int(t.group(1), 16) if t else None
            if op in ("jal", "jalr", "bal"):
                if slot == "write" or r < 12:
                    break
                if r < 20:                      # an argument? else it is lost
                    if t in code and depth < 6:
                        bad = follow(t, r, True, set(), depth + 1)
                        if bad is not None:
                            return bad
                    break
                a += 8
                continue
            if op == "jr" and "ra" in text:
                if slot != "write" and 20 <= r and not called:
                    return a
                break
            if op == "jr":
                if slot != "write":
                    todo += switch.get(name, ())
                break
            if slot == "write" and not likely:
                break
            if t is not None and slot != "write":
                todo.append(t)
            if op in ("j", "b"):
                break
            a += 8
    return None


def jumps(op):
    return op in ("j", "b", "jr", "jal", "jalr", "bal") or bool(branch(op))


def program(path):
    load(path)
    wrong, number, spoil = [], 0, 0
    targets = set().union(*switch.values())
    for a in order:
        t = TARGET.search(code[a][1]) if jumps(code[a][0]) else None
        if t:
            targets.add(int(t.group(1), 16))
    for a in order:
        op, text = code[a]
        if op not in ("lvl.q", "lvr.q"):
            continue
        c = re.match(r"([CR])(\d)(\d)(\d)\.q,(-?\d+)(.*)", text)
        other = (c.group(1, 2, 3, 4), int(c.group(5)) + (-12 if op == "lvl.q" else 12), c.group(6))
        b = a + (4 if op == "lvl.q" else -4)
        d = re.match(r"([CR])(\d)(\d)(\d)\.q,(-?\d+)(.*)", code.get(b, ("", ""))[1])
        if code.get(b, ("",))[0] != ("lvr.q" if op == "lvl.q" else "lvl.q") or not d or (d.group(1, 2, 3, 4), int(d.group(5)), d.group(6)) != other:
            wrong.append("%x in %s: %s %s has no other half" % (a, starts[a], op, text))
        if op == "lvr.q":
            if a in targets:
                wrong.append("%x in %s: a jump goes between the two" % (a, starts[a]))
            continue
        if a - 4 in code and jumps(code[a - 4][0]):
            wrong.append("%x in %s: in a delay slot" % (a, starts[a]))
        r = int(c.group(2)) * 4 + int(c.group(3) if c.group(1) == "C" else c.group(4))
        at = follow(a + 8, r)
        number += 1
        spoil += at is not None
        if at is not None and 4 <= r < 20:
            wrong.append("%x in %s: %s spoils $f%d, which is needed at %x in %s: %s %s. src/ulv.c leaves this register out" % (a, starts[a], text, r, at, starts[at], *code[at]))
    return wrong, "%d ulv.q, %d would spoil a number on a PSP-1000" % (number, spoil)


def effects(path):
    """the battle effects' code, see overlays.py: ulv.c changes all of them"""
    most = int(re.search(r"#define ULV_EFFECT (\d+)", open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../src/ulv.h"), encoding="utf-8").read()).group(1))
    d, wrong, largest = open(path, "rb").read(), [], 0
    for i in range(struct.unpack_from("<I", d, 8)[0]):
        at, size = struct.unpack_from("<II", d, 12 + i * 8)
        if not size:
            continue
        w, n = struct.unpack_from("<%dI" % (struct.unpack_from("<I", d, at)[0] // 4), d, at + 16), 0
        for j, x in enumerate(w):
            if x >> 26 != 0x35 or x & 2:
                continue
            y, before = w[j + 1] if j + 1 < len(w) else 0, w[j - 1] if j else 0
            n += 1
            if y >> 26 != 0x35 or not y & 2 or (x ^ y) & 0x03FF0001:
                wrong.append("battle effect %d, %x: no other half" % (i, j * 4))
            if before >> 26 in (1, 2, 3, 4, 5, 6, 7, 20, 21, 22, 23) or (before >> 26 == 0 and before & 0x3E == 8) or before >> 21 in (0x228, 0x248):
                wrong.append("battle effect %d, %x: in a delay slot" % (i, j * 4))
        largest = max(largest, n)
    if largest > most:
        wrong.append("a battle effect has %d: more than ULV_EFFECT in src/ulv.h" % largest)
    return wrong, "%d at most in a battle effect" % largest


if __name__ == "__main__":
    a, b = program(sys.argv[1]), effects(sys.argv[2])
    for w in a[0] + b[0]:
        print("ulv.q: " + w)
    print("ulv.q: %s, %s: %s" % (a[1], b[1], "NOT all can be kept from it" if a[0] + b[0] else "src/ulv.c can keep it from all of them"))
    sys.exit(len(a[0] + b[0]) != 0)
