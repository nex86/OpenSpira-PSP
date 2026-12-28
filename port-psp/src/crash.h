/* Reports about faults and hangs (crash.c). */
#pragma once
#include <stdint.h>
void crash_init(void);
void *crash_extra(void);  /* CRASH_EXTRA (4 MB) more memory of a PSP, 0 = there is none; only once */
uint8_t *crash_vram(void); /* 2 MB more of the GE's memory, 0 = there are none */
extern uint32_t crash_depth; /* here the GE's memory shows a depth buffer line by line */
void crash_log(void);     /* logs/openspira.log */
void crash_pretend(void); /* for the test in an emulator, which has no faults: what the kernel module does */
typedef struct { void *top; int width, format; } CrashPicture;
extern int crash_game; /* the launcher is over: from now on pictures have to come */
extern CrashPicture crash_picture; /* after a fault: the last one of the game */
typedef int CrashOut(const char *text);
int crash_threads(CrashOut *out);
int crash_where(CrashOut *out, const char *thread); /* where the CPU is, and the calls on the thread's stack; "" = the main thread; < 0 = there is none */
void crash_fatal(const char *text) __attribute__((noreturn)); /* writes the report, shows the text, leaves */
