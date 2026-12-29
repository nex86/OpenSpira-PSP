#!/usr/bin/env python3
"""Where each function lies in the program, so that those that run one after the other do not push each other out of the CPU's instruction cache
(16 KB: two ways of 128 lines of 64 bytes; a miss costs about 70 clocks, a step has 30,000 to 90,000). Runs on Linux or WSL like the makefile.

  1. a program that lists its calls, and what it lists in the scenes that count (src/call_trace.c, for the emulator only):
       make CALL_TRACE=1 BUILD=~/osp/build-calls            then copy OPENSPIRA/ to an emulator, and for each scene:
       tools/ppsspp.py <PPSSPP> 48 jump:349 profile wait:42      -> PSP/GAME/OPENSPIRA/calls.bin; keep it as calls_349.bin, and so on
  2. the order, from the same sources without CALL_TRACE, and hot.txt from it:
       make
       tools/code_order.py order ~/osp/build-calls ~/osp/build calls_349.bin=349.csv=symbols.txt calls_243.bin=... > new.txt; mv new.txt hot.txt
     349.csv: a recording of the same scene on the PSP (psp_debug.py profile), symbols.txt: of the program that it was made with; an older one will do.
     It tells which loops without calls run. Without recordings (only calls_349.bin) such loops are left out, and the order is worse
  3. make    (it calls "code_order.py link": the linker's script from hot.txt and the sizes that the functions have now)
       tools/code_order.py misses ~/osp/build-calls ~/osp/build calls_349.bin=349.csv=symbols.txt ...     the misses that this program has there

Again after larger changes of the code that runs in every step. A function that is a little longer or shorter does not matter; one with a new name is
reported by "link" and lies anywhere until then.
What runs between two calls is not recorded either: the shortest way through the function's instructions from the one to the other is taken. The
PSP has about 250 misses more for each ms, from the interrupts, the sound's thread and the system calls. hot.txt: the place in the cache (0..127),
the object file and the section."""
import bisect, ctypes, os, re, struct, subprocess, sys
from collections import defaultdict, deque

LINE, SETS = 64, 128
PSPDEV = os.environ.get("PSPDEV") or os.path.expanduser("~/pspdev-v20261203/pspdev")
HOOK = 12  # bytes that gcc -pg adds to a function


def tool(name, *arguments):
    return subprocess.run([PSPDEV + "/bin/psp-" + name, *arguments], stdout=subprocess.PIPE, check=True).stdout.decode()


def object_name(path):
    """port/gfx.o, libc.a:memset.o"""
    path = re.split(r"/obj(?:-usa|-jp-intl)?/", path)[-1]
    if path.startswith("/"):
        path = os.path.basename(path)
    return re.sub(r"\((.*)\)$", r":\1", re.sub(r"^cc\w+\.(ltrans)", r"\1", path))


class Program:
    """a linked program: its functions, and the pieces that the linker can move (one section of one object file)"""
    def __init__(self, build):
        elf = build + "/OpenSpira.elf"
        text = open(build + "/OpenSpira.map").read()
        text = re.sub(r"\n( \.text\S*)\n +0x", r"\n\1 0x", text[text.index("Linker script and memory map"):])
        self.pieces = []  # start, size, name
        for m in re.finditer(r"^ (\.text\S*) +0x([0-9a-f]+) +0x([0-9a-f]+) (\S.*)$", text, re.M):
            if int(m[3], 16):
                self.pieces.append((int(m[2], 16), int(m[3], 16), object_name(m[4]) + " " + m[1]))
        self.pieces.sort()
        self.piece_start = [p[0] for p in self.pieces]
        self.code = {}  # address -> instruction, arguments
        for m in re.finditer(r"^\s*([0-9a-f]+):\t(\S+)[ \t]*(.*)$", tool("objdump", "-d", "--no-show-raw-insn", "-j", ".text", elf), re.M):
            self.code[int(m[1], 16)] = m[2], m[3]
        end = max(self.code) + 4
        names = {}
        for l in tool("nm", "-n", elf).splitlines():
            x = l.split()
            if len(x) == 3 and x[1] in "tT" and int(x[0], 16) < end and x[2] != "_ftext":
                names.setdefault(int(x[0], 16), x[2])
        self.start = sorted(names)
        self.name, self.size, self.piece = [], [], []
        for a, b in zip(self.start, self.start[1:] + [end]):
            k = bisect.bisect_right(self.piece_start, a) - 1
            self.piece.append(k)
            self.size.append(min(b, self.pieces[k][0] + self.pieces[k][1]) - a)
            self.name.append(self.pieces[k][2].split()[0] + " " + names[a])
        self.index = {n: i for i, n in enumerate(self.name)}

    def at(self, address):
        i = bisect.bisect_right(self.start, address) - 1
        return i if i >= 0 and address < self.start[i] + self.size[i] else -1

    def find(self, name):
        return next(i for i, n in enumerate(self.name) if n.endswith(" " + name))


