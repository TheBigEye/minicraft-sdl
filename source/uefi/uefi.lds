/*
 * uefi.lds - PE/COFF layout for the x86_64 UEFI application.
 *
 * Used only by the ld.lld link strategy (see config/bare/Makefile). The
 * preferred strategy is clang --target=x86_64-unknown-uefi, which knows the
 * EFI_APPLICATION subsystem and entry conventions and needs no script; this
 * script exists so a bare ld.lld can produce the same image.
 *
 * An EFI application is a plain PE/COFF .efi: one or more loadable sections,
 * subsystem IMAGE_SUBSYSTEM_EFI_APPLICATION (10), and an entry point that the
 * firmware calls as efi_main(image_handle, system_table).
 */
ENTRY(efi_main)

SECTIONS
{
    . = 0x0;

    .text : {
        *(.text .text.*)
        *(.rodata .rodata.*)
    }

    .data : {
        *(.data .data.*)
        *(.sdata .sdata.*)
    }

    .bss : {
        *(.bss .bss.*)
        *(.sbss .sbss.*)
        *(COMMON)
    }

    /DISCARD/ : {
        *(.comment)
        *(.note .note.*)
        *(.eh_frame .eh_frame.*)
    }
}
