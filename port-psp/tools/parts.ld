/* The parts of the program that are loaded when they are needed (src/parts.h): one piece of code and data, with .bss behind it */
SECTIONS
{
    . = 0x0C000000;
    .text : { KEEP(*(.part)) *(.text .text.*) *(.rodata .rodata.*) *(.data .data.* .sdata .sdata.*) . = ALIGN(4); }
    .bss : { *(.bss .bss.* .sbss .sbss.* COMMON) . = ALIGN(4); }
    /DISCARD/ : { *(.reginfo .MIPS.abiflags .pdr .comment .gnu.attributes .mdebug* .eh_frame) }
}
