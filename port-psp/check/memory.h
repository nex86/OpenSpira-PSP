/* what MEMORY.PRX finds out, for PSP memory check and the check of the memory at each start (src/memory_check.c) */
#pragma once
#include <stdint.h>

#define MEMORY_MODULES 160
#define MEMORY_PARTITIONS 13

typedef struct {
    int wish;        /* before the start: 1 = the chips' versions, too */
    uint32_t tachyon, baryon, pommel; /* main processor, system controller, power; 0 = unknown */
    int done, count; /* done: 1, or what is missing: -1 custom firmware, -2 the list of modules, -3 the partitions */
    struct {
        char name[28];
        uint32_t attribute, text, size;
    } module[MEMORY_MODULES];
    struct {
        int result;
        uint32_t start, size, attribute, free, largest;
    } partition[MEMORY_PARTITIONS]; /* by number, 0 is none */
} MemoryReport;
