// the firmware's movie decoder (flash0:/kd/mpeg_vsh.prx) and the conversion of its pictures to colors; linked when their modules are loaded
    .set noreorder
#include "pspstub.s"
    STUB_START "sceMpeg",0x40090000,0x00110005
    STUB_FUNC  0x682A619B,sceMpegInit
    STUB_FUNC  0x874624D6,sceMpegFinish
    STUB_FUNC  0xC132E22F,sceMpegQueryMemSize
    STUB_FUNC  0xD8C5F121,sceMpegCreate
    STUB_FUNC  0x606A4649,sceMpegDelete
    STUB_FUNC  0x167AFD9E,sceMpegInitAu
    STUB_FUNC  0x11F95CF1,sceMpegGetAvcNalAu
    STUB_FUNC  0x0E3C2E9D,sceMpegAvcDecode
    STUB_FUNC  0xCF3547A2,sceMpegAvcDecodeDetail2
    STUB_FUNC  0xA780CF7E,sceMpegMallocAvcEsBuf
    STUB_FUNC  0x37295ED8,sceMpegRingbufferConstruct
    STUB_FUNC  0xD7A29F46,sceMpegRingbufferQueryMemSize
    STUB_FUNC  0xB240A59E,sceMpegRingbufferPut
    STUB_FUNC  0xB5F6DC87,sceMpegRingbufferAvailableSize
    STUB_FUNC  0x42560F23,sceMpegRegistStream
    STUB_FUNC  0xFE246728,sceMpegGetAvcAu
    STUB_FUNC  0xA11C7026,sceMpegAvcDecodeMode
    STUB_END
    STUB_START "sceMpegbase",0x40090000,0x00010005
    STUB_FUNC  0x91929A21,sceMpegBaseCscAvc
    STUB_END
    STUB_START "sceAudiocodec",0x40090000,0x00050005
    STUB_FUNC  0x9D3F790C,sceAudiocodecCheckNeedMem
    STUB_FUNC  0x5B37EB1D,sceAudiocodecInit
    STUB_FUNC  0x70A703F8,sceAudiocodecDecode
    STUB_FUNC  0x3A20A200,sceAudiocodecGetEDRAM
    STUB_FUNC  0x29681260,sceAudiocodecReleaseEDRAM
    STUB_END

// scePowerSetClockFrequency has two entries. The SDK's keeps the CPU at 222 MHz while WLAN is on, and says for a program without an SDK version that
// all is well; this one first lifts that limit on every PSP but the first model.
    STUB_START "scePower",0x40010000,0x00010005
    STUB_FUNC  0x469989AD,power_clock_with_wlan
    STUB_END
