/* The system's exception handler for everything that it does not handle itself. It arrives here with the original v0 and v1 in the control
 * registers 4 and 5; the first two words are the system's own. Interrupts are off. */
	.set noreorder
	.set noat
	.text
	.globl crash_handler
	.ent crash_handler
crash_handler:
	nop
	nop
	lui	$2, %hi(crash_regs)
	addiu	$2, $2, %lo(crash_regs)
	sw	$0, 0($2)
	sw	$1, 4($2)
	cfc0	$1, $4
	sw	$1, 8($2)
	cfc0	$1, $5
	sw	$1, 12($2)
	.irp n, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31
	sw	$\n, 4*\n($2)
	.endr
	mflo	$4
	sw	$4, 128($2)
	mfhi	$4
	sw	$4, 132($2)
	mfc0	$16, $12	/* Status */
	sw	$16, 136($2)
	mfc0	$4, $8		/* BadVAddr */
	sw	$4, 140($2)
	mfc0	$4, $13		/* Cause */
	sw	$4, 144($2)
	mfc0	$4, $14		/* EPC */
	sw	$4, 148($2)
	lui	$17, 0x2000	/* the thread uses the FPU */
	and	$17, $17, $16
	beqz	$17, 1f
	move	$16, $2
	.irp n, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31
	swc1	$f\n, 152+4*\n($2)
	.endr
	cfc1	$4, $31
	sw	$4, 280($2)
1:	lui	$29, %hi(crash_stack + 2032)
	addiu	$29, $29, %lo(crash_stack + 2032)
	jal	crash_decide
	move	$4, $16
	beqz	$17, 2f
	nop
	.irp n, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31
	lwc1	$f\n, 152+4*\n($16)
	.endr
	lw	$4, 280($16)
	ctc1	$4, $31
2:	move	$2, $16
	lw	$4, 128($2)
	mtlo	$4
	lw	$4, 132($2)
	mthi	$4
	lw	$4, 136($2)
	mtc0	$4, $12
	nop
	nop
	lw	$4, 148($2)
	mtc0	$4, $14
	nop
	nop
	lw	$1, 4($2)
	.irp n, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31
	lw	$\n, 4*\n($2)
	.endr
	lw	$2, 8($2)
	sync
	eret
	nop
	nop
	.end crash_handler
	.bss
	.balign	64
	.globl	crash_regs
crash_regs:	.space	320
crash_stack:	.space	2048
