/* The controller's samples come at the end of each frame, two for one of 1/25 s and one for one of 1/50 s, as many as the game expects
 * (port). On the PS2 they came at each vertical blank; here a frame may take more of them, and the history holds four. */
#include "common.h"
#include "ffx/platform_cd.h"

void pad_next(int last);
void TkUpdateScanControler(void);
void TkScanControler(void);

int pad_step; /* vertical blanks that the current sample stands for: held buttons repeat in real time */

int pad_feed(int wanted, int blanks)
{
    int n = wanted < 2 ? 1 : 2;
    int i;

    for (i = n - 1; i >= 0; i--) {
        pad_step = i != 0 ? 0 : blanks > 12 ? 12 : blanks;
        pad_next(i == 0);
        TkUpdateScanControler();
        TkScanControler();
    }
    return n;
}
