/* The drawer of the decomp's overlays/draw_shards.inc.c on the VFPU (see include/vu0_math.h beside this folder). */

static inline void drawShards(const P4Shard *p, Scratch *s)
{
    ShardPacket *out = (ShardPacket *)s->packet;
    int left;

    s->drawn = 0;
    VF_LM("6", &vu0_regs.vf[28]);
    VF_LM("5", &vu0_regs.vf[24]);
    for (left = s->count; left > 0; left--, p++) {
        OpChain10 *bucket;
        s32 depth;

        if (p->life <= 0) {
            continue;
        }
        /* M400 = shard to screen: thread world * effect local * shard */
        VF_LQ("C700", p->mtx[0]);
        VF_LQ("C710", p->mtx[1]);
        VF_LQ("C720", p->mtx[2]);
        VF_LQ("C730", p->mtx[3]);
        VF_IN("S331", p->life);
        VF("vi2f.s S331, S331, 12\n\tvone.s S733\n\tvtfm4.q C300, E500, C730\n\tvtfm4.q C400, E600, C700\n\tvtfm4.q C410, E600, C710\n\tvtfm4.q C420, E600, C720\n\tvtfm4.q C430, E600, C300");
        vu0m_copy(&out->header.dma, s->setup.dma);
        vu0m_copy(&out->header.gif, s->setup.gif);
        vu0m_copy(&out->header.tex0, s->setup.tex0);
        vu0m_copy(&out->header.alpha, s->setup.alpha);
        vu0m_copy(&out->header.clamp, s->setup.clamp);
        /* the original scales the texture coordinate by w after the division, which is 1 */
#define CORNER(i) \
        VF_LQ("C700", p->rel[i]); \
        VF("vone.s S703\n\tvtfm4.q C710, E400, C700"); \
        VF_INV("S720", "S713"); \
        VF("vscl.q C710, C710, S720"); \
        VF_CLAMP4("C710", "C720"); \
        VF_IN("S720", (s32)(p->uv[i] & 0xFFFF)); \
        VF_IN("S721", (s32)(p->uv[i] >> 16)); \
        VF("vi2f.p C720, C720, 12\n\tvone.s S722\n\tvscl.t C720, C720, S713\n\tvzero.s S723\n\tvf2iz.t C710, C710, 4\n\tvzero.s S713"); \
        VF_SQ("C720", &out->vertex[i].stq); \
        VF_SQ("C710", &out->vertex[i].xyzf2); \
        VF_BYTES("C700", "S700", p->col[i]); \
        VF("vmul.s S703, S703, S331\n\tvf2iz.q C700, C700, 0"); \
        VF_SQ("C700", &out->vertex[i].rgbaq)
        CORNER(0);
        CORNER(1);
        CORNER(2);
#undef CORNER
        depth = (s32)(out->vertex[0].xyzf2.w[2] + out->vertex[1].xyzf2.w[2] + out->vertex[2].xyzf2.w[2]) / 0x9000;
        bucket = (OpChain10 *)s->buckets + (depth < 0 ? 0 : depth > 4095 ? 4095 : depth);
#ifdef GFX_BUCKETS
        gfx_bucket_used(bucket); /* gfx_face.h */
#endif
        bucket->last->next = (void *)out;
        bucket->last = (void *)out;
        out->header.dma.chain.next = bucket + 1;
        out++;
        s->drawn++;
    }
    s->packet = (uptr)out;
}
