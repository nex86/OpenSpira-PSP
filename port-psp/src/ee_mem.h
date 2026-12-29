/* The PS2 program's memory in this process (see tools/gen_ee_data.py). */
#pragma once
#include "ee_layout.h" /* EE_LO, EE_HI; DATA_LO, DATA_HI: the program's initialized data */

struct EeFuncRef { unsigned int at, value; void *host; };
extern const struct EeFuncRef ee_func_refs[];
extern const int ee_func_ref_count;
extern const unsigned int ee_data_refs[];
extern const int ee_data_ref_count;
#define ee_spr ((unsigned char *)0x00010000) /* the scratchpad: the PSP has such a memory too, as large and as fast */
extern unsigned char ee_mem[]; /* EE_LO..EE_HI */
