/* Loops of one or a few instructions each. Every one is a function (int rounds) that does its body 32 times a round; r8..r15 and all VFPU registers are free
 * for it, $4 is the counter, $5 a 16 KB buffer that lies in the cache, $6 a second one behind it. */
#define FREE "$8", "$9", "$10", "$11", "$12", "$13", "$14", "$15", "hi", "lo", "$f0", "$f1", "$f2", "$f3", "$f4", "$f5", "$f6", "$f7", "$f8", "$f9", "$fcc0", "memory"
#define LOOP(name, before, body) \
    static void name(int n) \
    { \
        register int count __asm__("$4") = n; \
        register void *a __asm__("$5") = s_near; \
        register void *b __asm__("$6") = s_near + 4096; \
        __asm__ volatile(".set push\n.set noreorder\n.set noat\n" before "\n.p2align 6\n1:\n.rept 32\n" body "\n.endr\naddiu $4,$4,-1\nbnez $4,1b\nnop\n.set pop" \
                         : "+r"(count) : "r"(a), "r"(b) : FREE); \
    }

/* the integer unit */
LOOP(c_nop, "", "nop")
LOOP(c_add, "", "addu $8,$9,$10")
LOOP(c_add_chain, "", "addu $8,$8,$9")
LOOP(c_shift_chain, "li $8,1", "sll $8,$8,1")
LOOP(c_mult, "li $8,1234\nli $9,77", "mult $8,$9\nmflo $10")
LOOP(c_mult_gap4, "li $8,1234\nli $9,77", "mult $8,$9\nnop\nnop\nnop\nnop\nmflo $10")
LOOP(c_madd, "li $8,1234\nli $9,77", "madd $8,$9")
LOOP(c_div_small, "li $8,100\nli $9,7", "div $0,$8,$9\nmflo $10")
LOOP(c_div_large, "li $8,0x7fffffff\nli $9,7", "div $0,$8,$9\nmflo $10")
LOOP(c_ins, "li $8,1234\nli $9,77", "ins $8,$9,4,8\next $10,$8,3,7")
LOOP(c_seb, "li $8,1234", "seb $8,$8\nseh $9,$8\nclz $10,$9")
LOOP(c_movn, "li $8,1234", "movn $9,$8,$8\nslt $10,$8,$9\nmax $11,$9,$10")

/* loads and stores that hit the cache */
LOOP(m_lw, "", "lw $8,0($5)")
LOOP(m_lw2, "", "lw $8,0($5)\nlw $9,64($5)")
LOOP(m_lw_use, "", "lw $8,0($5)\naddu $9,$8,$8")
LOOP(m_lw_gap1, "", "lw $8,0($5)\nnop\naddu $9,$8,$8")
LOOP(m_lw_gap2, "", "lw $8,0($5)\nnop\nnop\naddu $9,$8,$8")
LOOP(m_lb_use, "", "lbu $8,1($5)\naddu $9,$8,$8")
LOOP(m_lw_chain, "sw $5,0($5)\nmove $8,$5", "lw $8,0($8)")
LOOP(m_sw, "", "sw $8,0($5)")
LOOP(m_sw_line, "", "sw $8,0($5)\nsw $8,4($5)\nsw $8,8($5)\nsw $8,12($5)")
LOOP(m_sw_1, "", "sw $8,0($5)\nnop")
LOOP(m_sw_2, "", "sw $8,0($5)\nnop\nnop")
LOOP(m_sw_3, "", "sw $8,0($5)\nnop\nnop\nnop")
LOOP(m_lw_sw, "", "lw $8,0($5)\nsw $9,0($6)")
LOOP(m_lw_sw_same, "", "lw $8,0($5)\nsw $8,0($6)")
LOOP(m_sw_lw, "", "sw $9,0($6)\nnop\nlw $8,0($5)\nnop")
LOOP(m_sh, "", "sh $8,0($5)\nsb $8,64($5)")
LOOP(m_lwl, "", "lwl $8,3($5)\nlwr $8,0($5)")
LOOP(m_pref_dirty, "", "cache 0x18,0($6)")

/* jumps */
LOOP(j_taken, "", "b 2f\nnop\n2:")
LOOP(j_taken_over, "", "b 2f\nnop\nnop\nnop\n2:")
LOOP(j_not, "", "bne $0,$0,2f\nnop\n2:")
LOOP(j_likely, "", "bnel $0,$0,2f\nnop\n2:")
LOOP(j_jump, "", "la $8,2f\njr $8\nnop\n2:")
LOOP(j_load_branch, "", "lw $8,0($5)\nbeq $8,$0,2f\nnop\n2:")
LOOP(j_slt_branch, "", "slt $8,$5,$6\nbeq $8,$0,2f\nnop\n2:")