def target(arguments):
    m = re.search(r"([0-9a-f]+) <", arguments)
    return int(m[1], 16) if m else None


class Ways:
    """what a function of the program with CALL_TRACE runs between two of its calls"""
    def __init__(self, program):
        self.p = p = program
        self.jumps, self.graph, self.loops = {}, {}, {}
        self.scene()
        mcount = p.start[p.find("_mcount")]
        self.frame, self.hook = [0] * len(p.start), [0] * len(p.start)  # its stack; behind the call of _mcount, 0 = it is not recorded
        for f, start in enumerate(p.start):
            for x in range(start, start + min(p.size[f], 400), 4):
                op, arguments = p.code.get(x, ("", ""))
                if op == "addiu" and arguments.startswith("sp,sp,-") and not self.frame[f]:
                    self.frame[f] = int(arguments[7:])
                if op == "jal" and target(arguments) == mcount:
                    self.hook[f] = x + 8
                    break

    def scene(self):
        self.known, self.often, self.passed, self.steps, self.counting = {}, defaultdict(int), None, 0, None

    def ends_with(self, f, to):
        """whether f jumps to that function at its end, which then goes back to where f was called"""
        if (f, to) not in self.jumps:
            p = self.p
            self.jumps[f, to] = any(p.code.get(x, " ")[0] in ("j", "b") and target(p.code[x][1]) == p.start[to] for x in range(p.start[f], p.start[f] + p.size[f], 4))
        return self.jumps[f, to]

    def blocks(self, f):
        """the function's instructions in blocks: start -> [end, where it goes on, whether it ends with a recorded call], and the starts"""
        if f in self.graph:
            return self.graph[f]
        code, low, high = self.p.code, self.p.start[f], self.p.start[f] + self.p.size[f]
        heads, ends = {low, self.hook[f] or low}, {}
        for x in range(low, high, 4):
            op, arguments = code.get(x, ("", ""))
            to = target(arguments)
            if op in ("j", "b") or (op == "jr" and arguments != "ra"):
                # jr: a table; it may go to all places that nothing else falls into
                follow = [to] if op != "jr" else [y for y in range(low + 8, high, 4) if code.get(y - 8, " ")[0] in ("b", "j", "jr")]
                ends[x] = [y for y in follow if low <= y < high], False
            elif op == "jr":
                ends[x] = [], False
            elif op == "jal" or op == "jalr":
                t = self.p.at(to) if to is not None else -1
                if op == "jal" and (t < 0 or not self.hook[t]):
                    continue
                ends[x] = [x + 8], True
            elif op and op[0] == "b" and op != "break" and op[:3] != "bit" and to is not None:
                ends[x] = [y for y in (x + 8, to) if low <= y < high], False
            else:
                continue
            heads.update(ends[x][0] + [x + 8])
        heads = sorted(x for x in heads if low <= x < high)
        graph = {}
        for a, b in zip(heads, heads[1:] + [high]):
            x = next((x for x in range(max(low, a), b, 4) if x in ends), None)
            # the instruction behind a jump belongs to it, also when something else jumps there
            graph[a] = [min(high, x + 8), ends[x][0], ends[x][1]] if x is not None else [b, [b] if b < high else [], False]
        self.graph[f] = graph, heads
        return self.graph[f]

    def way(self, f, begin, end, depth=0):
        """from an address to the call at end, None: to where the function goes back. A list of (function, first byte, last byte + 1)"""
        if (f, begin, end) not in self.known:
            self.known[f, begin, end], reached = self.search(f, begin, end, depth)
            if self.counting is not None:
                self.reached[f, begin, end] = reached
        if self.counting is not None:
            self.counting[f, begin, end] += 1
        return self.known[f, begin, end]

    def search(self, f, begin, end, depth):
        code, (graph, heads) = self.p.code, self.blocks(f)
        if begin not in graph:
            return [], []
        last = lambda b: graph[b][2] and graph[b][0] - 8 == end if end is not None else not graph[b][1] and not graph[b][2]
        came, todo, found = {begin: None}, deque([begin]), None
        while todo:  # all that can run before the next call
            b = todo.popleft()
            if last(b):
                found = b if found is None else found
            elif not graph[b][2]:
                for y in graph[b][1]:
                    if y not in came:
                        came[y] = b
                        todo.append(y)
        if found is None:
            return [], []
        path = [found]
        while came[path[-1]] is not None:
            path.append(came[path[-1]])
        path.reverse()
        extra, on_path = {b for b in came if self.runs(b, graph[b][0] - b) and not graph[b][2] and self.repeats(f, b)}, set(path)
        parts = []
        for b in path:
            parts.append(b)
            todo = deque([b])
            while todo:  # the loops beside it in which the PSP was seen
                for y in graph[todo.popleft()][1]:
                    if y in extra and y not in on_path:
                        extra.discard(y)
                        parts.append(y)
                        todo.append(y)
        parts += sorted(x for x in extra if x not in on_path)
        way = []
        for a in parts:
            b, call = graph[a][0], graph[a][0] - 8 if graph[a][2] else None
            for x in range(a, b, 4):  # what is called on the way and is not recorded: the C library
                if code[x][0] == "jal" and x != call and depth < 6:
                    t = self.p.at(target(code[x][1]))
                    if t >= 0 and not self.hook[t]:
                        way.append((f, a, x + 8))
                        way += self.way(t, self.p.start[t], None, depth + 1)
                        a = x + 8
            if a < b:
                way.append((f, a, b))
        return way, list(came)

    def runs(self, block, size):
        """was the PSP in it as often as it must be when it runs each time that the way to the next call leads past it? (at least 1.2 clocks for an instruction)"""
        return self.passed and self.often[block] > 0.4 * self.passed[block] * self.steps * size / 4 * 1.2 / 333000

    def repeats(self, f, block):
        """whether it is in a loop without recorded calls"""
        if block not in self.loops:
            graph, _ = self.blocks(f)
            seen, todo = set(), [block]
            while todo and block not in seen:
                b = todo.pop()
                if not graph[b][2]:
                    todo += [y for y in graph[b][1] if y not in seen]
                    seen.update(graph[b][1])
            self.loops[block] = block in seen
        return self.loops[block]

    def seen(self, recording, symbols, home, steps):
        """what runs in loops without calls is not in the list of calls. The PSP's recording (src/profile.c) has the place where the CPU was at each
        ms: counts them for each block, and how often a step comes past it"""
        self.known, self.counting, self.reached = {}, defaultdict(int), {}
        for calls in steps:
            self.run(home, calls)
        self.passed = defaultdict(float)
        for key, n in self.counting.items():
            for b in self.reached[key]:
                self.passed[b] += n / len(steps)
        self.known, self.counting = {}, None
        p, by_name = self.p, defaultdict(list)
        for i, n in enumerate(p.name):
            by_name[n.split()[1]].append(i)
        table = sorted((int(x[0], 16), x[2]) for x in map(str.split, open(symbols)) if len(x) == 3 and x[1] in "tT")
        places = [a for a, _ in table]
        head, samples = None, 0
        for l in open(recording, encoding="latin-1"):
            m = re.match(r"# (\d+) frames, (\d+) ms", l)
            if m:
                step = int(m[2]) / int(m[1])
            if l.startswith("# samples"):
                head = int(l.split()[-1], 16) - next(a for a, n in table if n == "debug_frame")
            elif head is not None and l[0] != "#":
                for a in l.split():
                    samples += 1
                    x = int(a, 16) - head
                    i = bisect.bisect_right(places, x) - 1
                    if not 0 <= i < len(table) - 1:
                        continue
                    for f in by_name.get(table[i][1], []):
                        hook = self.hook[f] - p.start[f] if self.hook[f] else 0
                        at = int((x - places[i]) * (p.size[f] - (HOOK if hook else 0)) / (places[i + 1] - places[i]))
                        at += p.start[f] + (HOOK if hook and at >= hook - HOOK else 0)
                        _, heads = self.blocks(f)
                        self.often[heads[max(0, bisect.bisect_right(heads, at) - 1)]] += 1
        self.steps = samples / step

    def run(self, home, calls):
        """the pieces of code of a step, one after the other, from the list of src/call_trace.c"""
        p, base, out, stack, place = self.p, home - self.p.start[self.p.find("debug_frame")], [], [], {}
        for here, back, sp in calls:
            f = place.get(here)
            if f is None:
                f = place[here] = p.at(here - base)
            if f < 0:
                continue
            at_start = sp + 8 + self.frame[f]
            back -= base
            last = -1
            while stack:
                g, inner, on = stack[-1]
                if inner >= at_start and p.start[g] <= back - 8 < p.start[g] + p.size[g]:
                    if on != back or last < 0 or not self.ends_with(last, f):
                        out += self.way(g, on, back - 8)
                    stack[-1] = g, inner, back
                    break
                if inner > at_start:  # called from something that is not recorded
                    break
                out += self.way(g, on, None)
                last = g
                stack.pop()
            out.append((f, p.start[f], self.hook[f]))
            stack.append((f, sp + 8, self.hook[f]))
        return out


