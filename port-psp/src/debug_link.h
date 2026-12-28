/* The debugging connection between the port on the PSP and a PC: over WLAN (debug_net.c, TCP port 7190) or over the USB cable (debug_usb.c and
 * usblink.prx: the PC gets a serial port). Both carry the same protocol, which debug_link.c speaks. There is one connection at a time; over WLAN a new
 * one takes the place of the old one. On the PC: ffxprep.exe ("Debug monitor") and tools/psp_debug.py.
 *
 * PC to PSP: lines of text that end with \n, at most LINK_LINE - 1 characters.
 *   hello <word>                 answered by \1hello; over USB the first thing to send, since nobody there notices who opens the port. The PC throws
 *                                away all that comes before the answer with its own word: it is from the time before
 *   watch <session> <position>   from now on the log comes, from this position on: the PC goes on where it was when the connection broke. "watch 0 0":
 *                                from the oldest text that the PSP still has. Answered by \1log
 *   code <text>                  answered by \1ok or \1error. All other lines need it over WLAN; the code is in the PSP's menu
 *   <command>                    see debug_link.c; the PC sends the next one after the answer's end
 *
 * PSP to PC: the log's bytes as they are, once watch was sent, and between them, never inside one another:
 *   \1hello <version> <session> <code|free> <word>\n   also at once when a TCP connection begins, then without a word. session: 8 hexadecimal digits,
 *                                another number after each start of the program. code: commands need the code first
 *   \1log <session> <position>\n the next byte of the log has this position (decimal, counted since the start of the program). If it is not the one
 *                                expected, the PC was too slow and has lost what lies between
 *   \1reply <n>\n                then n bytes of a command's answer (any bytes); an answer may come in several pieces, with bytes of the log between them
 *   \1ok\n  \1error <text>\n     the answer's end
 * The log has no \1. While the program runs, the log gets a line "state ..." each second (record.c); a connection that brings nothing for ten
 * seconds is dead, or the PSP is in standby.
 *
 * The log's lines begin with the seconds since the program's start: "   12.345 text". A report about a fault (crash.c) stands between the lines
 * "=== crash.txt" (or "=== hang.txt") and "=== end"; these and the report's own lines have no time. After a fault the connection goes on working until the player leaves the program. */
#pragma once
#include <stdint.h>

#define LINK_LINE 1024

typedef struct Link Link;
struct Link {
    int (*send)(Link *l, const void *data, int size); /* takes what fits now: bytes, 0 = nothing, < 0 = the connection has ended */
    int (*recv)(Link *l, void *data, int size);       /* what has arrived, the same way */
    int free;                                         /* no code is needed */
    /* debug_link.c's own */
    int known, watching, have;
    uint32_t position;
    char line[LINK_LINE];
};

int link_begin(Link *l, int greet);  /* send, recv and free are set. < 0 = the connection has ended */
int link_step(Link *l);              /* 0 = there was nothing to do, 1 = there was, < 0 = it has ended */
void link_own(int on);               /* only one of the two ways at a time: 1 waits until the other one has ended */
