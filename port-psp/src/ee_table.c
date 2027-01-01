/* The addresses in the PS2 program's data (gen/ee_relocs.c): needed once, when the game starts (ee_load), and not in memory otherwise (parts.h). */
#include "ee_mem.h"
#include "parts.h"

PART TablePart table_part = { ee_func_refs, &ee_func_ref_count, ee_data_refs, &ee_data_ref_count };
