/* game/src/game/port_script.c: long scripts in pages, on a PSP-1000. PORT_SCRIPT: no memory of the PSP has these addresses. */
#pragma once
#define PORT_SCRIPT 0x40000000u
#define PORT_SCRIPT_END 0x41000000u
const unsigned char *port_script_page(const unsigned char *pc); /* there is a whole command */
#define PORT_SCRIPT_AT(pc) ((uptr)(pc) - PORT_SCRIPT < PORT_SCRIPT_END - PORT_SCRIPT ? port_script_page((const u8 *)(pc)) : (const u8 *)(pc))
void *port_script_event(int file);                              /* 0 = the event file has short ones and is read as it is */
int port_script_bytes(void);                                    /* of this place's commands; 0 = they are in the memory */
const unsigned char *port_script_part(int i, int *bytes);
