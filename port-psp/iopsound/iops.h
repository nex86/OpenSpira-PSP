/* iopsound.prx: the sound processor's program as the game sees it. The main program starts the module with a pointer to an IopsLink;
 * module_start fills in the functions. */
#pragma once
#include <stdint.h>

/* what no formula gives (irx.h) */
#define IOPS_REVERB_PLACES 8192
typedef struct {
    uint16_t reverb[10][32]; /* registers of each mode, 0 = off; the places in the work area (10..29) are below IOPS_REVERB_PLACES. All zeros: no reverb */
    int8_t random[256];      /* each of -128..127 once, in the order of the game */
} IopsTables;

/* what the main program gives; read runs in the module's loader thread, log and standby in any of its threads */
typedef struct {
    int (*read)(int64_t position, void *buffer, int size); /* from the disc image, 0 = done */
    void (*log)(const char *format, ...);
    void (*standby)(uint32_t count); /* one more load command is finished: the driver's counter */
    const char *folder;              /* of the program, with / at the end */
    int (*movie)(int16_t *stereo, int frames); /* the sound of a movie, 48 kHz, for each buffer; 0 = none */
    const IopsTables *tables;        /* only read by module_start */
} IopsHost;

/* the module's memory, in bytes and multiples of 64. What is smaller than in the full form (src/snd.c) is done in another way: see iops.c */
typedef struct {
    uint32_t samples;      /* end of the SPU's memory: an address of the PS2, at most 0x1F5220 */
    uint32_t heap;         /* bank headers, sequences, effects */
    uint32_t buffer;       /* one sequence, effect file or bank header on its way */
    uint32_t battle;       /* battle banks and streams on their way; 0 = they are read in the game's memory */
    uint32_t shouts;       /* all shouts, or one that is read when it is called: shouts() */
    uint32_t reverb;       /* each of two rings */
    uint32_t stack;        /* each of two threads, and the Media Engine */
} IopsSizes;

typedef struct {
    uint32_t sound;        /* ms of sound since the last call */
    uint32_t cpu;          /* us that the main CPU worked for it */
    uint32_t second_cpu;   /* us that the Media Engine worked for it */
    uint32_t most;         /* us for the slowest buffer, of IOPS_BUFFER_US */
    uint32_t gaps;         /* times that the output ran empty, since the start */
    uint32_t voices;       /* that sound now */
    uint32_t loaded, room; /* bytes of banks in the SPU's memory, its largest free piece */
    int on_second_cpu;
} IopsStats;
#define IOPS_BUFFER_US 8333

/* The port's volumes, 0..256; the main program may change them at any time. */
enum { IOPS_MUSIC, IOPS_EFFECTS, IOPS_VOICES, IOPS_MOVIES, IOPS_ALL, IOPS_LEVELS };

typedef struct {
    IopsHost host;
    volatile int level[IOPS_LEVELS];
    volatile int mono;
    IopsSizes size;
    /* the module's functions; all but stats and second_cpu may be called from any thread */
    void (*rpc)(int function, const void *send, int sendSize, void *receive, int receiveSize); /* server 0x1000 */
    void (*transfer)(const void *data, uint32_t address, int size); /* DMA to an address that rpc has given out */
    void (*shouts)(uint32_t sector, uint32_t size); /* the shouts' file on the disc, in place of its transfer */
    uint32_t (*count)(void);         /* finished load commands (server 0x1001 waits for it) */
    int (*second_cpu)(int on);       /* 1 = render on the Media Engine: returns 1 if it does; 0 = give it back to the firmware: < 0 = its program does not run */
    void (*pause)(int on);           /* 1 = no sound, no disc access, Media Engine in reset; 0 = go on */
    void (*stop)(void);              /* before the program ends */
    void (*stats)(IopsStats *stats);
} IopsLink;
