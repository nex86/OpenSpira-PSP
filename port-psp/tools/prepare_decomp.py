#!/usr/bin/env python3
"""Stage the decomp's game sources for a 32-bit little-endian host (PSP, and the i686 desktop check build).

usage: prepare_decomp.py <decomp checkout> <stage folder> [plain]     plain: without game/vfpu

The decomp stays untouched: a changed copy goes to the stage folder, and only files whose text differs are written (make
rebuilds just those). The changes are mechanical, so that an update of the decomp needs no hand work:
  long          64 bits on the EE, 32 on the PSP -> long long; numbers with L and UL -> LL and ULL
  asm           register pins and empty statements dropped (the same rule as the decomp's own tools/portcheck.py); one that gives its input
                to another variable -> an assignment
  u_long128     a 16-byte structure (no 128-bit integers on 32-bit targets); assignments of numbers through U128_SET
  addresses     fixed EE work memory (0x01B00000..0x02000000) -> EE_ADDR(...), a pointer compared with one -> EE_PS2(pointer), the scratchpad 0x70000000 -> EE_SPR(...),
                hardware registers (0x1000xxxx, 0x1200xxxx) -> EE_HW(...), plain memory; writes that start a DMA -> a call
  locals        arrays on the stack: the EE's compiler gave each whole quadwords, and the game writes a fourth number behind float[3]
                -> float[4], the same for the other plain types
  libraries     of the SDK only the functions in SDK_KEEP, the rest is the port's (src/)
then the port's own changes: game/patches.py (text replacements, each must match), single functions and macros in game/vfpu/<file> that take
the place of those of the same name in the decomp's <file> (its vector helpers, on the PSP's VFPU), and whole files in game/src, game/include
that take the place of the decomp's file of the same name.
"""
import os, re, subprocess, sys

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PIN = re.compile(r'(register\b[^;=]*?|\b\w+\s*)__asm__\s*\(\s*"\$?[a-z]*\d*"\s*\)')
EMPTY = re.compile(r'__asm__\s*(?:volatile|__volatile__)?\s*\(\s*""')
COPY = re.compile(r'__asm__ volatile\(""\s*:\s*"=r"\((\w+)\)\s*:\s*"0"\((\w+)\)\)')
FIXED = re.compile(r'\b0x0?(?:1[B-Fb-f][0-9A-Fa-f]{5}|1[Aa][Ff]{5}|A00000)[uU]?\b')
COMPARED = re.compile(r'(\((?:uptr|sptr)\)[\w.>-]+|\bDISC_ADDR\(\w+\)|\bkey) (<=|>=|<|>) (0x0?[12][0-9A-Fa-f]{6})U?\b')
HW = re.compile(r'(\*\s*\)\s*)(0x1(?:000[0-9A-Fa-f]{4}|200[01][0-9A-Fa-f]{3}))\b')
KICKS = (
    (re.compile(r'\b(?:DMA_GIF_CHANNEL->chcr\.word|GIF_CHCR) = (?:0x100|GIF_CHANNEL_BUSY|ABM_DMA_START);'), "eeGifKick();"),
    (re.compile(r'\b(?:DMA_GIF_CHANNEL|gif)->chcr\.word = (?:0x105|\(control & ~0xCU\) \| MD_DMA_SEND_CHAIN)'), "eeGifChain()"),
    (re.compile(r'\bDMA_FROM_SPR_CHANNEL->chcr\.word = MD_DMA_START;'), "eeFromSpr();"),
)
SDK_KEEP = {
    "src/sdk/libgraph/libgraph.c": ("sceGsGetGParam", "sceGsSetDefDispEnv", "sceGszbufaddr", "sceGsSetDefDrawEnv",
                                    "sceGsSetDefDrawEnv2", "sceGsSetDefLoadImage", "sceGsSetDefStoreImage"),
}
# only on the demo discs, the Korean disc or the earliest Japanese one
OTHER_DISCS = {"src/game/tk/demo_disc.c", "src/game/main/sg_gs_stub.c", "src/game/op/op_deferred.c", "src/game/op/op_filter_color.c",
               "src/game/op/op_filter_light.c", "src/game/op/op_filter_overlay.c"}
