/* Only with "make CALL_TRACE=1", for tools/code_order.py: every function of the game's thread notes when it is entered, for some steps
 * of the game, and the lists go to calls.bin in the program's folder. For the emulator: writing takes longer than the step, and it needs 3 MB. */
#ifdef CALL_TRACE
#include "gfx.h"
#include "host.h"
#include <pspkernel.h>
#include <stdint.h>
#include <stdio.h>

#define ENTRIES 262144
#define FIRST 240 /* step */
#define EVERY 16
#define STEPS 32
#define PLAIN __attribute__((no_instrument_function))

/* where the function is (behind its call of _mcount), where it goes back to, its stack */
uint32_t *call_trace_at, *call_trace_end, call_trace_low, call_trace_high;
static uint32_t *s_list;

PLAIN static void __attribute__((constructor)) reserve(void) /* later the textures have all memory */
{
    SceUID id = sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, "calls", PSP_SMEM_High, ENTRIES * 12, NULL);

    s_list = id < 0 ? 0 : sceKernelGetBlockHeadAddr(id);
}

/* gcc -pg: at the start of each function, $1 = where that goes back to, two words more on the stack. Free here: v0, v1, t8, t9 */
__asm__(".text\n.set push\n.set noreorder\n.set noat\n.globl _mcount\n_mcount:\n"
        "lui $24, %hi(call_trace_at)\n lw $25, %lo(call_trace_at)($24)\n beq $25, $0, 1f\n lui $2, %hi(call_trace_low)\n lw $2, %lo(call_trace_low)($2)\n"
        "sltu $2, $sp, $2\n bne $2, $0, 1f\n lui $2, %hi(call_trace_high)\n lw $2, %lo(call_trace_high)($2)\n sltu $2, $sp, $2\n beq $2, $0, 1f\n"
        "lui $2, %hi(call_trace_end)\n lw $2, %lo(call_trace_end)($2)\n beq $25, $2, 1f\n nop\n"
        "sw $31, 0($25)\n sw $1, 4($25)\n sw $sp, 8($25)\n addiu $25, $25, 12\n sw $25, %lo(call_trace_at)($24)\n"
        "1: move $25, $31\n move $31, $1\n jr $25\n addiu $sp, $sp, 8\n.set pop\n");

PLAIN void call_trace_step(void) /* at the end of each step, in the game's thread */
{
    static int count;
    static char path[280];
    SceKernelThreadInfo info = { .size = sizeof info };

    if (call_trace_at) {
        uint32_t head[4] = { 0x4C4C4143, gfx_stats.frames - 1, (call_trace_at - s_list) / 3, (uint32_t)debug_frame };
        int file;

        call_trace_at = 0;
        file = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
        sceIoWrite(file, head, sizeof head);
        sceIoWrite(file, s_list, head[2] * 12);
        sceIoClose(file);
        host_log("calls of step %d: %u%s\n", (int)head[1], (unsigned)head[2], head[2] == ENTRIES ? ", the list was full" : "");
        count++;
    }
    if (!s_list || count == STEPS || gfx_stats.frames < FIRST || gfx_stats.frames % EVERY) {
        return;
    }
    if (!path[0]) {
        snprintf(path, sizeof path, "%scalls.bin", host_dir());
        sceIoRemove(path);
    }
    sceKernelReferThreadStatus(sceKernelGetThreadId(), &info);
    call_trace_end = s_list + ENTRIES * 3;
    call_trace_low = (uint32_t)info.stack;
    call_trace_high = (uint32_t)info.stack + info.stackSize;
    call_trace_at = s_list;
}
#endif
