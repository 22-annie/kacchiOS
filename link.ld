/* link.ld - Linker script */
OUTPUT_FORMAT(elf32-i386)
ENTRY(start)

PHDRS {
    text   PT_LOAD FLAGS(5);   /* PF_R | PF_X */
    rodata PT_LOAD FLAGS(4);   /* PF_R */
    data   PT_LOAD FLAGS(6);   /* PF_R | PF_W */
}

SECTIONS {
    . = 1M;

    .text ALIGN(4096) : {
        *(.multiboot)
        *(.text*)
    } :text

    .rodata ALIGN(4096) : {
        *(.rodata*)
    } :rodata

    .data ALIGN(4096) : {
        *(.data*)
    } :data

    .bss : {
        __bss_start = .;
        *(COMMON)
        *(.bss*)
        __bss_end = .;
    } :data

    /* Future: Students will use memory beyond this point */
    . = ALIGN(4096);
    __kernel_end = .;
}
