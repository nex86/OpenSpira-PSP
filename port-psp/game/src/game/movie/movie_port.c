/* port: gives the chunks of the disc's movie to the player (src/movie.c) as soon as they are in the memory, ahead of their time */
#include "common.h"
#include "ffx/yi_map.h"
#include "ffx/chr_menu_ext.h"
#include "ffx/atel_movie.h"
#include "ffx/movie_work.h"

void MovieDecoder_runCommand(void);

/* a chunk from the current one (at now) on, 0 = not read yet. Buffer w5053C comes after the one that is played. */
static u8 *chunk(const MovieStrWork *s, u8 *now, int number)
{
    int next = s->w5053C, i = s->w50528;

    if (number >= s->w50548) {
        return 0;
    }
    if (number >= s->w5054C[next]) {
        if (s->w50588[next] != 2) {
            return 0;
        }
        now = s->p50560[next] + s->w50574[next];
        i = s->w5054C[next];
    }
    while (i < number) {
        now += s->frameBytes[i++];
    }
    return now;
}

/* The matrix of a movie's camera, for the figures in front of it. The disc's picture is 4:3 between black sides, the remaster's fills the screen:
 * it has the same width, and less above and below. */
void MoviePort_Camera(float *screen)
{
    if (movie_file_wide()) {
        screen[5] /= WIDE_VIEW;
        screen[9] = (screen[9] - 2048.0f) / WIDE_VIEW + 2048.0f;
    } else {
        screen[0] *= WIDE_VIEW;
        screen[8] = (screen[8] - 2048.0f) * WIDE_VIEW + 2048.0f;
    }
}

/* The disc's list of the chunks' sizes, for a converted movie: as many as the longer of both has. A chunk is the picture's header, the sound's
 * header, and the camera for the game's figures. */
static int s_bytes, s_next;

void MoviePort_Sizes(MovieStrWork *s)
{
    int i, last = movie_file_pictures();

    if (!movie_file_on()) {
        return;
    }
    s_bytes = movie_file_camera(0) ? 0x60 : 0x30;
    s_next = 0;
    for (i = 0; s->frameBytes[i] != 0 || i < last; i++) {
        s->frameBytes[i] = s_bytes;
    }
    s->frameBytes[i] = 0;
}

int MoviePort_Read(int bytes, u8 *buf)
{
    static u8 last[0x30]; /* the game goes from chunk to chunk by the sizes in them: with a camera all of them have one */

    if (!movie_file_on()) {
        return 0;
    }
    for (; bytes >= s_bytes; bytes -= s_bytes, buf += s_bytes) {
        const u8 *camera = movie_file_camera(s_next);

        __builtin_memset(buf, 0, 0x30);
        buf[0xB] = movie_file_width(s_next++) / 16;
        buf[0xC] = 0x1A0 / 16;
        if (camera != 0) {
            __builtin_memcpy(last, camera, 0x30);
        }
        if (s_bytes == 0x60) {
            *(s32 *)(buf + 0x20) = 0x30;
            __builtin_memcpy(buf + 0x30, last, 0x30);
        }
    }
    return 1;
}

/* pictures: the current one and two more of the same size; sound: up to three chunks ahead while there is room for it */
void MoviePort_Picture(void)
{
    static int sound; /* the next chunk */
    MovieStrWork *s = g_MovieStrWork;
    u8 *now = s->p5059C, *p;
    int i;

    if (s->w50528 == 0) {
        sound = 0;
    }
    movie_show(s->w50528);
    if (movie_file_on()) {
        if (s->w50528 == 0) {
            movie_file_wait();
        }
        s->p5059C = now + 0x10;
        return;
    }
    for (i = 0; i < 3 && (p = chunk(s, now, s->w50528 + i)) != 0 && p[0xB] == now[0xB] && p[0xC] == now[0xC]; i++) {
        if (!movie_picture(s->w50528 + i, p)) {
            break;
        }
    }
    while (sound <= s->w50528 + 3 && (sound <= s->w50528 || movie_audio_room()) && (p = chunk(s, now, sound)) != 0) {
        s->p5059C = p + 0x10 + *(s32 *)p;
        MovieDecoder_runCommand();
        sound++;
    }
    s->p5059C = now + 0x10 + *(s32 *)now; /* as the game's decoders left it: at the sound's header */
}

void MoviePort_Sound(void *pcm, void *ac3, void *unused, int number)
{
    movie_audio_block(pcm, number);
}
