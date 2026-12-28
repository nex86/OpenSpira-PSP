#!/bin/sh
# Linux: test/build.sh <player's folder> <output file>. Not position independent, because the driver's addresses have 32 bits.
cd "$(dirname "$0")" || exit 1
FLAGS="-O2 -g -std=gnu11 -Wall -Wextra -Wno-sign-compare -fwrapv -fno-strict-aliasing -fno-pie"
# The reference is a copy of the player with five changes: there it differs from this disc's module, whose code was checked:
# - 0x16bc: the left sample of a stereo pair (pan 0x80 in the bank) goes to the left; the player puts it into the middle
# - 0x6290: a track that has ended does not count; the player leaves out as many tracks at the end of the list instead
# - 0x1240: notes use all 48 voices, not only the 24 of the first core
# - 0xae28: the samples of a bank follow a table of offsets whose length is a multiple of four; matters for 17 banks
# - 0x1360: long samples (flag 0x10, music 143 and 149) consist of pieces of 8 KB: the loop address moves on to the next one
mkdir -p "$2.player" || exit 1
cp "$1"/core/*.[ch] "$2.player/"
sed -i -e '/^ *if (!p) p = 0x40;$/d' \
    -e 's/d->use_core1 ? 48 : 24/48/' \
    -e '/^static int song_tick(/,/^}/s/if (!tr->ptr) continue;/if (!tr->ptr) { ntr++; continue; }/' "$2.player/driver.c"
sed -i 's/^            if (v->env <= 0) v->owner = NULL;$/&\
            else if (v->region \&\& (v->region->flags \& 0x10)) {\
                SpuVoice *sv = \&d->spu->v[v->core * 24 + v->idx];\
                if (sv->addr >= sv->lsa \&\& sv->addr < sv->lsa + 0x2000) sv->lsa += 0x2000;\
            }/' "$2.player/driver.c"
sed -i 's/^    size_t so = rb + (size_t)nr \* 0x20;/    size_t so = 32 + ((ni + 3) \& ~3u) * 4 + (size_t)nr * 0x20;/' "$2.player/formats.c"
# Its tables were copied from the modules of a disc; the module's own come from their formulas.
mkdir -p "$2.tables" && python3 -B ../../tools/sound_tables.py "$2.tables/tables.h" || exit 1
gcc $FLAGS -I"$2.player" -c player.c -o "$2.player.o" &&
    objcopy -G player_open -G player_render -G player_close -G player_spu "$2.player.o" || exit 1
gcc $FLAGS -no-pie -I.. -I"$2.tables" -idirafter ../player/core -o "$2" test.c ../driver.c ../iops.c ../player/core/spu2.c "$2.player.o" -lm
