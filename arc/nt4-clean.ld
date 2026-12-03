OUTPUT_ARCH(mips)
ENTRY(_start)

PHDRS
{
    code PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
    pde PT_LOAD FLAGS(5);
}

SECTIONS
{
    . = 0x80200000;
    .text.entry : { KEEP(*(.text.entry)) } :code =0x25082000
    . = 0x80200100;
    .text.done : { KEEP(*(.text.done)) } :code =0x25082000
    arc_done = pmon_native_done;
    .text : { *(EXCLUDE_FILE (*pmon-keyboard.o *pmon-setup-ide.o *pmon-setup-user*.o) .text .text.*) } :code =0x25082000
    .MIPS.abiflags : { *(.MIPS.abiflags) } :code
    .reginfo : { *(.reginfo) } :code
    ASSERT(. <= 0x80208000, "ARC code overlaps report")
    . = 0x80208000;
    .data : { KEEP(*(.data.report)) *(.data .data.*) } :data
    .rodata : { *(.rodata .rodata.*) } :data
    .bss (NOLOAD) : { *(.bss .bss.*) *(COMMON) } :data
    . = ALIGN(32);
    .pde.text : { *(.pde.text) *pmon-keyboard.o(.text .text.*) *pmon-setup-ide.o(.text .text.*) *pmon-setup-user*.o(.text .text.*) } :pde =0x25082000
    /DISCARD/ : { *(.note.GNU-stack) }
}

ASSERT(_start == 0x80200000 && pmon_native_done == 0x80200100, "PMON entry points moved")
ASSERT(. <= 0x802ff000, "PMON image overlaps M0 resident diagnostic page")
