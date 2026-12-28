# Assembly of the game's sources -> the PS2's float rules where the PSP's differ. The EE has no infinity and no NaN:
#   x / 0      is the largest number with the sign of x times that of 0 (0 / 0 too), so that 0 * (0 / 0) stays 0
#   sqrt(-x)   is sqrt(x)
# $at is free: gcc never uses it. An instruction in a delay slot moves before its branch (no branch-likely: -mno-branch-likely).
function divide(d, s, t) {
    n++
    print "\t.set\tpush\n\t.set\tnoat\n\t.set\tmacro\n\t.set\treorder"
    print "\tmfc1\t$1," t "\n\tsll\t$1,$1,1\n\tbne\t$1,$0,.Lps2fpu" n
    # s * 0 has the sign that is wanted, also for s = 0
    print "\tmul.s\t" d "," s "," t "\n\tmfc1\t$1," d "\n\tsrl\t$1,$1,31\n\tsll\t$1,$1,15\n\tori\t$1,$1,0x7f7f\n\tsll\t$1,$1,16\n\tmtc1\t$1," d
    print "\tb\t.Lps2fpue" n "\n.Lps2fpu" n ":\n\tdiv.s\t" d "," s "," t "\n.Lps2fpue" n ":\n\t.set\tpop"
}
function fixed(line,   a) {
    split(line, a, /[ \t,]+/) # a[1] is empty: the line starts with a tab
    if (a[2] == "div.s")
        divide(a[3], a[4], a[5])
    else
        print "\tabs.s\t" a[3] "," a[4] "\n\tsqrt.s\t" a[3] "," a[3]
}
/^\t\.set\tnoreorder/ { slots = 1 }
/^\t\.set\treorder/ { slots = 0 }
{
    special = $1 == "div.s" || $1 == "sqrt.s"
    if (held != "") {
        if (special) {
            fixed($0)
            print held "\n\tnop"
            held = ""
            next
        }
        print held
        held = ""
    }
    if (slots && $1 ~ /^(b[a-z0-9]*|j|jr|jal|jalr)$/ && $1 != "break" && $1 !~ /^bit/) {
        held = $0
        next
    }
    if (special)
        fixed($0)
    else
        print
}
END { if (held != "") print held }
