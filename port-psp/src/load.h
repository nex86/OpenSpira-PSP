/* The load of the PSP's processors, see load.c */
#pragma once
#include <stdint.h>

typedef struct { int cpu, ge, me; /* percent, -1 = not known */ uint32_t sound; /* microseconds of the CPU for the sound */ } Load;
void load_read(Load *l, uint32_t time); /* since the last call, time microseconds ago */
