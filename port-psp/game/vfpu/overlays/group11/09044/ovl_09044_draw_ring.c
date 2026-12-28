/* The sparks of a dissolving enemy on the VFPU (see include/vu0_math.h beside this folder). M600 = matrix, which sendRingBank does not keep. */

static inline void drawRingLoop(DissolveSpark *p, int count, PacketWord *work, const void *matrix)
{
    PacketWord *bank = work, *out = bank + 2;
    int n = 0, batch = 0;

    OVL_LOAD_ROWS4(16, 17, 18, 19, matrix);
    VF_LM("6", matrix);
    for (; count > 0; count--, p++) {
        int frame = p->velocity.frame;

        if (frame >= 32) {
            continue;
        }
        ovl_put_rgb_alpha(out, p->position.color.word, (frame < 16 ? frame : 32 - frame) * 8);
        VF_LQ("C700", &p->position);
        VF_LQ("C710", &p->velocity);
        VF("vadd.t C700, C700, C710");
        VF_SQ("C700", &p->position);
        p->velocity.frame = frame + 1;
        VF("vfim.s S720, 0.0625\n\tvscl.t C700, C700, S720");
        OVL_SCREEN_C710();
        OVL_PUT_SCREEN_C710(out + 1);
        out += 2;
        if (++n == 16) {
            sendRingBank(bank, n);
            VF_LM("6", matrix);
            bank = work + (++batch & 1) * 128;
            out = bank + 2;
            n = 0;
        }
    }
    if (n) {
        sendRingBank(bank, n);
    }
}
