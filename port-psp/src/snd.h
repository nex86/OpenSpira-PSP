/* The sound processor as the game sees it: commands by RPC, data by DMA. The driver itself is the module modules/iopsound.prx (iopsound/). */
#pragma once
#include <stdint.h>

typedef void (*SndEnd)(volatile void *arg);

void snd_init(void); /* loads the module; without it the commands are only answered */
/* server 0x1000: commands and questions, answered at once; 0x1001: answers and calls "end" when the load commands up to a number are
 * done, from another thread */
void snd_rpc(uint32_t server, int function, const void *send, int sendSize, void *receive, int receiveSize, SndEnd end,
             volatile void *arg);
int snd_busy(uint32_t server); /* the answer is not there yet */
void snd_transfer(const void *data, uint32_t iopAddress, int size);
int snd_shouts(uint32_t sector, uint32_t size); /* the game's file with all shouts: 1 = each is read from there when it is called, the game need not send them */
extern int snd_samples; /* for a test: KB for the samples, with everything else as on a PSP-1000; 0 = as on a PSP-2000/3000; -1 = by the model */

int snd_on_second_cpu(void);
int snd_second_cpu(int on); /* 1 = the sound takes the Media Engine: 1 if it has it; 0 = back to the firmware, for its movies and dialogs: < 0 = its program does
                             * not run there */
extern int snd_master /* of all, 0..10 */, snd_level[4], snd_mono; /* the player's volumes, 0..10: music, effects, voices, movies */
void snd_report(char *text, int size); /* what the sound cost since the last call */
void snd_load(int *cpu, int *second);  /* the same in microseconds of the CPU and of the Media Engine */
void snd_levels(void);      /* they have changed */
void snd_quiet(int on);     /* nothing is heard, but all goes on */
void snd_hush(int on);      /* the effects and the speech wait, the music goes on: as in the game's own pause */
void snd_click(int n);      /* a click of the game's menus */
void snd_pause(int on);     /* 1 before standby: no sound, no disc access, Media Engine in reset; 0 = go on */
void snd_stop(void);        /* before every end of the program */
