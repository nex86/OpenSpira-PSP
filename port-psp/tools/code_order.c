/* The slow part of code_order.py: gives each piece of code its place in the instruction cache (two ways of 128 lines of 64 bytes), so that the recorded
 * steps miss as little as possible. A set's misses only depend on the lines that lie in it: a piece is tried at each of the 128 places with the
 * accesses of the lines that are there already, takes the best, and so on until nothing gets better. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define SETS 128
typedef struct { uint32_t time, line; } Access;
typedef struct { Access *a; int n; } List;

/* misses of a set whose accesses are those of both lists, the times rise in each */
static int misses(const List *x, const List *y)
{
    const Access *a = x->a, *ae = a + x->n, *b = y->a, *be = b + y->n;
    uint32_t first = ~0u, second = ~0u; /* the line used last, the one before it */
    int n = 0;

    while (a != ae || b != be) {
        const Access *t = b == be || (a != ae && a->time < b->time) ? a++ : b++;

        if (t->line != first) {
            n += t->line != second;
            second = first;
            first = t->line;
        }
    }
    return n;
}

static void merge(List *to, const List *y)
{
    Access *r = malloc((to->n + y->n + 1) * sizeof *r);
    int i = 0, k = 0, n = 0;

    while (i < to->n || k < y->n)
        r[n++] = k == y->n || (i < to->n && to->a[i].time < y->a[k].time) ? to->a[i++] : y->a[k++];
    free(to->a);
    to->a = r;
    to->n = n;
}

static void take_out(List *from, const List *y) /* y's accesses are all in it */
{
    int i, k = 0, n = 0;

    for (i = 0; i < from->n; i++) {
        if (k < y->n && from->a[i].time == y->a[k].time)
            k++;
        else
            from->a[n++] = from->a[i];
    }
    from->n = n;
}

/* accesses: piece << 16 | line in it; lines: of each piece; order: which piece is placed first; place: the results, >= 0 = where to begin; returns the misses */
int place_code(int pieces, const int *lines, int count, const uint32_t *accesses, const int *order, int *place, int passes, int report(int pass, int misses))
{
    static const List none;
    List set[SETS] = { 0 }, **own = calloc(pieces, sizeof *own);
    int i, k, pass, total = 0;

    for (i = 0; i < pieces; i++)
        own[i] = calloc(SETS, sizeof **own); /* the piece's accesses by set, as if it began at 0 */
    for (k = 0; k < 2; k++) {
        for (i = 0; i < count; i++) {
            List *l = &own[accesses[i] >> 16][(accesses[i] & 0xFFFF) % SETS];

            if (k)
                l->a[l->n] = (Access){ i, accesses[i] };
            l->n++;
        }
        for (i = 0; i < pieces * SETS && !k; i++) {
            List *l = &own[i / SETS][i % SETS];

            l->a = malloc((l->n + 1) * sizeof *l->a);
            l->n = 0;
        }
    }
    for (i = 0; i < pieces; i++) {
        for (k = 0; k < SETS && place[i] >= 0; k++)
            merge(&set[(place[i] + k) % SETS], &own[i][k]);
    }
    for (pass = 0; pass <= passes; pass++) {
        int before = total;

        for (total = k = 0; k < SETS; k++)
            total += misses(&set[k], &none);
        if (report(pass, total) || pass == passes || (pass > 1 && before - total < before / 2000))
            break;
        for (i = 0; i < pieces; i++) {
            const int p = order[i], n = lines[p] < SETS ? lines[p] : SETS;
            int cost[SETS], alone[SETS], s, best = 0;

            for (k = 0; k < n && place[p] >= 0; k++)
                take_out(&set[(place[p] + k) % SETS], &own[p][k]);
#pragma omp parallel for schedule(static)
            for (s = 0; s < SETS; s++)
                alone[s] = misses(&set[s], &none);
#pragma omp parallel for schedule(static)
            for (s = 0; s < SETS; s++) {
                int r, c = 0;

                for (r = 0; r < n; r++)
                    c += own[p][r].n ? misses(&set[(s + r) % SETS], &own[p][r]) - alone[(s + r) % SETS] : 0;
                cost[s] = c;
            }
            best = place[p] >= 0 ? place[p] : 0;
            for (s = 0; s < SETS; s++)
                best = cost[s] < cost[best] ? s : best;
            place[p] = best;
            for (k = 0; k < n; k++)
                merge(&set[(best + k) % SETS], &own[p][k]);
        }
    }
    for (i = 0; i < pieces; i++) {
        for (k = 0; k < SETS; k++)
            free(own[i][k].a);
        free(own[i]);
    }
    for (k = 0; k < SETS; k++)
        free(set[k].a);
    free(own);
    return total;
}
