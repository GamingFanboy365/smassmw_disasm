/* Memory of the Game Boy Advance.  The console's 128 KB work RAM and 64 KB video memory go
   to the large, slow RAM, everything else to the 32 KB of fast RAM.  Its top 2.75 KB are for the
   stacks and the BIOS; if the rest is too large, the linker stops. */
OUTPUT_ARCH(arm)
ENTRY(_start)
MEMORY {
    rom   (rx) : ORIGIN = 0x08000000, LENGTH = 32M
    iwram (rwx): ORIGIN = 0x03000000, LENGTH = 0x7500
    ewram (rw) : ORIGIN = 0x02000000, LENGTH = 256K
}
SECTIONS {
    .text : {
        KEEP(*(.crt0))
        KEEP(*(.save_type))
        *(EXCLUDE_FILE(*fast_*.o) .text EXCLUDE_FILE(*fast_*.o) .text.*)
        *(.cold)
        *(.rodata .rodata.* .glue_7 .glue_7t .ARM.* .init .fini)
        . = ALIGN(4);
    } > rom
    .ewram (NOLOAD) : {
        __ewram_start = .;
        *(.bss.wram) *(.bss.sram) *(.ewram)
        . = ALIGN(4);
        __ewram_end = .;
        *(.not_cleared)
    } > ewram
    __stack_top = 0x03007f00;
    __iwram_load = LOADADDR(.data);
    .data : {
        __iwram_start = .;
        *(.iwram .iwram.*)
        *fast_*.o(.text .text.*)
        *(.data .data.*)
        . = ALIGN(4);
        __iwram_end = .;
    } > iwram AT > rom
    .bss (NOLOAD) : {
        __bss_start = .;
        *(.bss .bss.* COMMON)
        . = ALIGN(4);
        __bss_end = .;
        end = .;
    } > iwram
}