SPR = re.compile(r'\b0x7000(?:[0-3][0-9A-Fa-f]{3}|4000)\b')
SPR_LINE = re.compile(r'\*\)\s*0x7000|\(\*\)\[4\]\)0x7000|scratch(pad)? = 0x7000|address\[0\] = 0x7000|\(uptr\)0x7000|\(uptr\)\(g_SgMfifoSide|positionAxes')
SPR_DMA = re.compile(r'\(void \*\)0xF0000000U')  # the scratchpad for the DMA controller
TI = re.compile(r'^typedef (?:unsigned )?(?:int|u32) (\w+) __attribute__\(\(mode\(TI\)\)\);', re.M)
LONG = re.compile(r'\b(0[xX][0-9A-Fa-f]+|\d+)([uU]?[lL]|[lL][uU])\b')
SET128 = re.compile(
    r'^(?P<pre>[ \t]*)(?P<l>(?:[^\n;="]*(?:\.|->)(?:q|ul128|quad|dmatag|st0|st1|rgba|rgbaq|xyz0|xyz1)|'
    r'\*\((?:u_long128|u128|u128_t|qword) \*\)[^\n;=]*|\(\(u_long128 \*\)\w+\)\[\d\]|\*slot|\*quad\+\+|ones|unitVector|corner\d)) = '
    r'(?P<r>0|-1|0x[0-9A-Fa-f]+|DMA_TAG_\w+\([^;\n]*\));', re.M)


SIZES = {"float": 4, "f32": 4, "int": 4, "s32": 4, "u32": 4, "unsigned int": 4, "s16": 2, "u16": 2, "short": 2, "unsigned short": 2, "u8": 1, "s8": 1,
         "char": 1, "unsigned char": 1, "signed char": 1, "u64": 8, "s64": 8}
LOCAL = re.compile(r"^([ \t]+)(%s)( [^;=(){}]*\[[^;=]*)(=[^;]*)?;" % "|".join(sorted(SIZES, key=len, reverse=True)), re.M)
DIM = re.compile(r"(?<![\w\]*])(\w+)\[(\d+|0[xX][0-9A-Fa-f]+)\](?!\[)")
RECORD = re.compile(r"((?:struct|union)\b[^;{}()]*\{(?:[^{}]|\{(?:[^{}]|\{[^{}]*\})*\})*\})")
BODY = re.compile(r"^\{\n.*?^\}|\) *\{\n.*?^\}", re.M | re.S)


