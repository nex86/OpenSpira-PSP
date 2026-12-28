/* Shared by clock.prx (kernel) and src/options.c. */
#pragma once
#include <stdint.h>

#define CLOCK_MOST 443
typedef struct {        /* the argument of module_start is its address */
    int mhz;            /* wanted: 334 to CLOCK_MOST; 333 = back to the firmware's highest; 0 = only tell what is */
    int now;            /* MHz above 333, or 0: the clock is what the firmware says */
    int error;          /* CLOCK_... */
    int model;
    uint32_t pll, factor, cpu, bus; /* the registers as they were */
} ClockRequest;

enum { CLOCK_OK, CLOCK_RANGE, CLOCK_BASE /* the CPU does not run at 333 MHz before */ };
