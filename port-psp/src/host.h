/* The port's own interface between the PS2 SDK replacements (ee_*.c, game types) and the system (psp_*.c, PSP headers). */
#pragma once
#include <stdint.h>

/* --- log: a ring buffer that the debug connection and the crash screen read, and stdout */
#define LOG_SIZE 32768 /* power of two */
extern char log_ring[LOG_SIZE];
extern volatile uint32_t log_pos; /* characters written since the start */
void host_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
void host_puts(const char *text);
void host_report(const char *text); /* without the time at the start of each line, see crash.c */
void host_fatal(const char *format, ...) __attribute__((format(printf, 1, 2), noreturn));

/* --- memory of the PS2 program (ee_mem.c) */
int ee_load(void);              /* the executable's data from the disc; 0 = done */
unsigned int ee_host(unsigned int a); /* where that address of the PS2 is; 0 = nothing is there */
#include "region.h"

/* --- threads (psp_thread.c). Priorities: the EE's, 0..127, lower runs first */
int host_sema_create(int initial, int max);
void host_sema_delete(int id);
int host_sema_signal(int id);
int host_sema_wait(int id);
int host_sema_waiting(int id);  /* threads that wait */
int host_thread_create(void (*entry)(void *), int priority, int stack, const char *name);
int host_thread_start(int id, void *arg);
void host_thread_delete(int id); /* ends it, too */
int host_thread_self(void);
int host_thread_inside(uint32_t from, uint32_t bytes); /* of the game's tasks (psp_thread.c) */
void host_thread_priority(int id, int priority);
void host_delay(int us);
uint32_t host_time_us(void);
void host_vsync_handler(void (*handler)(void)); /* called 50 or 60 times a second in a thread of high priority; 0 = off */
int host_vsync_hz(void);
void host_vsync_rate(int hz);   /* 60: each blank of the display; 50: five of six */
void host_vsync_fast(void); /* tests: does not wait */
void host_vsync_hold(int on);   /* the PS2's time stands still: no calls, and none made up for afterwards */
void host_blank(void);          /* returns while the display is at a blank, for a change of the picture that nobody sees */
void host_float_mode(void);     /* the EE's arithmetic: round to zero, denormals are 0, no exceptions; per thread */

/* --- input (pad.c) */
typedef struct { uint16_t buttons; uint8_t lx, ly, rx, ry; } HostPad; /* buttons: PS2 bits, 1 = held */
void host_pad(HostPad *pad);
void pad_free(HostPad *pad);    /* what the free camera has instead of the game */
uint16_t host_buttons(void);    /* as they are, for the launcher */
void pad_poll(void);            /* at each vertical blank of the PS2 */
void pad_next(int last);        /* moves on to the next sample for the game */
int pad_menu_waits(void);       /* the same, but it is still to be asked for */
int pad_menu_requested(void);   /* L + START were pressed: 1 once */
int pad_menu_first(void);       /* it was the row on the game's page Config: 1 once */
void pad_flush(void);           /* buttons that are held now do not reach the game */
extern volatile uint32_t pad_used; /* s, the last button in the game */

/* --- files (disc and memory cards), 64-bit offsets */
int host_open(const char *path, int write);          /* < 0 = error */
void host_close(int fd);
int64_t host_size(int fd);
int host_pread(int fd, int64_t pos, void *buf, int size);
int host_pwrite(int fd, int64_t pos, const void *buf, int size);
int host_rename(const char *from, const char *to);   /* full paths; < 0 = error, also when the new name exists */
int host_remove(const char *path);                   /* a file or an empty folder */
int host_mkdir(const char *path);
int64_t host_changed(const char *path);              /* when the file was written: later is more, in no unit; -1 = it is not there */
void host_sync(void);                                /* everything written is on the memory stick */
int host_append(const char *name, const void *data, int size); /* to a file in the program's folder, which is closed again; < 0 = error */
int host_free_kb(void);
int host_wlan(void);                                             /* 0 = a PSP Street (E1000), which has none */
int host_vita(void);                                             /* 1 = a PS Vita: no Media Engine, no USB port */
int host_small(void);                                            /* 1 = a PSP-1000, with 32 MB */
int host_emulator(void);                                         /* 1 = in PPSSPP */
typedef struct { char name[64]; int size, folder; } HostEntry;
int host_dir_open(const char *path);                 /* < 0 = error */
int host_dir_next(int d, HostEntry *entry);          /* 1 = an entry, 0 = the end; longer names are left out */
void host_dir_close(int d);
void host_io_hold(int on);                           /* 1: the running access ends, no other begins; 0: goes on (files may need to be opened again) */
const char *host_dir(void);                          /* the program's folder, with / at the end */

/* --- clock */
typedef struct { int year, month, day, hour, minute, second; } HostTime;
void host_clock(HostTime *t);

/* --- memory report */
void host_memory_report(const char *when);
void host_memory_take(int kb);                          /* for tests: this much is not there */
void host_usage(int seconds);                           /* for tests: what the memory is used for, in the log */

/* --- debugging aids (debug.c, debug_link.c), off unless the player or the files in config/ switch them on */
void debug_init(void);
void debug_frame(void);
extern int debug_trace;
extern volatile uint32_t debug_frames;
void debug_jump(int map, int entry);                 /* the next debug_frame leaves the room */
void debug_pad(int buttons, int frames);             /* held in addition to the real ones */
int debug_buttons(void);                              /* what debug_pad and the test press, as in HostPad */
int debug_hold(int on);                              /* the game stands still between two frames; 0 = it did not get there (it hangs, or loads) */
int debug_held(void);
int debug_step(int frames);                          /* these frames, then it stands still again */
enum { DEBUG_OFF, DEBUG_STICK, DEBUG_USB, DEBUG_WLAN }; /* all record to the memory stick (record.c), the last two have a connection to a PC */
extern int debug_way, debug_net_profile;             /* the player's choices; profile: the PSP's connections from 0 */
extern int debug_usb_kind;                           /* see usblink/usblink.h */
extern void (*debug_leave)(void);                    /* before the program ends, if it is there: the USB port is given back */
extern char debug_text[120];                         /* what the connection does now, for the menu */
extern char debug_code[16], debug_net_address[16];
void debug_switch(void);                             /* debug_way has changed */
void debug_net_again(void);                          /* connects anew */
extern int debug_start;                              /* the game starts without the launcher */
