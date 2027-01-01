/* port: what the movie files call in the place of the IPU, the GS and the sound processor. See src/movie.h. */
#ifndef FFX_MOVIE_PORT_H
#define FFX_MOVIE_PORT_H

enum { IPU_RGB32, IPU_RGB16, IPU_PLANES };
typedef struct { const u8 *data; u32 bytes, control, pos; } IpuStream;

void movie_memory(u8 *start, u8 *end, int width, int height, int blockBytes);
void movie_start(const u8 *intra, const u8 *inter);
void movie_show(int number);
int movie_picture(int number, const u8 *chunk);
void movie_release(const u8 *start, int size);
int movie_due(int number);
void movie_stop(void);
void movie_close(void);
void movie_draw(void);
void movie_tiles(IpuStream *s, const u8 *intra, int width, int height, int format, void *out);
void movie_background(const IpuStream *chunk, int number, const u8 *intra, int width, int height, u8 *planes);
void movie_background_end(void);
void movie_draw_planes(const u8 *planes, int width, int height, int wide);
int movie_audio_room(void);
void movie_audio_block(const s16 *block, int number);
void movie_audio_volume(int volume);

/* a movie that ffxprep.exe converted plays instead of the disc's: the game's loop goes on with chunks that have no picture and no sound */
int movie_file_begin(int movie, u32 sector);
int movie_file_on(void);
int movie_file_long(void);
int movie_file_again(void);
int movie_file_pictures(void);
int movie_file_width(int number);
int movie_file_wide(void);
const u8 *movie_file_camera(int number);
void movie_file_wait(void);
void MoviePort_Sizes(struct MovieStrWork *s);
int MoviePort_Read(int bytes, u8 *buf);

void MoviePort_Picture(void);
void MoviePort_Sound(void *pcm, void *ac3, void *unused, int number);

/* the movie's sound does not go through the game's sound driver; its clock starts with the first picture (movie_due) */
#define SqsSetStraightStreamAreaSize(bytes) ((void)0)
#define SqsStraightStreamingStart() ((void)0)
#define SqsStraightStreamingStop() movie_stop()
#define SqsStraightStreamingDataEnableStatus movie_audio_room
#define SndDataSendStraightStream MoviePort_Sound
#define SndSetStraightStreamVolumeDirect movie_audio_volume

#endif
int host_small(void);
