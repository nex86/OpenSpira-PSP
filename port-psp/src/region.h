/* The discs that OpenSpira knows. Their code and the addresses of their data differ, so there is a program for each release: OpenSpira.prx for the
 * two PAL discs, which share their data, and others in data/. A region is the end of the disc's number, 0x90 for SCES-50490; it stands in logs. */
#ifndef REGION_H
#define REGION_H

enum { REGION_UK = 0x90, REGION_DE = 0x92, REGION_US = 0x12, REGION_INT = 0x88 };

typedef struct {
    int region;
    const char *file, *serial, *id, *card, *name, *program; /* program: OpenSpira's, in its folder. boot/boot.c has the same list */
} Region;

extern const Region game_regions[];
extern const int game_region_count;
extern int ee_region;                       /* the disc in use */

const Region *region_info(int region);      /* of a region that is in the list */
int region_find(const char *serial);        /* "SCES-50490" or "SCES50490...", 0 = none of these */
int region_file(const char *file);          /* "SCES_504.90" */
int region_here(int region);                /* 1 = this program is the one for the disc */
int region_pal(int region);                 /* 1 = the PS2 shows 50 half pictures a second, 0 = 60 */

#endif
