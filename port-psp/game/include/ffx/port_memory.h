/* port: the memory of the figures for a PSP-1000 (game/src/game/chr/port_memory.c, port_motion.c, port_figure.c) */
#pragma once

extern s32 port_small_figures;  /* 1 = a figure has only what it uses. Fixed before the first one is there */

void host_log(const char *format, ...);
void *port_malloc(s32 size);    /* for a figure, with zeros. Gives up cached files, but moves nothing; 0 = there is no more */
s32 port_vectors(Chr *chr, s32 model, s32 must);
void port_motion_loaded(sptr file);
#ifdef FIGURE_CHECK
void port_check_vectors(Chr *chr, s32 model);
void port_check_report(void);
#endif
