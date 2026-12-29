// First code of the Media Engine after a reset, copied to 0xbfc00000 (uncached shared SRAM).
// Position independent: opens the buses and the memory for the ME, prepares caches and status register,
// then jumps to entry(arg). Every step leaves its number in the stage word, so that a failed start can be located.
    .set noreorder
    .set noat
    .text
    .global me_stub
    .global me_stub_args
    .global me_stub_end
me_stub:
    b     start
    nop
me_stub_args:                   // offset 8, filled in by ffxMeStart
    .word 0, 0, 0, 0            // entry, arg, stack top, variant
    .word 0                     // offset 24: stage
start:
    lui   $8, 0xbfc0
    li    $9, 1
    sw    $9, 24($8)            // stage 1: the ME is running
    // The ME has its own view of these registers: without the bus clock it cannot reach the main memory,
    // and after a reset it only sees the first 16 MB
    lui   $9, 0xbc10
    lw    $10, 0x50($9)
    ori   $10, $10, 0x0f
    sw    $10, 0x50($9)
    lw    $10, 0x40($9)
    srl   $10, $10, 2
    sll   $10, $10, 2
    ori   $10, $10, 2           // 64 MB
    sw    $10, 0x40($9)
    sync
    li    $9, 2
    sw    $9, 24($8)            // stage 2: buses on
    lui   $9, 0xbc00            // memory protection: allow everything
    li    $10, -1
    li    $11, 12
1:  sw    $10, 0($9)
    addiu $11, $11, -1
    bne   $11, $0, 1b
    addiu $9, $9, 4
    sync
    lw    $9, 20($8)
    bne   $9, $0, tags
    li    $9, 8192
    // variant 0: write back and forget what the firmware's ME program left in the caches. Never after a standby: the caches had no power then,
    // their tags are whatever they came up with, and such lines would be written anywhere into the main memory
2:  addiu $9, $9, -64
    cache 0x14, 0($9)           // D-cache index write back + invalidate, both ways
    cache 0x14, 0($9)
    cache 0x04, 0($9)           // I-cache index invalidate, both ways
    bne   $9, $0, 2b
    cache 0x04, 0($9)
    b     cached
    nop
tags:                           // variant 1: clear the cache tags, as the firmware does for its own program
    mtc0  $0, $28               // TagLo: one way
    mtc0  $0, $29               // TagHi: the other one
    mfc0  $10, $16              // Config: the caches' sizes
    li    $11, 2048
    ext   $9, $10, 9, 3
    sllv  $9, $11, $9
3:  addiu $9, $9, -64
    bne   $9, $0, 3b
    cache 0x01, 0($9)           // I-cache index store tag
    ext   $9, $10, 6, 3
    sllv  $9, $11, $9
4:  addiu $9, $9, -64
    bne   $9, $0, 4b
    cache 0x11, 0($9)           // D-cache index store tag
cached:
    sync
    li    $9, 3
    sw    $9, 24($8)            // stage 3: caches clean
    mtc0  $0, $13               // Cause
    lui   $9, 0x3000            // kernel mode, interrupts off, FPU on
    mtc0  $9, $12
    sync
    nop
    nop
    li    $9, 4
    sw    $9, 24($8)            // stage 4: status set
    lw    $25, 8($8)
    lw    $4, 12($8)
    lw    $29, 16($8)
    lui   $9, 0x4000
    or    $9, $9, $4
    lw    $9, 0($9)             // main memory, uncached
    sync
    li    $9, 5
    sw    $9, 24($8)            // stage 5: main memory answers
    addiu $29, $29, -32
    jr    $25
    move  $31, $0
    .align 2
me_stub_end:
