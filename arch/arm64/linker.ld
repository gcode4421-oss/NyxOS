/*
 * NyxOS Kernel - ARM64 Linker Script
 * Copyright (c) 2024 NyxOS Contributors
 * SPDX-License-Identifier: MIT
 */

ENTRY(_start)

KERNEL_VIRT_BASE = 0xFFFF000000000000;
KERNEL_PHYS_BASE = 0x40080000;

SECTIONS
{
    . = KERNEL_PHYS_BASE;

    /* Boot code (runs with MMU off initially) */
    .text.boot ALIGN(4096) :
    {
        _boot_start = .;
        *(.text.boot)
        _boot_end = .;
    }

    /* Transition to virtual addresses */
    . += KERNEL_VIRT_BASE;

    .text ALIGN(4096) : AT(ADDR(.text) - KERNEL_VIRT_BASE)
    {
        _text_start = .;
        *(.text)
        *(.text.*)
        _text_end = .;
    }

    .rodata ALIGN(4096) : AT(ADDR(.rodata) - KERNEL_VIRT_BASE)
    {
        _rodata_start = .;
        *(.rodata)
        *(.rodata.*)
        _rodata_end = .;
    }

    .data ALIGN(4096) : AT(ADDR(.data) - KERNEL_VIRT_BASE)
    {
        _data_start = .;
        *(.data)
        *(.data.*)
        _data_end = .;
    }

    .bss ALIGN(4096) : AT(ADDR(.bss) - KERNEL_VIRT_BASE)
    {
        _bss_start = .;
        *(.bss)
        *(.bss.*)
        *(COMMON)
        _bss_end = .;
    }

    _kernel_end = .;
    _kernel_phys_end = _kernel_end - KERNEL_VIRT_BASE;

    /DISCARD/ :
    {
        *(.comment)
        *(.note.*)
        *(.eh_frame*)
    }
}