def whole_quadwords(text):
    """arrays declared inside functions get a size of whole quadwords"""
    def body(m):
        code = m[0]

        def local(d):
            size = SIZES[d[2]]

            def dim(a):
                n = int(a[2], 0)
                if n * size % 16 == 0 or re.search(r"\bsizeof\b *\(? *%s\b" % a[1], code):
                    return a[0]
                return "%s[%d]" % (a[1], (n * size + 15) // 16 * 16 // size)
            return d[1] + d[2] + DIM.sub(dim, d[3]) + (d[4] or "") + ";"
        parts = RECORD.split(code)
        return "".join(t if i & 1 else LOCAL.sub(local, t) for i, t in enumerate(parts))
    return BODY.sub(body, text)


def closing(text, i):
    depth, quoted = 0, False
    while True:
        c = text[i]
        if quoted:
            if c == "\\":
                i += 1
            elif c == '"':
                quoted = False
        elif c == '"':
            quoted = True
        elif c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
            if not depth:
                return i
        i += 1


def fixed_addresses(text, path):
    out = []
    for line in text.split("\n"):
        code = "" if re.match(r"\s*\*(\s|/|$)", line) else line.split("/*")[0]
        rest = line[len(code):]
        code = SPR_DMA.sub("(void *)EE_SPR(0x70000000)", code)
        if not re.match(r"\s*case ", code):  # battle scenes have such numbers
            code = COMPARED.sub(lambda m: "EE_PS2(%s) %s %s" % (m[1], m[2], m[3].replace("0x", "0X")), code)  # X: not one for the next line
            code = FIXED.sub(lambda m: "EE_ADDR(%s)" % m[0], code)
        code = HW.sub(lambda m: "%sEE_HW(%s)" % (m[1], m[2]), code)
        for kick, call in KICKS:
            code = kick.sub(call, code)
        if re.search(r"\b(?:DMA_GIF_CHANNEL->chcr\.word|GIF_CHCR) = ", code):  # nothing would be sent, and the next wait for the channel would never end
            sys.exit("%s: an unknown way to start the GIF's channel: %s" % (path, code.strip()))
        if SPR.search(code) and (SPR_LINE.search(code) or path.endswith("sg_mfifo.c")):
            code = SPR.sub(lambda m: "EE_SPR(%s)" % m[0], code)
        out.append(code + rest)
    return "\n".join(out)


def transform(text, path):
    text = PIN.sub(lambda m: m[1], text)
    text = COPY.sub(lambda m: "%s = %s" % (m[1], m[2]), text)
    out, pos = [], 0
    for m in EMPTY.finditer(text):
        if m.start() >= pos:
            out.append(text[pos:m.start()] + "(void)0")
            pos = closing(text, text.index("(", m.start())) + 1
    text = "".join(out) + text[pos:]
    text = re.sub(r"\blong long\b|\blong\b", "long long", text)
    text = whole_quadwords(text) if path.endswith(".c") else text
    text = LONG.sub(lambda m: m[1] + ("ULL" if "u" in m[2].lower() else "LL"), text)
    if path != "include/common.h":  # it has its own patch
        text = TI.sub(lambda m: "" if m[1] == "u_long128" else "typedef u_long128 %s;" % m[1], text)
    text = text.replace("(u_long128)0x70000008ULL", "u128_int(0x70000008)")
    text = SET128.sub(lambda m: "%sU128_SET(%s, %s);" % (m["pre"], m["l"], m["r"]), text)
    return fixed_addresses(text, path)


def keep_functions(text, names):
    """the file without the functions that are not in names (a definition starts in column 1 and ends with a } there)"""
    out, lines, i = [], text.split("\n"), 0
    while i < len(lines):
        m = re.match(r"(?:[a-zA-Z_][\w \*]*?[ \*])(\w+)\([^;]*\)\s*\{?$", lines[i])
        if m and (lines[i].endswith("{") or lines[i + 1:i + 2] == ["{"]):
            j = i
            while lines[j] != "}":
                j += 1
            if m[1] in names:
                out += lines[i:j + 1]
            i = j + 1
        else:
            out.append(lines[i])
            i += 1
    return "\n".join(out)


def plain_side(text):
    """a header of vector helpers without the PS2's assembly: only what counts where VU0_ASM is 0"""
    out, stack = [], []  # for each open #if: None = not about VU0_ASM, else whether its lines count
    for l in text.split("\n"):
        m = re.match(r"\s*#\s*(if|ifdef|ifndef|else|elif|endif)\b(.*)", l)
        about = False
        if m and m[1] in ("if", "ifdef", "ifndef"):
            what = re.match(r"\s*(!?)\s*VU0_ASM\s*(?:/\*.*)?$", m[2]) if m[1] == "if" else None
            stack.append(bool(what[1]) if what else None)
            about = bool(what)
        elif m:
            about = stack[-1] is not None
            if m[1] == "else" and about:
                stack[-1] = not stack[-1]
            elif m[1] == "endif":
                stack.pop()
        if not about and False not in stack:
            out.append(l)
    return "\n".join(out)


MACRO = r"^#define %s\b(?:[^\n]*\\\n)*[^\n]*"
FUNCTION = r"^(?:static inline|VU0M_FAST)\b[^;{}#]*?\b%s\([^;{}]*\)\s*\{(?:[^\n]*\}[ \t]*$|.*?^\}[ \t]*$)"
OWN = re.compile(r"^(?:#include[^\n]*|#define (?P<macro>\w+)(?P<args>\([^)]*\))?(?:[^\n]*\\\n)*[^\n]*|(?:static inline|VU0M_FAST)\b[^;{}#]*?\b(?P<name>\w+)"
                 r"\((?P<params>[^;{}]*?)\)\s*\{(?:[^\n]*\}[ \t]*$|.*?^\}[ \t]*$))", re.M | re.S)


def own_definitions(text, own, rel):
    """each function and macro of own in the place of the one with its name; one with a comment "new" before it goes before the next of them"""
    text, new, pos = plain_side(text), "", 0
    for m in OWN.finditer(own):
        between = re.sub(r"\s+", " ", own[pos:m.start()]).strip()
        pos = m.end()
        fresh = re.match(r"/\* new\b", between[between.rfind("/*"):]) if between else None
        if not re.fullmatch(r"(?:/\*.*?\*/ ?)*", between):
            sys.exit("game/vfpu/%s: not understood: %s" % (rel, between))
        if fresh:
            new += m[0] + "\n\n"
            continue
        name = m["macro"] or m["name"]
        there = list(re.finditer(MACRO % name, text, re.M)) + list(re.finditer(FUNCTION % name, text, re.M | re.S))
        if len(there) != 1:
            sys.exit("game/vfpu/%s: %s is there %d times" % (rel, name, len(there)))
        old = there[0]
        count = lambda t: len([x for x in re.sub(r"\bvoid$", "", t.strip()).split(",") if x.strip()])
        if m["name"]:
            have = re.search(r"\b%s(\([^;{}]*?\))\s*\{" % name, old[0])
            if not have or count(have[1][1:-1]) != count(m["params"]):
                sys.exit("game/vfpu/%s: %s has other parameters" % (rel, name))
        elif "(" in old[0][:len("#define ") + len(name) + 1] and count(re.match(r"#define \w+\(([^)]*)\)", old[0])[1]) != count((m["args"] or "()")[1:-1]):
            sys.exit("game/vfpu/%s: %s has other parameters" % (rel, name))
        text = text[:old.start()] + new + m[0] + text[old.end():]
        new = ""
    if new:
        end = text.rindex("#endif")
        text = text[:end] + new + text[end:]
    if re.sub(r"\s", "", re.sub(r"/\*.*?\*/", "", own[pos:], flags=re.S)):
        sys.exit("game/vfpu/%s: not understood: %s" % (rel, own[pos:]))
    return text


def write(path, text):
    try:
        with open(path, encoding="utf-8", errors="surrogateescape", newline="") as f:
            if f.read() == text:
                return 0
    except FileNotFoundError:
        os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", errors="surrogateescape", newline="") as f:
        f.write(text)
    return 1


def main():
    src, stage = sys.argv[1], sys.argv[2]
    want = [l.strip() for l in open(os.path.join(HERE, "decomp.rev")) if l.strip() and not l.startswith("#")][0]
    known = os.path.join(src, "REVISION")  # a copy without .git, from tools/source_zip.py
    have = open(known).read().strip() if os.path.exists(known) else subprocess.run(["git", "-c", "safe.directory=*", "-C", src, "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
    if have != want:
        sys.exit("decomp checkout is at %s, decomp.rev wants %s (review the changes, then set decomp.rev)" % (have or "?", want))
    sys.path.insert(0, os.path.join(HERE, "game"))
    sys.dont_write_bytecode = True
    import ast, patches
    keys = [k.value for d in ast.walk(ast.parse(open(patches.__file__, encoding="utf-8").read())) if isinstance(d, ast.Dict) for k in d.keys if isinstance(k, ast.Constant)
            and str(k.value).startswith(("src/", "overlays/", "include/"))]
    for k in set(keys):
        if keys.count(k) > sum(isinstance(v, dict) and k in v for v in vars(patches).values()):
            sys.exit("game/patches.py: %s stands there twice, the first one would be lost" % k)
    todo = {p: list(l) for p, l in patches.PATCHES.items()}
    changed = total = 0
    staged, ported, vfpu = set(), set(), os.path.join(HERE, "game", "vfpu")
    if sys.argv[3:] == ["plain"]:  # for tests/vu0_test.c
        vfpu = os.path.join(stage, "none")
    for base in ("src/game", "src/sdk", "include", "overlays"):
        for d, _, files in os.walk(os.path.join(src, base)):
            for f in files:
                if not f.endswith((".c", ".h", ".inc")):
                    continue
                full = os.path.join(d, f)
                rel = os.path.relpath(full, src).replace("\\", "/")
                if base == "src/sdk" and f.endswith(".c") and rel not in SDK_KEEP or rel in OTHER_DISCS:
                    continue
                own = os.path.join(HERE, "game", rel)
                staged.add(rel)
                if os.path.exists(own):
                    text = open(own, encoding="utf-8").read()
                else:
                    text = open(full, encoding="utf-8", errors="surrogateescape").read()  # any line ending
                    if rel in SDK_KEEP:
                        text = keep_functions(text, SDK_KEEP[rel])
                    text = transform(text, rel)
                    for old, new in todo.pop(rel, []):
                        if text.count(old) == 0:
                            sys.exit("%s: patch does not match any more:\n%s" % (rel, old))
                        text = text.replace(old, new)
                    if os.path.exists(os.path.join(vfpu, rel)):
                        text = own_definitions(text, open(os.path.join(vfpu, rel), encoding="utf-8").read(), rel)
                        ported.add(rel)
                total += 1
                changed += write(os.path.join(stage, rel), text)
    for d, _, files in os.walk(vfpu):
        for f in files:
            if os.path.relpath(os.path.join(d, f), vfpu).replace("\\", "/") not in ported:
                sys.exit("game/vfpu: %s is for no file of the decomp" % f)
    for d, folders, files in os.walk(os.path.join(HERE, "game")):  # the port's additional files
        folders[:] = [x for x in folders if x != "vfpu"]
        for f in files:
            rel = os.path.relpath(os.path.join(d, f), os.path.join(HERE, "game")).replace("\\", "/")
            if f.endswith((".c", ".h")) and rel not in staged:
                staged.add(rel)
                changed += write(os.path.join(stage, rel), open(os.path.join(d, f), encoding="utf-8").read())
                total += 1
    for base in ("src", "include", "overlays"):  # what an earlier revision had: the build takes every file that lies here
        for d, _, files in os.walk(os.path.join(stage, base)):
            for f in files:
                if os.path.relpath(os.path.join(d, f), stage).replace("\\", "/") not in staged:
                    os.remove(os.path.join(d, f))
    if todo:
        sys.exit("patches for missing files: %s" % ", ".join(todo))
    print("staged %d files, %d changed" % (total, changed))


main()
