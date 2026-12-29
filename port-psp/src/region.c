#include "region.h"
#include "ee_mem.h"
#include <string.h>
#include <strings.h>

const Region game_regions[] = {
    { REGION_UK, "SCES_504.90", "SCES-50490", "SCES50490", "BESCES-50490", "Final Fantasy X (PAL, UK)", "OpenSpira.prx" },
    { REGION_DE, "SCES_504.92", "SCES-50492", "SCES50492", "BESCES-50492", "Final Fantasy X (PAL, German)", "OpenSpira.prx" },
    { REGION_US, "SLUS_203.12", "SLUS-20312", "SLUS20312", "BASLUS-20312", "Final Fantasy X (USA, Canada)", "data/usa.prx" },
    { REGION_INT, "SLPS_250.88", "SLPS-25088", "SLPS25088", "BISLPS-25088", "Final Fantasy X International", "data/international.prx" },
};
const int game_region_count = sizeof game_regions / sizeof *game_regions;
int ee_region;

const Region *region_info(int region)
{
    int i;

    for (i = 0; i < game_region_count; i++)
        if (game_regions[i].region == region)
            return &game_regions[i];
    return game_regions;
}

int region_find(const char *serial)
{
    int i;

    for (i = 0; i < game_region_count; i++)
        if (!strncasecmp(serial, game_regions[i].id, 4) && !strncmp(serial + 4 + (serial[4] == '-'), game_regions[i].id + 4, 5))
            return game_regions[i].region;
    return 0;
}

int region_file(const char *file)
{
    int i;

    for (i = 0; i < game_region_count; i++)
        if (!strcmp(file, game_regions[i].file))
            return game_regions[i].region;
    return 0;
}

int region_here(int region) { return !strcmp(region_info(region)->program, PROGRAM_FILE); }

int region_pal(int region) { return region == REGION_UK || region == REGION_DE; }
