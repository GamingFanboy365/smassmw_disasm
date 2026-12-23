/* Memory of the Game Boy Advance.  The console's 128 KB work RAM and the sound CPU's
   64 KB go to the large, slow RAM, everything else to the 32 KB of fast RAM. */
OUTPUT_ARCH(arm)
ENTRY(_start)
MEMORY {
    rom   (rx) : ORIGIN = 0x08000000, LENGTH = 32M
    iwram (rwx): ORIGIN = 0x03000000, LENGTH = 0x7a00
    ewram (rw) : ORIGIN = 0x02000000, LENGTH = 256K
    save  (rw) : ORIGIN = 0x0e000000, LENGTH = 32K
}
SECTIONS {
    .text : {
        KEEP(*(.crt0))
        *(EXCLUDE_FILE(*fast_*.o) .text EXCLUDE_FILE(*fast_*.o) .text.*)
        *(.rodata .rodata.* .glue_7 .glue_7t .ARM.* .init .fini)
        . = ALIGN(4);
    } > rom
    .ewram (NOLOAD) : { *(.bss.wram) *(.bss.apu_ram) *(.ewram) } > ewram
    .save (NOLOAD) : { *(.bss.sram) } > save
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
