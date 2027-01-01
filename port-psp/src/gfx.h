/* The game's graphics packets -> the PSP's graphics engine. The game builds DMA chains with VIF1 and GIF packets for the PS2;
 * gfx.c walks them once, keeps the GS registers and draws. Nothing here runs PS2 code. */
#pragma once
#include <stdint.h>

void gfx_init(void);
void gfx_quiet(void);       /* between two pictures: all that was begun is drawn */
void gfx_forget(void);      /* between two pictures: nothing of the memory that can be made again (plan.h) is needed any more; the next picture makes it anew */
int mem_lent(void);             /* gfx_mem.c: a part of the GS memory lies in the lent memory */
void mem_lent_keep(int on, int kept);
void mem_half(int figures); /* from now on the scene's large textures take a quarter of the memory (gfx_mem.c); figures: theirs, too */
void gfx_chain(int channel, const void *tag, int tte);       /* source chain; tte: the tag's upper half goes to the VIF */
void gfx_data(int channel, const void *data, int quadwords); /* 1 = VIF1, 2 = GIF */
extern int gfx_upload_now;                                   /* not 0: the game uses the memory of what it uploads for something else right after */
void gfx_mfifo(uintptr_t packet, int quadwords);             /* a piece of the character chain (sg_10DE98.c) */
void gfx_mfifo_reset(void);
int gfx_figure_hidden(const void *figure, const void *screen); /* ChrEnt and its matrix: 1 = it lies beside the picture by far, going by where its vertices were a few frames ago */
void gfx_new_models(const void *from, const void *to);       /* the game has loaded models of figures (ChrSlotData) to this place */
void gfx_display(uint64_t pmode, uint64_t dispfb, uint64_t display, uint64_t bgcolor); /* shows what was drawn, starts a frame */
void gfx_keep_screen(void);                                  /* the shown picture stays as the background of a menu */
void gfx_draw_kept(int alpha, int gray);                     /* 0x80 = 1 */
void gfx_picture(const uint8_t *colors, int small);  /* 480 x 272 pixels of 32 bits (small: 16) in lines of 512, over the whole screen */
/* a movie's picture into the game's, 4:3 with black sides. WIDE: over the whole width, as the background of a room. MIXED: the odd lines are of another
 * moment than the even ones, only the even ones are shown */
enum { PLANES_WIDE = 1, PLANES_MIXED = 2 };
void gfx_planes(const uint8_t *planes, int width, int height, const uint32_t (*colors)[256], int how);
void gfx_fill(int block, uint32_t value, int depth);         /* the picture at this block with a color, or the depth buffer with a depth (24 bits) */
void gfx_ready(void);                                        /* the main loop's picture is complete, before it waits for its time */
void mem_sources_gone(int (*gone)(const void *data));        /* a part of it changes at once */
void mem_frame(void);                                        /* the pictures that were sent may change in main memory from now on */
extern int gfx_drawn;                                        /* 0 = the step that ends was not drawn, see pace.h */
void gfx_over_begin(void);                                   /* for ui.c: a part of the game's picture */
void gfx_over_end(void);
void gfx_blank(void);                                        /* at each vertical blank */
extern int gfx_stopped;
enum { LOD_MESH, LOD_VEGETATION, LOD_FIGURES, LOD_KINDS };
void gfx_lod_drop(void);                                     /* the memory of the map's distant forms is needed; they are made again */
extern int gfx_sight[2];                                     /* vegetation, figures: how far one sees them, SIGHTS - 1 = always */
#define SIGHTS 11
extern const short gfx_sights[SIGHTS];                       /* what the numbers mean, in meters: a unit of the map is one, ten units of the figures */
extern int gfx_lod[LOD_KINDS];                               /* what is far away has fewer details: 0 = never, 1 to 3: from ever nearer on */
extern int gfx_lod_grid;                                     /* the same for the sphere grid, by its size on the screen */
extern int gfx_map_short;                                    /* the map's packets in their short form: 0 = no, 1 = small vertices, 2 = with an index, too */
enum { TUNE_MIDDLE = 10, TUNES = 21 };
extern int gfx_tune[3];                                      /* brightness, contrast, gamma, 0 to TUNES - 1 */
int gfx_preview_keep(void);
void gfx_preview(void);
void gfx_menu_begin(int kind);                               /* for launcher.c: 0 = a new picture, 1 = over the game's, 2 = goes on in 1 */
void gfx_menu_leave(void);
void gfx_menu_flip(int kind);
void gfx_menu_show(int kind);
void gfx_menu_end(void);
void gfx_alone_begin(void);                                  /* a dialog of the system on a PSP-1000, without the renderer's memory: the picture that is not shown yet */
void gfx_alone_step(void (*draw)(void));                     /* becomes its background; one picture of it */
void gfx_alone_end(void);                                    /* and is the one that is not shown yet again */
void gfx_over(void (*draw)(void));                           /* the system draws something over the picture that is not shown yet */
void gfx_store(const uint64_t *registers, void *destination); /* GS memory -> main memory */

const char *mem_usage(void); /* for the log: the textures' memory since the last call */
extern struct GfxStats { uint32_t frames, tags, vif, gifPackets, prims, vertices, uploads, uploadBytes, textures, textureBytes, uploadTime, textureTime, waitTime, idleTime /* microseconds */, unknown; } gfx_stats;