/* the FPU */
LOOP(f_add, "", "add.s $f0,$f1,$f2")
LOOP(f_add_chain, "mtc1 $0,$f0\nmtc1 $0,$f1", "add.s $f0,$f0,$f1")
LOOP(f_mul_chain, "mtc1 $0,$f0\nmtc1 $0,$f1", "mul.s $f0,$f0,$f1")
LOOP(f_mul_add, "mtc1 $0,$f0\nmtc1 $0,$f1\nmtc1 $0,$f2", "mul.s $f3,$f0,$f1\nadd.s $f4,$f3,$f2")
LOOP(f_div, "li $8,0x40400000\nmtc1 $8,$f0\nmtc1 $8,$f1", "div.s $f2,$f0,$f1")
LOOP(f_div_int, "li $8,0x40400000\nmtc1 $8,$f0\nmtc1 $8,$f1", "div.s $f2,$f0,$f1\n.rept 24\nnop\n.endr")
LOOP(f_sqrt, "li $8,0x40400000\nmtc1 $8,$f0", "sqrt.s $f2,$f0")
LOOP(f_cvt_chain, "mtc1 $0,$f0", "cvt.s.w $f0,$f0\ntrunc.w.s $f0,$f0")
LOOP(f_mov, "", "mov.s $f0,$f1\nneg.s $f2,$f3")
LOOP(f_cmp, "mtc1 $0,$f0\nmtc1 $0,$f1", "c.lt.s $f0,$f1\nbc1t 2f\nnop\n2:")
LOOP(f_lwc1_add, "sw $0,0($5)", "lwc1 $f0,0($5)\nadd.s $f1,$f0,$f0")
LOOP(f_lwc1, "sw $0,0($5)", "lwc1 $f0,0($5)")
LOOP(f_swc1, "", "swc1 $f0,0($5)")
LOOP(f_mtc1_add, "", "mtc1 $0,$f0\nadd.s $f1,$f0,$f0")
LOOP(f_mfc1_use, "mtc1 $0,$f0", "mfc1 $8,$f0\naddu $9,$8,$8")
LOOP(f_add_mfc1, "mtc1 $0,$f0", "add.s $f1,$f0,$f0\nmfc1 $8,$f1\naddu $9,$8,$8")
LOOP(f_add_swc1, "mtc1 $0,$f0", "add.s $f1,$f0,$f0\nswc1 $f1,0($5)")

