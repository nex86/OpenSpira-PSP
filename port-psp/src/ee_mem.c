/* Loads the initialized data of the PS2 executable from the user's disc into ee_mem and turns its addresses into host addresses. */
#include "ee_mem.h"
#include "disc.h"
#include "host.h"
#include <stdio.h>
#include <string.h>

unsigned char ee_hw[0x12000] __attribute__((aligned(64))); /* more is not kept: the firmware loads OpenSpira.prx anywhere */

/* The German executable has the code moved by 8 bytes from 0x1CEB28 on and by 64 from 0x2F7FC0 on; its data is at the same addresses. */
static unsigned int moved(unsigned int a)
{
    return ee_region != REGION_DE ? a : a >= 0x2F7FC0 ? a + 64 : a >= 0x1CEB28 ? a + 8 : a;
}

int ee_load(void)
{
    unsigned char head[0x60];
    char name[20];
    uint32_t sector, size;
    unsigned int off, i, *w, wrong = 0;

    memset(ee_spr, 0, 0x4000);
    for (i = 0; i < (unsigned)game_region_count; i++) {
        snprintf(name, sizeof name, "\\%s;1", game_regions[i].file);
        if (region_here(game_regions[i].region) && !disc_find(name, &sector, &size))
            break;
    }
    if (i == (unsigned)game_region_count) {
        host_log("disc: not one for this program, " PROGRAM_FILE "\n");
        return -1;
    }
    ee_region = game_regions[i].region;
    if (disc_pread((int64_t)sector * 2048, head, sizeof head) != sizeof head || memcmp(head, "\177ELF", 4))
        return -1;
    memcpy(&off, head + 0x1c, 4);
    if (off > 0x40)
        return -1;
    w = (unsigned int *)(head + off); /* type, offset, virtual address, ... */
    if (w[2] != 0x100000 || w[4] < DATA_HI - 0x100000)
        return -1;
    size = DATA_HI - DATA_LO;
    if (disc_pread((int64_t)sector * 2048 + w[1] + (DATA_LO - 0x100000), ee_mem + (DATA_LO - EE_LO), size) != (int)size)
        return -1;
    for (i = 0; i < (unsigned)ee_func_ref_count; i++) {
        unsigned int *p = (unsigned int *)(ee_mem + (ee_func_refs[i].at - EE_LO));

        if (*p != moved(ee_func_refs[i].value)) {
            wrong++;
            continue;
        }
        *p = (unsigned int)ee_func_refs[i].host;
    }
    for (i = 0; i < (unsigned)ee_data_ref_count; i++)
        *(unsigned int *)(ee_mem + (ee_data_refs[i] - EE_LO)) += (unsigned int)ee_mem - EE_LO;
    host_log("%s: %d function and %d data addresses set, %u unexpected\n", region_info(ee_region)->file, ee_func_ref_count - wrong,
             ee_data_ref_count, wrong);
    return wrong ? -1 : 0;
}

/* The draw request that a map file holds (OpMdDrawReq, rcbgModelLoad) was saved with addresses of the PS2's memory: work buffer, points,
 * normals, matrices, lights. */
void ee_draw_request(unsigned char *request)
{
    static const unsigned char at[] = { 0x04, 0x20, 0x24, 0x28, 0x2C, 0x30, 0x34, 0x38, 0x3C, 0x44 };
    unsigned int i, v;

    for (i = 0; i < sizeof at; i++) {
        memcpy(&v, request + at[i], 4);
        if (v >= EE_LO && v < EE_HI) {
            v += (unsigned int)ee_mem - EE_LO;
            memcpy(request + at[i], &v, 4);
        }
    }
}