def recorded(path, most=3):
    """(step, address of debug_frame, calls): some steps from the later half, when the scene runs"""
    d, at, found = open(path, "rb").read(), 0, []
    while at < len(d):
        magic, step, n, home = struct.unpack_from("<4I", d, at)
        if magic != 0x4C4C4143:
            sys.exit(path + ": not from src/call_trace.c")
        found.append((step, home, at + 16, n))
        at += 16 + n * 12
    found = found[len(found) // 2:]
    for step, home, at, n in found[::max(1, len(found) // most)][:most]:
        yield step, home, struct.iter_unpack("<3I", d[at:at + n * 12])


def carry(ways, program, run):
    """the same in the program that is to be ordered: (piece, first byte, last byte + 1)"""
    t, known, out = ways.p, {}, []
    for f, a, b in run:
        if f not in known:
            k = program.index.get(t.name[f], -1)
            hook = ways.hook[f] - t.start[f] if ways.hook[f] else 0
            known[f] = k, hook, program.size[k] / max(4, t.size[f] - (HOOK if hook else 0)), program.start[k] - program.pieces[program.piece[k]][0]
        k, hook, rate, inner = known[f]
        if k < 0:
            continue
        a, b = a - t.start[f], b - t.start[f]
        if hook:
            a, b = (x if x < hook - HOOK else max(hook, x) - HOOK for x in (a, b))
        a, b = int(a * rate) & ~3, min(program.size[k], int(b * rate + 3) & ~3)
        if a < b:
            out.append((program.piece[k], inner + a, inner + b))
    return out


def misses(runs, start):
    """of all pieces, when they lie there"""
    sets, count = [[-1, -1] for _ in range(SETS)], defaultdict(int)
    for k, a, b in runs:
        for l in range((start[k] + a) // LINE, (start[k] + b - 1) // LINE + 1):
            s = sets[l % SETS]
            if s[1] != l:
                if s[0] != l:
                    count[k] += 1
                s[0], s[1] = s[1], l
    return count


def runs_of(arguments):
    ways, program = Ways(Program(arguments[0])), Program(arguments[1])
    for scene in arguments[2:]:
        path, *recording = scene.split("=")
        steps = [(step, home, list(calls)) for step, home, calls in recorded(path)]
        ways.scene()
        if recording:
            ways.seen(*recording, steps[0][1], [calls for _, _, calls in steps])
        for step, home, calls in steps:
            yield program, os.path.basename(path), step, carry(ways, program, ways.run(home, calls))


def order(arguments):
    helper = os.path.join(os.path.dirname(os.path.abspath(__file__)), "code_order.c")
    library = arguments[1] + "/code_order.so"
    subprocess.run(["gcc", "-std=gnu11", "-O2", "-fopenmp", "-shared", "-fPIC", helper, "-o", library], check=True)
    place_code = ctypes.CDLL(library).place_code
    scenes = list(runs_of(arguments))
    program = scenes[0][0]
    everything = [x for s in scenes for x in s[3]]
    times, first = defaultdict(int), {}
    for k, a, b in everything:
        times[k] += 1
        first.setdefault(k, len(first))
    hot = sorted((k for k in times if times[k] > 4 * len(scenes)), key=lambda k: -times[k])
    number = {k: i for i, k in enumerate(hot)}
    accesses, last = [], -1
    for k, a, b in everything:
        i = number.get(k)
        if i is not None:
            for l in range(a // LINE, (b - 1) // LINE + 1):
                if i << 16 | l != last:
                    last = i << 16 | l
                    accesses.append(last)
    lines = [(program.pieces[k][1] + LINE - 1) // LINE for k in hot]
    use = defaultdict(int)
    for x in accesses:
        use[x >> 16] += 1
    n = len(hot)
    place = (ctypes.c_int * n)(*[-1] * n)

    @ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_int, ctypes.c_int)
    def report(number, count):
        print("pass %d: %d misses a step" % (number, count / len(scenes)), file=sys.stderr)
        return 0
    print("%d steps, %d pieces of %d KB, %d lines used a step" % (len(scenes), n, sum(lines) * LINE >> 10, len(accesses) / len(scenes)), file=sys.stderr)
    now = misses(everything, [p[0] for p in program.pieces])
    print("the program as it is: %d misses a step" % (sum(now.values()) / len(scenes)), file=sys.stderr)
    place_code(n, (ctypes.c_int * n)(*lines), len(accesses), (ctypes.c_uint32 * len(accesses))(*accesses),
               (ctypes.c_int * n)(*sorted(range(n), key=lambda i: -use[i])), place, 12, report)
    print("# where the functions that run in every step lie: place in the instruction cache (- = anywhere), object file, section. Made by tools/code_order.py, see there")

    def line(where, k):
        _, size, name = program.pieces[k]
        print("%s %s" % (where, name) + ("" if name.startswith(("port/", "src/")) else " %d" % size))  # "link" does not know the libraries' sizes
    at = 0
    left = set(range(n))
    while left:  # one behind the other, the next is the one that leaves the smallest gap
        i = min(left, key=lambda i: ((place[i] - at) % SETS, -lines[i]))
        left.remove(i)
        at = place[i] + lines[i]
        line(place[i], hot[i])
    for k in sorted((k for k in times if k not in number), key=first.get):
        line("-", k)


def link(arguments):
    """the linker's script: hot.txt, file with the names of all object files"""
    paths = {object_name(p): p for p in open(arguments[1]).read().split()}
    size = {}
    for l in tool("objdump", "-h", *paths.values()).splitlines():
        m = re.match(r"(\S+): +file format", l)
        if m:
            name = object_name(m[1])
        m = re.match(r" *\d+ (\.text\S*) +([0-9a-f]+)", l)
        if m and int(m[2], 16):
            size[name + " " + m[1]] = (int(m[2], 16) + 3) & ~3
    hot, gone, listed = [], [], set()
    for l in open(arguments[0]):
        x = l.split()
        if not x or x[0] == "#":
            continue
        name = " ".join(x[1:3])
        if name not in size and len(x) < 4:
            gone.append(name)
            continue
        listed.add(name)
        hot.append((x[0], name, size.get(name) or int(x[3])))
    cold = sorted((s, n) for n, s in size.items() if n not in listed)
    at = filled = empty = 0

    def put(name):
        where, section = name.split()
        path = paths.get(where) or "*" + where
        print("    %s(%s)" % (path, section))
    for place, name, n in hot:
        if place != "-":
            aim = at + -at % LINE
            aim += (int(place) - aim // LINE) % SETS * LINE
            while cold and aim - at >= cold[0][0]:  # the largest one that fits
                s, filler = cold.pop(bisect.bisect_right(cold, (aim - at, "~")) - 1)
                put(filler)
                at += s
                filled += s
            print("    . = MAX(., %d);" % aim)
            empty += aim - at
            at = aim
        put(name)
        at += n
    print("%s: %d KB in order, %d KB of other functions and %d KB of nothing between them%s" %
          (arguments[0], at >> 10, filled >> 10, empty >> 10, "; not in the program: " + ", ".join(gone) if gone else ""), file=sys.stderr)


def show(arguments):
    total = defaultdict(int)
    for program, path, step, run in runs_of(arguments):
        count = misses(run, [p[0] for p in program.pieces])
        total[path] += sum(count.values())
        print("%s step %d: %d misses: %s" % (path, step, sum(count.values()), ", ".join("%s %d" % (program.pieces[k][2].split(".text.")[-1], n)
                                                                                         for k, n in sorted(count.items(), key=lambda x: -x[1])[:30])))
    print(", ".join("%s: %d" % (k, n / 3) for k, n in total.items()))


if __name__ == "__main__":
    what = {"order": (order, 4), "link": (link, 3), "misses": (show, 4)}.get(sys.argv[1] if len(sys.argv) > 1 else "")
    if not what or len(sys.argv) < what[1]:
        sys.exit(__doc__)
    what[0](sys.argv[2:])