/* the VFPU: without the first four each has its result used by the next one ("chain") or not */
LOOP(v_add, "vzero.q C100\nvzero.q C110", "vadd.q C000,C100,C110")
LOOP(v_add_chain, "vzero.q C000\nvzero.q C110", "vadd.q C000,C000,C110")
LOOP(v_add_s_chain, "vzero.q C000\nvzero.q C110", "vadd.s S000,S000,S110")
LOOP(v_mul_add, "vzero.q C000\nvzero.q C110", "vmul.q C010,C000,C110\nvadd.q C020,C010,C000")
LOOP(v_scl, "vzero.q C000\nvzero.q C110", "vscl.q C010,C000,S110")
LOOP(v_dot, "vzero.q C000\nvzero.q C110", "vdot.q S010,C000,C110")
LOOP(v_dot_use, "vzero.q C000\nvzero.q C110", "vdot.q S010,C000,C110\nvscl.q C100,C000,S010")
LOOP(v_hdp, "vzero.q C000\nvzero.q C110", "vhdp.q S010,C000,C110")
LOOP(v_fad, "vzero.q C000", "vfad.q S010,C000")
LOOP(v_mov, "vzero.q C000", "vmov.q C010,C000")
LOOP(v_mov_chain, "vzero.q C000", "vmov.q C010,C000\nvmov.q C000,C010")
LOOP(v_tfm4, "vmidt.q M100\nvzero.q C000", "vtfm4.q C010,E100,C000")
LOOP(v_tfm4_chain, "vmidt.q M100\nvzero.q C000", "vtfm4.q C010,E100,C000\nvtfm4.q C000,E100,C010")
LOOP(v_tfm3, "vmidt.q M100\nvzero.q C000", "vtfm3.t C010,M100,C000")
LOOP(v_mmul, "vmidt.q M100\nvmidt.q M200", "vmmul.q M300,M100,M200")
LOOP(v_mmul_chain, "vmidt.q M100\nvmidt.q M200\nvmidt.q M300", "vmmul.q M400,M100,M300\nvmmul.q M300,M200,M400")
LOOP(v_mmul3, "vmidt.q M100\nvmidt.q M200", "vmmul.t M300,M100,M200")
LOOP(v_mmov, "vmidt.q M100", "vmmov.q M300,M100")
LOOP(v_mscl, "vmidt.q M100", "vmscl.q M300,M100,S100")
LOOP(v_crsp, "vzero.q C000\nvone.q C010", "vcrsp.t C100,C000,C010")
LOOP(v_crsp_chain, "vzero.q C000\nvone.q C010", "vcrsp.t C020,C000,C010\nvcrsp.t C000,C020,C010")
LOOP(v_qmul, "vzero.q C000\nvone.q C010", "vqmul.q C100,C000,C010")
LOOP(v_rcp, "vone.q C000", "vrcp.s S010,S000")
LOOP(v_rcp_chain, "vone.q C000", "vrcp.s S000,S000")
LOOP(v_rcp_q, "vone.q C000", "vrcp.q C010,C000")
LOOP(v_rsq, "vone.q C000", "vrsq.s S010,S000")
LOOP(v_sqrt, "vone.q C000", "vsqrt.s S010,S000")
LOOP(v_div, "vone.q C000", "vdiv.s S010,S000,S001")
LOOP(v_div_chain, "vone.q C000", "vdiv.s S000,S000,S001")
LOOP(v_div_q, "vone.q C000\nvone.q C010", "vdiv.q C020,C000,C010")
LOOP(v_sin, "vone.q C000", "vsin.s S010,S000")
LOOP(v_rot, "vone.q C000", "vrot.p C010,S000,[c,s]")
LOOP(v_i2f, "vzero.q C000", "vi2f.q C010,C000,0")
LOOP(v_f2iz_chain, "vzero.q C000", "vf2iz.q C010,C000,0\nvi2f.q C000,C010,0")
LOOP(v_i2uc, "vzero.q C000", "vi2uc.q S010,C000")
LOOP(v_uc2i, "vzero.q C000", "vuc2ifs.s C010,S000")
LOOP(v_i2s, "vzero.q C000", "vi2s.q C010,C000")
LOOP(v_s2i, "vzero.q C000", "vs2i.p C010,C000")
LOOP(v_min, "vzero.q C000", "vmin.q C010,C000,C000\nvmax.q C020,C000,C000")
LOOP(v_cmp_cmov, "vzero.q C000", "vcmp.q LT,C000,C000\nvcmovt.q C010,C000,6")
LOOP(v_cmp_branch, "vzero.q C000", "vcmp.q LT,C000,C000\nbvt 4,2f\nnop\n2:")
LOOP(v_prefix, "vzero.q C000", "vadd.q C010,C000[x,x,y,y],C000[-x,-y,z,w]")
LOOP(v_zero, "", "vzero.q C000\nvone.q C010\nvidt.q C020")
LOOP(v_mtv, "", "mtv $8,S000")
LOOP(v_mtv_use, "vzero.q C010", "mtv $0,S000\nvadd.q C020,C000,C010")
LOOP(v_mfv, "vzero.q C000", "mfv $8,S000")
LOOP(v_mfv_use, "vzero.q C000", "mfv $8,S000\naddu $9,$8,$8")
LOOP(v_dot_mfv, "vzero.q C000", "vdot.q S010,C000,C000\nmfv $8,S010\naddu $9,$8,$8")
LOOP(v_mfvc, "", "mfvc $8,$131\naddu $9,$8,$8")
LOOP(v_lv, "", "lv.q C000,0($5)")
LOOP(v_lv_s, "", "lv.s S000,0($5)")
LOOP(v_lv_use, "sw $0,0($5)\nsw $0,4($5)\nsw $0,8($5)\nsw $0,12($5)", "lv.q C000,0($5)\nvadd.q C010,C000,C000")
LOOP(v_sv, "vzero.q C000", "sv.q C000,0($5)")
LOOP(v_sv_line, "vzero.q C000", "sv.q C000,0($5)\nsv.q C000,16($5)\nsv.q C000,32($5)\nsv.q C000,48($5)")
LOOP(v_sv_s, "vzero.q C000", "sv.s S000,0($5)")
LOOP(v_sv_gap6, "vzero.q C000", "sv.q C000,0($5)\nnop\nnop\nnop\nnop\nnop\nnop")
LOOP(v_lv_sv, "", "lv.q C000,0($5)\nsv.q C000,0($6)")
LOOP(v_add_sv, "vzero.q C000", "vadd.q C010,C000,C000\nsv.q C010,0($5)")
LOOP(v_ulv, "", "ulv.q C000,4($5)")
LOOP(v_usv, "vzero.q C000", "usv.q C000,4($5)")
LOOP(v_sv_lw, "vzero.q C000", "sv.q C000,0($5)\nlw $8,64($5)")
LOOP(v_int, "vzero.q C000\nvzero.q C010", "vadd.q C020,C000,C010\naddu $8,$9,$10")
LOOP(v_fpu, "vzero.q C000\nvzero.q C010\nmtc1 $0,$f0", "vadd.q C020,C000,C010\nadd.s $f1,$f0,$f0")
LOOP(v_skin, "vmidt.q M100\nvone.q C000\nsw $0,0($5)", /* like the drawing of figures: load, transform, scale, store */
     "lv.q C000,0($5)\nvtfm4.q C010,E100,C000\nvrcp.s S013,S013\nvscl.t C010,C010,S013\nvf2iz.q C020,C010,0\nsv.q C020,0($6)")

