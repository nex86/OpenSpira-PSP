#!/usr/bin/env python3
"""The ways into the parts of the game's code that are loaded when one of their functions is called (src/parts.h, src/lazy.S).
usage: lazy.py <folder for the files> <objects.txt> <function>,<function>... <name>=<object>,<object>... ...
  objects.txt: all objects that can call them. The functions: these are in the program as well, nobody calls them in the part. Writes lazy_ways.S for the program, with each of the parts' functions that something else uses, and for each
  part lazy_<name>.S, its beginning: their addresses. Such a part may have no variables that others use, and none with a value: they are lost when it goes."""
import os, subprocess, sys

out, listed, kept, parts = sys.argv[1], sys.argv[2], sys.argv[3].split(","), [p.split("=") for p in sys.argv[4:]]
run = lambda tool, a: subprocess.run([tool] + a, stdout=subprocess.PIPE, check=True).stdout.decode().splitlines()


def symbols(objects):
    need, have = {}, {}
    for l in (l for i in range(0, len(objects), 400) for l in run("psp-nm", ["-A"] + objects[i:i + 400])):
        f, rest = l.split(":", 1)
        p = rest.split()
        if p[0] == "U":
            need.setdefault(p[1], set()).add(f)
        elif len(p) == 3 and p[1] in "TDBRCVWGS":
            have[p[2]] = p[1]
    return need, have


def write(path, text):
    if not os.path.exists(path) or open(path).read() != text:
        open(path, "w").write(text)


objects = open(listed).read().split()
need, _ = symbols(objects)
ways = "/* made by tools/lazy.py */\n.set noreorder\n.set noat\n.text\n"
for n, (name, members) in enumerate(parts):
    members = members.split(",")
    _, have = symbols(members)
    used = sorted(s for s in have if s not in kept and need.get(s, set()) - set(members))
    for s in used:
        if have[s] != "T":
            sys.exit("lazy.py: %s in %s is no function" % (s, name))
    for l in run("psp-size", members)[1:]:
        if l.split()[1] != "0":
            sys.exit("lazy.py: %s has variables with a value" % l.split()[5])
    write("%s/lazy_%s.S" % (out, name), '/* made by tools/lazy.py */\n.section .part, "a"\n' + "".join(".word %s\n" % s for s in used))
    for i, s in enumerate(used):
        ways += ".globl %s\n.type %s, @function\n.ent %s\n%s: j lazy_way_%d\n li $24, %d\n.end %s\n" % (s, s, s, s, n, i * 4, s)
    ways += """lazy_way_%d:
 lui $25, %%hi(lazy + %d)
 addiu $25, $25, %%lo(lazy + %d)
 lw $15, 0($25)
 bnez $15, 1f
 sw $25, 4($25)
 j lazy_first
 nop
1:
 addu $15, $15, $24
 lw $15, 0($15)
 jr $15
 nop
""" % (n, n * 8, n * 8)
    print("part %s: %d ways into it" % (name, len(used)))
write(out + "/lazy_ways.S", ways)
