// import stubs for the player's meboot.prx (psp-build-exports -s kernel/exports.exp) and for MEFIRM.PRX (mefirm/exports.exp)
    .set noreorder
#include "pspstub.s"
    STUB_START "FfxMeBoot",0x40090000,0x00030005
    STUB_FUNC  0x28FD3A20,ffxMeStart
    STUB_FUNC  0xEE106CF0,ffxMeHalt
    STUB_FUNC  0xD9DF6FDE,ffxMeStage
    STUB_END
    STUB_START "OpenSpiraMeFirm",0x40090000,0x00020005
    STUB_FUNC  0x746E155E,meFirmAway
    STUB_FUNC  0xA7534BA4,meFirmBack
    STUB_END
