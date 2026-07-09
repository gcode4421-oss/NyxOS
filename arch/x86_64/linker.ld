/*
 * NyxOS Kernel - x86_64 Linker Script
 * Copyright (c) 2024 NyxOS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Places the kernel in higher-half virtual address space.
 * Multiboot2 header must be in the first 32KB of the binary.
 */

ENTRY(_start)

/* Kernel virtual base address (higher half) */
KERNEL_VIRT = 0xFFFFFFFF80100000;
KERNEL_PHYS = 0x00100000;

SECTIONS
{
    /* Start at 1MB physical (standard for multiboot kernels) */
    . = KERNEL_PHYS;

    /* Multiboot header must be within first 32KB */
    .multiboot ALIGN(8) :
    {
        *(.multiboot)
    }

    /* Boot code (identity-mapped, runs before higher-half transition) */
    .text.boot ALIGN(4096) :
    {
        *(.text.boot)
    }

    /* Transition to higher half virtual addresses */
    . += KERNEL_VIRT;

    /* Code section */
    .text ALIGN(4096) : AT(ADDR(.text) - KERNEL_VIRT)
    {
        _text_start = .;
        *(.text)
        *(.text.*)
        _text_end = .;
    }

    /* Read-only data */
    .rodata ALIGN(4096) : AT(ADDR(.rodata) - KERNEL_VIRT)
    {
        _rodata_start = .;
        *(.rodata)
        *(.rodata.*)
        _rodata_end = .;
    }

    /* Initialized data */
    .data ALIGN(4096) : AT(ADDR(.data) - KERNEL_VIRT)
    {
        _data_start = .;
        *(.data)
        *(.data.*)
        _data_end = .;
    }

    /* Uninitialized data (BSS) */
    .bss ALIGN(4096) : AT(ADDR(.bss) - KERNEL_VIRT)
    {
        _bss_start = .;
        *(COMMON)
        *(.bss)
        *(.bss.*)
        _bss_end = .;
    }

    /* AP trampoline code (must be at known physical address) */
    .ap_trampoline 0x8000 : AT(0x8000)
    {
        *(.ap_trampoline)
    }

    /* Discard unwanted sections */
    /DISCARD/ :
    {
        *(.comment)
        *(.note.*)
        *(.eh_frame*)
        *(.note.GNU-stack)
    }

    /* Kernel end symbol */
    _kernel_end = .;
    _kernel_phys_end = _kernel_end - KERNEL_VIRT;
}
