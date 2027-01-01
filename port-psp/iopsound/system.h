/* Between iops.c (commands, tables, loader) and what runs it: module.c on the PSP, test/test.c on a PC. */
#pragma once
#include "driver.h"
#include "iops.h"

#define SPU_RAM_LOW 0x5000u                       /* nothing below is ever used */
#define SPU_RAM_HIGH (0x200000u - 0xade0u)        /* above: the second reverb area, which spu2.c keeps for itself. IopsSizes.samples may end earlier */

/* --- iops.c */
extern const IopsHost *iop_host;
extern Driver iop_drv;
uint32_t iops_memory(const IopsSizes *size);      /* bytes for iops_init */
void iops_init(const IopsHost *host, Spu *spu, const IopsSizes *size, uint8_t *memory);
void iops_tick(void);                             /* one interrupt: in the render thread or, if os_remote(), on the other CPU */
void iops_levels(const int *level);               /* the same: music, effects, voices, 0..256 */
void iops_mix(int32_t *mix, int frames);          /* the same: adds the straight stream (a movie's sound) */
void iops_after(void);                            /* render thread, when the other CPU is ready: what it had to say to the game and the loader */
void iops_rpc(int function, const void *send, int sendSize, void *receive, int receiveSize);
void iops_transfer(const void *data, uint32_t address, int size);
void iops_shouts(uint32_t sector, uint32_t size);
uint32_t iops_count(void);
void iops_loader(void);                           /* loader thread: waits for one job and does it */
void iops_usage(IopsStats *stats);

/* --- the system's part */
void os_wake_loader(void);
void os_wait_loader(void);
void os_own(int on);                              /* the loader has driver, tables and SPU for itself; waits for the render thread and the other CPU */
void os_sleep(int us);
void os_refresh(void);                            /* the other CPU forgets what it had read; else nothing */
int os_remote(void);                              /* this runs on the other CPU: no system, nothing of the game's memory */
#ifdef __psp__
#define os_uncached(p) ((void *)((uint32_t)(p) | 0x40000000))
#else
#define os_uncached(p) ((void *)(p))
#endif
