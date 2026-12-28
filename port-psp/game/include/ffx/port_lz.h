#ifndef FFX_PORT_LZ_H
#define FFX_PORT_LZ_H

/* The unpacker of sa_lz_c.h without a test at each byte, for as long as the packed data's first part does not end (port). Half of the time
 * that a room takes to load is unpacking. Literals and copies go four bytes at a time; not one byte more than wanted is written, because
 * packed data that is not read yet may follow. */

static inline u8 *port_lz_copy(u8 *out, const u8 *from, int count)
{
    u32 v;

    for (; count >= 4; count -= 4, out += 4, from += 4) {
        __builtin_memcpy(&v, from, 4);
        __builtin_memcpy(out, &v, 4);
    }
    while (count-- > 0) {
        *out++ = *from++;
    }
    return out;
}

/* returns 1 at the end of the data */
static inline int port_lz(SaLzInput *in, u8 **at, const u8 *start, int distanceBits)
{
    const u8 *src = in->src, *limit = in->end ? in->end - 0x80 : (const u8 *)~(uptr)0; /* one code takes 0x7E bytes at most */
    u8 *out = *at;
    int count, end = 0;

    while (src < limit) {
        int code = *src++;

        if (code & 0x80) {
            const u8 *from = out - (((code & ((1 << distanceBits) - 1)) << 8 | *src++) + 1);

            count = ((code & 0x7F) >> distanceBits) + 3;
            for (; from < start && count > 0; count--, from++) {
                *out++ = 0;
            }
            if (out - from >= 4) {
                out = port_lz_copy(out, from, count);
            } else {
                while (count-- > 0) {
                    *out++ = *from++;
                }
            }
        } else if (code >= 0x7E) {
            u8 byte;

            count = *src++;
            if (code == 0x7E) {
                count += 4;
            } else {
                count |= *src++ << 8;
            }
            byte = *src++;
            do {
                *out++ = byte;
            } while (--count != 0);
        } else if (code != 0) {
            out = port_lz_copy(out, src, code);
            src += code;
        } else {
            end = 1;
            break;
        }
    }
    in->src = src;
    *at = out;
    return end;
}

#endif
