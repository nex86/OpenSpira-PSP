/* The PS2 program's memory in this process (see tools/gen_ee_data.py). */
#pragma once
#include "ee_layout.h" /* EE_LO, EE_GAP, EE_TOP, EE_HI; DATA_LO, DATA_HI: the program's initialized data */

struct EeFuncRef { unsigned int at, value; void *host; };
extern const struct EeFuncRef ee_func_refs[];
extern const int ee_func_ref_count;
extern const unsigned int ee_data_refs[];
extern const int ee_data_ref_count;
#define ee_spr ((unsigned char *)0x00010000) /* the scratchpad: the PSP has such a memory too, as large and as fast */
/* EE_LO..EE_GAP, the program's variables, and behind them EE_TOP..EE_HI, the fixed work areas for battle effects, menus and movies. What the PS2 has
 * between them is elsewhere or not there: the heap (0xA00000), and memory for texts and the world map in the menus (0x800000). */
extern unsigned char ee_mem[];
#define EE_SIZE (EE_GAP - EE_LO + EE_HI - EE_TOP)
extern unsigned char *ee_heap, *ee_heapEnd, *ee_work;
extern unsigned int ee_workSize;
extern int ee_heapKb;                   /* the debug line "heapsize": another size */
void ee_memory(void);                   /* takes them, before the renderer takes the rest */
unsigned int ee_ps2(unsigned int p);    /* the PS2's address of what is there; 0xFFFFFFFF = it has none */
unsigned int ee_host(unsigned int a);   /* the way back; 0 = nothing is there */
