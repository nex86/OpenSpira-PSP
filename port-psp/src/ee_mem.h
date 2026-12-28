/* The PS2 program's memory in this process (see tools/gen_ee_data.py). */
#pragma once
#define EE_LO 0x00300000u
#define EE_HI 0x02000000u

struct EeFuncRef { unsigned int at, value; void *host; };
extern const struct EeFuncRef ee_func_refs[];
extern const int ee_func_ref_count;
extern const unsigned int ee_data_refs[];
extern const int ee_data_ref_count;
#define ee_spr ((unsigned char *)0x00010000) /* the scratchpad: the PSP has such a memory too, as large and as fast */
extern unsigned char ee_mem[]; /* EE_LO..EE_HI */