#define ONE(name) { #name, name }
static const struct { const char *name; void (*run)(int); } cpu_loops[] = {
    ONE(c_nop), ONE(c_add), ONE(c_add_chain), ONE(c_shift_chain), ONE(c_mult), ONE(c_mult_gap4), ONE(c_madd), ONE(c_div_small), ONE(c_div_large), ONE(c_ins), ONE(c_seb), ONE(c_movn),
    ONE(m_lw), ONE(m_lw2), ONE(m_lw_use), ONE(m_lw_gap1), ONE(m_lw_gap2), ONE(m_lb_use), ONE(m_lw_chain), ONE(m_sw), ONE(m_sw_line), ONE(m_sw_1), ONE(m_sw_2), ONE(m_sw_3), ONE(m_lw_sw),
    ONE(m_lw_sw_same), ONE(m_sw_lw), ONE(m_sh), ONE(m_lwl), ONE(m_pref_dirty),
    ONE(j_taken), ONE(j_taken_over), ONE(j_not), ONE(j_likely), ONE(j_jump), ONE(j_load_branch), ONE(j_slt_branch),
    ONE(f_add), ONE(f_add_chain), ONE(f_mul_chain), ONE(f_mul_add), ONE(f_div), ONE(f_div_int), ONE(f_sqrt), ONE(f_cvt_chain), ONE(f_mov), ONE(f_cmp), ONE(f_lwc1_add), ONE(f_lwc1), ONE(f_swc1),
    ONE(f_mtc1_add), ONE(f_mfc1_use), ONE(f_add_mfc1), ONE(f_add_swc1),
    ONE(v_add), ONE(v_add_chain), ONE(v_add_s_chain), ONE(v_mul_add), ONE(v_scl), ONE(v_dot), ONE(v_dot_use), ONE(v_hdp), ONE(v_fad), ONE(v_mov), ONE(v_mov_chain), ONE(v_tfm4), ONE(v_tfm4_chain),
    ONE(v_tfm3), ONE(v_mmul), ONE(v_mmul_chain), ONE(v_mmul3), ONE(v_mmov), ONE(v_mscl), ONE(v_crsp), ONE(v_crsp_chain), ONE(v_qmul), ONE(v_rcp), ONE(v_rcp_chain), ONE(v_rcp_q), ONE(v_rsq),
    ONE(v_sqrt), ONE(v_div), ONE(v_div_chain), ONE(v_div_q), ONE(v_sin), ONE(v_rot), ONE(v_i2f), ONE(v_f2iz_chain), ONE(v_i2uc), ONE(v_uc2i), ONE(v_i2s), ONE(v_s2i), ONE(v_min), ONE(v_cmp_cmov),
    ONE(v_cmp_branch), ONE(v_prefix), ONE(v_zero), ONE(v_mtv), ONE(v_mtv_use), ONE(v_mfv), ONE(v_mfv_use), ONE(v_dot_mfv), ONE(v_mfvc), ONE(v_lv), ONE(v_lv_s), ONE(v_lv_use), ONE(v_sv), ONE(v_sv_line),
    ONE(v_sv_s), ONE(v_sv_gap6), ONE(v_lv_sv), ONE(v_add_sv), ONE(v_ulv), ONE(v_usv), ONE(v_sv_lw), ONE(v_int), ONE(v_fpu), ONE(v_skin),
};
