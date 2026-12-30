ENTRY(_patch_entry)
SECTIONS {
    . = 0x00038800;
    .text 0x00038800 : {
        KEEP(*(.text.entry))
        *(.text .text.*)
        *(.rodata .rodata.*)
    }
    /DISCARD/ : {
        *(.note.*)
        *(.comment)
        *(.ARM.*)
        *(.interp)
        *(.dyn*)
        *(.gnu.*)
    }
}
