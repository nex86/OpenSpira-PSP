/* The game disc, only read: the files that ffxprep.exe took from it (INDEX.TXT, DATA_00.BIN, MOVIE_00.BIN, ...). */
#pragma once
#include <stdint.h>

enum {
    DISC_OK = 0, DISC_NOT_FOUND = -1, DISC_PART_MISSING = -2, DISC_PART_SIZE = -3, DISC_BAD_INDEX = -4, DISC_READ = -5,
    DISC_PART_CONTENT = -6,
    DISC_ABSENT = -7 /* these sectors were left out by ffxprep.exe: a movie that was converted, or nothing that the game needs */
};

int disc_open(const char *folder);                  /* e.g. "ms0:/PSP/GAME/OPENSPIRA/gamedata/" */
void disc_close(void);
int disc_optimized(const char *folder, const char *serial, int on); /* PSP_OPTIMIZED.BIN there: for which PSP, 1000 or 2000; 0 = none for this disc. on: from now on
                                                                      * its files take the place of the disc's. That is only right before the game starts: it keeps their sizes */
int disc_clips(unsigned key, int *at);              /* a group of motions that are read one by one (ffxprep/Motions.cs), key: module << 16 | file. Its size and place, 0 = none */
int disc_clip_read(int at, void *buf, int size);    /* of these, 0 = done */
int64_t disc_size(void);
const char *disc_error(void);                       /* text for the last error */
int disc_pread(int64_t pos, void *buf, int size);   /* bytes read or < 0; may cross any number of parts */
int disc_read(uint32_t sector, int count, void *buf); /* 0 = done */
int disc_find(const char *path, uint32_t *sector, uint32_t *size); /* "\\DIR\\NAME.EXT;1", 0 = found */
uint32_t disc_crc(uint32_t crc, const void *data, int size); /* CRC-32, begins with 0 */
