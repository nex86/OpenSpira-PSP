/* Which figures get new normals in a step (Ch_DrawReserveCalcNorm in chr/ch_1074A8.c), with the function as the port compiles it. On this computer:
 * make test-normals. A figure is asked for at most once in a round, all get their turn, and one alone does, too. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef int32_t s32;
typedef uint32_t u32;
typedef uint64_t u64;
typedef struct Chr { int active; union { u64 raw; } flags; int asked; } Chr;
static Chr g_ChrPool[24], *g_ChrCalcNormCursor;
static s32 g_ChrPoolCount, s_load;
static s32 Sg_GetFuka(int i) { (void)i; return s_load; }
static void Ch_ReserveCalcNorm2(Chr *p) { p->asked++; }
#include "normals_function.h" /* cut out of the prepared source */

static int s_wrong;
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s (figures %d, load %d)\n", __FILE__, __LINE__, #x, figures, (int)s_load); s_wrong++; } } while (0)

int main(void)
{
    static const int counts[] = { 0, 1, 3, 16 }, loads[] = { 0, 100, 300, 420, 461, 499, 500, 2000 };
    unsigned c, l;
    int i, step;

    for (c = 0; c < 4; c++) {
        for (l = 0; l < 8; l++) {
            const int figures = counts[c], room = (500 - loads[l]) / 40 > 1 ? (500 - loads[l]) / 40 : 1, each = room < figures ? room : figures;
            int all = 0, least = 1 << 30, most = 0;

            memset(g_ChrPool, 0, sizeof g_ChrPool);
            g_ChrCalcNormCursor = 0;
            g_ChrPoolCount = 20;
            s_load = loads[l];
            for (i = 0; i < 20; i++) { /* between them: others that are not there, not drawn or that need none */
                g_ChrPool[i].active = i != 5;
                g_ChrPool[i].flags.raw = i == 9 ? 6 : i == 11 ? 1ull << 38 : 0;
            }
            for (i = 0; i < figures; i++) {
                Chr *p = &g_ChrPool[(i * 7 + 3) % 20];

                p->active = 1;
                p->flags.raw = 2 | 1ull << 38;
            }
            for (step = 0; step < 48; step++) {
                int before[20], now = 0;

                for (i = 0; i < 20; i++)
                    before[i] = g_ChrPool[i].asked;
                Ch_DrawReserveCalcNorm();
                for (i = 0; i < 20; i++) {
                    CHECK(g_ChrPool[i].asked - before[i] <= 1);
                    now += g_ChrPool[i].asked - before[i];
                }
                CHECK(now == each);
            }
            for (i = 0; i < 20; i++) {
                int needs = g_ChrPool[i].flags.raw == (2 | 1ull << 38);

                CHECK(needs || !g_ChrPool[i].asked);
                all += g_ChrPool[i].asked;
                if (needs) {
                    least = g_ChrPool[i].asked < least ? g_ChrPool[i].asked : least;
                    most = g_ChrPool[i].asked > most ? g_ChrPool[i].asked : most;
                }
            }
            CHECK(all == 48 * each);
            CHECK(!figures || most - least <= 1 + 48 * each / figures / 4); /* nobody waits for long */
            CHECK(!figures || least > 0);
        }
    }
    printf("normals: %s\n", s_wrong ? "WRONG" : "ok");
    return s_wrong != 0;
}
