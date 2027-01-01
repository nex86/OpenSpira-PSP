/* A function of a part that is not in memory is called (tools/lazy.py): $25 = the part's entry in lazy[], $24 = the place of the function's address at the part's
 * beginning. The part is loaded (parts.c), and the call goes on with what it was given. */
.set noreorder
.set noat
.text
.globl lazy_first
.ent lazy_first
lazy_first:
 addiu $sp, $sp, -96
 sw $31, 0($sp)
 sw $24, 4($sp)
 sw $4, 8($sp)
 sw $5, 12($sp)
 sw $6, 16($sp)
 sw $7, 20($sp)
 sw $8, 24($sp)
 sw $9, 28($sp)
 sw $10, 32($sp)
 sw $11, 36($sp)
 swc1 $f12, 40($sp)
 swc1 $f13, 44($sp)
 swc1 $f14, 48($sp)
 swc1 $f15, 52($sp)
 swc1 $f16, 56($sp)
 swc1 $f17, 60($sp)
 swc1 $f18, 64($sp)
 swc1 $f19, 68($sp)
 jal lazy_load
 move $4, $25
 lw $24, 4($sp)
 addu $24, $2, $24
 lw $25, 0($24)
 lw $31, 0($sp)
 lw $4, 8($sp)
 lw $5, 12($sp)
 lw $6, 16($sp)
 lw $7, 20($sp)
 lw $8, 24($sp)
 lw $9, 28($sp)
 lw $10, 32($sp)
 lw $11, 36($sp)
 lwc1 $f12, 40($sp)
 lwc1 $f13, 44($sp)
 lwc1 $f14, 48($sp)
 lwc1 $f15, 52($sp)
 lwc1 $f16, 56($sp)
 lwc1 $f17, 60($sp)
 lwc1 $f18, 64($sp)
 lwc1 $f19, 68($sp)
 jr $25
 addiu $sp, $sp, 96
.end lazy_first
