/*
 * NyxOS Kernel - ARM64 (AArch64) Boot Entry
 * Copyright (c) 2024 NyxOS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Boot entry point for AArch64 platforms. Handles transition from EL2/EL3
 * to EL1, sets up initial MMU translation tables, and jumps to kmain().
 *
 * Compatible with UEFI boot stub and U-Boot.
 * Expects DTB (Device Tree Blob) address in x0.
 */

#include <asm/assembler.h>

/* Constants */
#define SCTLR_EL1_VAL       0x30C50838      /* MMU off, caches off initially */
#define SCTLR_EL1_MMU       (1 << 0)
#define SCTLR_EL1_C         (1 << 2)
#define SCTLR_EL1_I         (1 << 12)

#define TCR_T0SZ_48BIT      16
#define TCR_T1SZ_48BIT      16
#define TCR_TG0_4K          (0 << 14)
#define TCR_TG1_4K          (2 << 30)
#define TCR_IRGN0_WB        (1 << 8)
#define TCR_ORGN0_WB        (1 << 10)
#define TCR_SH0_INNER       (3 << 12)
#define TCR_IRGN1_WB        (1 << 24)
#define TCR_ORGN1_WB        (1 << 26)
#define TCR_SH1_INNER       (3 << 28)
#define TCR_IPS_48BIT       (5 << 32)

#define MAIR_DEVICE_nGnRnE  0x00
#define MAIR_NORMAL_NC       0x44
#define MAIR_NORMAL_WT       0xBB
#define MAIR_NORMAL_WB       0xFF

#define DESC_VALID          (1 << 0)
#define DESC_TABLE          (1 << 1)
#define DESC_PAGE           (1 << 1)
#define DESC_BLOCK          (0 << 1)
#define DESC_AF             (1 << 10)
#define DESC_SH_INNER       (3 << 8)
#define DESC_AP_RW_EL1      (0 << 6)
#define DESC_AP_RW_ALL      (1 << 6)
#define DESC_UXN            (1 << 54)
#define DESC_PXN            (1 << 53)

#define ATTR_DEVICE         0
#define ATTR_NORMAL_NC      1
#define ATTR_NORMAL_WT      2
#define ATTR_NORMAL_WB      3

#define STACK_SIZE          16384

/* Memory map */
#define PHYS_OFFSET         0x40000000      /* Typical RAM start for QEMU virt */
#define KERNEL_VIRT_BASE    0xFFFF000000000000

/* =============================================================================
 * BSS Section
 * ============================================================================= */
.section .bss
.align 12

/* Page tables - each 4KB aligned */
.global pgd_l0
pgd_l0:
    .space 4096

.global pgd_l1_low
pgd_l1_low:
    .space 4096

.global pgd_l1_high
pgd_l1_high:
    .space 4096

.global pgd_l2_low
pgd_l2_low:
    .space 4096

.global pgd_l2_high
pgd_l2_high:
    .space 4096

/* Boot info structure */
.global boot_info
boot_info:
    .space 256

/* Kernel stack */
.align 16
stack_bottom:
    .space STACK_SIZE
.global stack_top
stack_top:

/* Secondary CPU stacks */
.global smp_stack
smp_stack:
    .space STACK_SIZE * 4     /* Up to 4 CPUs */

/* =============================================================================
 * Boot Code Section
 * ============================================================================= */
.section .text.boot
.global _start

_start:
    /* =====================================================================
     * x0 = DTB address (from U-Boot or UEFI)
     * Determine which CPU we are - only BSP (CPU0) should run boot code
     * ===================================================================== */
    mrs     x1, mpidr_el1
    and     x1, x1, #0xFF
    cbz     x1, .Lbsp
    /* Secondary CPUs spin until released */
.Lsecondary_spin:
    wfe
    b       .Lsecondary_spin

.Lbsp:
    /* Save DTB address */
    mov     x19, x0

    /* =====================================================================
     * Drop to EL1 if running at EL2 or EL3
     * ===================================================================== */
    mrs     x0, CurrentEL
    lsr     x0, x0, #2
    cmp     x0, #3
    b.eq    .Lfrom_el3
    cmp     x0, #2
    b.eq    .Lfrom_el2
    b       .Lfrom_el1          /* Already at EL1 */

.Lfrom_el3:
    /* Configure EL3 -> EL2 transition (Secure Monitor setup) */
    mov     x0, #(0x3 << 18 | 0x1 << 16 | 0x1 << 11 | 0x1 << 10 | 0x1 << 8 | 0x1 << 0)
    msr     scr_el3, x0
    mov     x0, #0x3c9          /* EL2h, D/A/I/F masked */
    msr     spsr_el3, x0
    adr     x0, .Lfrom_el2
    msr     elr_el3, x0
    eret

.Lfrom_el2:
    /* Configure EL2 -> EL1 transition */
    /* HCR_EL2: RW (AArch64 EL1) */
    mov     x0, #(1 << 31)
    msr     hcr_el2, x0

    /* CNTHCTL_EL2: Allow EL1 access to physical timer */
    mrs     x0, cnthctl_el2
    orr     x0, x0, #3
    msr     cnthctl_el2, x0
    msr     cntvoff_el2, xzr

    /* SPSR_EL2: EL1h with interrupts masked */
    mov     x0, #0x3c5          /* EL1h, D/A/I/F masked */
    msr     spsr_el2, x0

    /* SCTLR_EL1: Reset to known state */
    ldr     x0, =SCTLR_EL1_VAL
    msr     sctlr_el1, x0

    /* Return to EL1 */
    adr     x0, .Lfrom_el1
    msr     elr_el2, x0
    eret

.Lfrom_el1:
    /* Now running at EL1 */

    /* =====================================================================
     * Set up stack pointer
     * ===================================================================== */
    adrp    x0, stack_top
    add     x0, x0, :lo12:stack_top
    mov     sp, x0

    /* =====================================================================
     * Enable floating point / SIMD
     * ===================================================================== */
    mov     x0, #(3 << 20)      /* FPEN = 0b11 (no trap) */
    msr     cpacr_el1, x0
    isb

    /* =====================================================================
     * Set up MAIR_EL1 (Memory Attribute Indirection Register)
     * ===================================================================== */
    ldr     x0, =((MAIR_DEVICE_nGnRnE << (ATTR_DEVICE * 8)) | \
                   (MAIR_NORMAL_NC << (ATTR_NORMAL_NC * 8)) | \
                   (MAIR_NORMAL_WT << (ATTR_NORMAL_WT * 8)) | \
                   (MAIR_NORMAL_WB << (ATTR_NORMAL_WB * 8)))
    msr     mair_el1, x0

    /* =====================================================================
     * Set up TCR_EL1 (Translation Control Register)
     * 48-bit VA, 4KB granule, inner-shareable
     * ===================================================================== */
    ldr     x0, =(TCR_T0SZ_48BIT | TCR_T1SZ_48BIT | \
                   TCR_TG0_4K | TCR_TG1_4K | \
                   TCR_IRGN0_WB | TCR_ORGN0_WB | TCR_SH0_INNER | \
                   TCR_IRGN1_WB | TCR_ORGN1_WB | TCR_SH1_INNER | \
                   TCR_IPS_48BIT)
    msr     tcr_el1, x0

    /* =====================================================================
     * Build page tables
     * ===================================================================== */
    bl      build_page_tables

    /* =====================================================================
     * Load TTBR0 and TTBR1
     * ===================================================================== */
    adrp    x0, pgd_l0
    msr     ttbr0_el1, x0       /* Lower addresses (identity map) */
    adrp    x1, pgd_l0
    msr     ttbr1_el1, x1       /* Higher addresses (kernel mapping) */
    isb

    /* =====================================================================
     * Enable MMU and caches
     * ===================================================================== */
    mrs     x0, sctlr_el1
    orr     x0, x0, #SCTLR_EL1_MMU
    orr     x0, x0, #SCTLR_EL1_C
    orr     x0, x0, #SCTLR_EL1_I
    msr     sctlr_el1, x0
    isb

    /* =====================================================================
     * Set up exception vector table
     * ===================================================================== */
    adr     x0, vector_table
    msr     vbar_el1, x0
    isb

    /* =====================================================================
     * Build boot_info structure
     * ===================================================================== */
    mov     x0, x19             /* DTB address */
    bl      build_boot_info

    /* =====================================================================
     * Jump to kernel main
     * ===================================================================== */
    adrp    x0, boot_info
    add     x0, x0, :lo12:boot_info
    mov     x1, x19             /* DTB address as second arg */
    bl      kmain

    /* Should not return */
.Lhalt:
    wfi
    b       .Lhalt

/* =============================================================================
 * Build page tables
 * Identity maps first 1GB and maps kernel at KERNEL_VIRT_BASE
 * Uses 2MB block descriptors
 * ============================================================================= */
build_page_tables:
    stp     x29, x30, [sp, #-16]!

    /* Clear all page tables */
    adrp    x0, pgd_l0
    mov     x1, #(4096 * 5)
    bl      memzero

    /* --- PGD Level 0 --- */
    /* PGD_L0[0] -> PGD_L1_LOW (identity map) */
    adrp    x0, pgd_l0
    adrp    x1, pgd_l1_low
    orr     x1, x1, #(DESC_VALID | DESC_TABLE)
    str     x1, [x0]

    /* PGD_L0[256] -> PGD_L1_HIGH (kernel at 0xFFFF000000000000) */
    adrp    x0, pgd_l0
    adrp    x1, pgd_l1_high
    orr     x1, x1, #(DESC_VALID | DESC_TABLE)
    str     x1, [x0, #(256 * 8)]

    /* --- PGD Level 1 (Low) --- */
    /* PGD_L1_LOW[0] -> PGD_L2_LOW */
    adrp    x0, pgd_l1_low
    adrp    x1, pgd_l2_low
    orr     x1, x1, #(DESC_VALID | DESC_TABLE)
    str     x1, [x0]

    /* --- PGD Level 1 (High) --- */
    /* PGD_L1_HIGH[0] -> PGD_L2_HIGH */
    adrp    x0, pgd_l1_high
    adrp    x1, pgd_l2_high
    orr     x1, x1, #(DESC_VALID | DESC_TABLE)
    str     x1, [x0]

    /* --- PGD Level 2 (Low) - Identity map first 1GB using 2MB blocks --- */
    adrp    x0, pgd_l2_low
    mov     x2, #0              /* Physical address counter */
    ldr     x3, =((ATTR_NORMAL_WB << 2) | DESC_AF | DESC_SH_INNER | \
                   DESC_AP_RW_EL1 | DESC_VALID | DESC_BLOCK | DESC_UXN)
    mov     x4, #512            /* 512 x 2MB = 1GB */

.Lmap_low:
    orr     x1, x2, x3
    str     x1, [x0], #8
    add     x2, x2, #(1 << 21)  /* Next 2MB block */
    subs    x4, x4, #1
    b.ne    .Lmap_low

    /* --- PGD Level 2 (High) - Map kernel virtual to physical --- */
    adrp    x0, pgd_l2_high
    mov     x2, #0              /* Physical address starts at 0 */
    ldr     x3, =((ATTR_NORMAL_WB << 2) | DESC_AF | DESC_SH_INNER | \
                   DESC_AP_RW_EL1 | DESC_VALID | DESC_BLOCK | DESC_PXN)
    mov     x4, #512

.Lmap_high:
    orr     x1, x2, x3
    str     x1, [x0], #8
    add     x2, x2, #(1 << 21)
    subs    x4, x4, #1
    b.ne    .Lmap_high

    ldp     x29, x30, [sp], #16
    ret

/* =============================================================================
 * Build boot_info structure
 * x0 = DTB physical address
 * ============================================================================= */
build_boot_info:
    stp     x29, x30, [sp, #-16]!
    mov     x19, x0

    adrp    x1, boot_info
    add     x1, x1, :lo12:boot_info

    /* Zero the structure */
    mov     x2, #256
    mov     x0, x1
    bl      memzero

    adrp    x1, boot_info
    add     x1, x1, :lo12:boot_info

    /* Magic: "NYXB" = 0x4E595842 */
    ldr     w0, =0x4E595842
    str     w0, [x1, #0]

    /* Version */
    mov     w0, #1
    str     w0, [x1, #4]

    /* DTB address */
    str     x19, [x1, #56]

    /* CPU count (1 for now, parsed from DTB later) */
    mov     w0, #0
    str     w0, [x1, #60]       /* Boot CPU */
    mov     w0, #1
    str     w0, [x1, #64]       /* Num CPUs */

    ldp     x29, x30, [sp], #16
    ret

/* =============================================================================
 * memzero - Zero a block of memory
 * x0 = address, x1 = size
 * ============================================================================= */
memzero:
    cbz     x1, .Lzero_done
    strb    wzr, [x0], #1
    subs    x1, x1, #1
    b.ne    memzero
.Lzero_done:
    ret

/* =============================================================================
 * Exception Vector Table (AArch64)
 * Each entry must be 128 bytes (32 instructions) apart
 * ============================================================================= */
.align 11
.global vector_table
vector_table:
    /* Current EL with SP0 */
    .align 7
    b       el1_sync_sp0        /* Synchronous */
    .align 7
    b       el1_irq_sp0         /* IRQ/vIRQ */
    .align 7
    b       el1_fiq_sp0         /* FIQ/vFIQ */
    .align 7
    b       el1_serror_sp0      /* SError/vSError */

    /* Current EL with SPx */
    .align 7
    b       el1_sync_spx        /* Synchronous */
    .align 7
    b       el1_irq_spx         /* IRQ/vIRQ */
    .align 7
    b       el1_fiq_spx         /* FIQ/vFIQ */
    .align 7
    b       el1_serror_spx      /* SError/vSError */

    /* Lower EL using AArch64 */
    .align 7
    b       el0_sync_64         /* Synchronous */
    .align 7
    b       el0_irq_64          /* IRQ/vIRQ */
    .align 7
    b       el0_fiq_64          /* FIQ/vFIQ */
    .align 7
    b       el0_serror_64       /* SError/vSError */

    /* Lower EL using AArch32 */
    .align 7
    b       el0_sync_32         /* Synchronous */
    .align 7
    b       el0_irq_32          /* IRQ/vIRQ */
    .align 7
    b       el0_fiq_32          /* FIQ/vFIQ */
    .align 7
    b       el0_serror_32       /* SError/vSError */

/* =============================================================================
 * Exception Handlers
 * ============================================================================= */

/* Macro to save registers */
.macro SAVE_REGS
    sub     sp, sp, #(34 * 8)
    stp     x0, x1, [sp, #(0 * 8)]
    stp     x2, x3, [sp, #(2 * 8)]
    stp     x4, x5, [sp, #(4 * 8)]
    stp     x6, x7, [sp, #(6 * 8)]
    stp     x8, x9, [sp, #(8 * 8)]
    stp     x10, x11, [sp, #(10 * 8)]
    stp     x12, x13, [sp, #(12 * 8)]
    stp     x14, x15, [sp, #(14 * 8)]
    stp     x16, x17, [sp, #(16 * 8)]
    stp     x18, x19, [sp, #(18 * 8)]
    stp     x20, x21, [sp, #(20 * 8)]
    stp     x22, x23, [sp, #(22 * 8)]
    stp     x24, x25, [sp, #(24 * 8)]
    stp     x26, x27, [sp, #(26 * 8)]
    stp     x28, x29, [sp, #(28 * 8)]
    mrs     x0, elr_el1
    mrs     x1, spsr_el1
    stp     x30, x0, [sp, #(30 * 8)]
    str     x1, [sp, #(32 * 8)]
    add     x0, sp, #(34 * 8)
    str     x0, [sp, #(33 * 8)]  /* Save original SP */
.endm

/* Macro to restore registers */
.macro RESTORE_REGS
    ldr     x0, [sp, #(32 * 8)]
    msr     spsr_el1, x0
    ldp     x0, x1, [sp, #(30 * 8)]
    msr     elr_el1, x1
    mov     x1, x0
    ldp     x0, x1, [sp, #(0 * 8)]
    stp     x2, x3, [sp, #(2 * 8)]
    ldp     x2, x3, [sp, #(2 * 8)]
    ldp     x4, x5, [sp, #(4 * 8)]
    ldp     x6, x7, [sp, #(6 * 8)]
    ldp     x8, x9, [sp, #(8 * 8)]
    ldp     x10, x11, [sp, #(10 * 8)]
    ldp     x12, x13, [sp, #(12 * 8)]
    ldp     x14, x15, [sp, #(14 * 8)]
    ldp     x16, x17, [sp, #(16 * 8)]
    ldp     x18, x19, [sp, #(18 * 8)]
    ldp     x20, x21, [sp, #(20 * 8)]
    ldp     x22, x23, [sp, #(22 * 8)]
    ldp     x24, x25, [sp, #(24 * 8)]
    ldp     x26, x27, [sp, #(26 * 8)]
    ldp     x28, x29, [sp, #(28 * 8)]
    ldr     x30, [sp, #(30 * 8)]
    add     sp, sp, #(34 * 8)
.endm

/* EL1 exception handlers (kernel exceptions) */
el1_sync_sp0:
el1_sync_spx:
    SAVE_REGS
    mrs     x0, esr_el1
    mrs     x1, elr_el1
    mrs     x2, far_el1
    mov     x3, sp
    bl      arm64_sync_handler
    RESTORE_REGS
    eret

el1_irq_sp0:
el1_irq_spx:
    SAVE_REGS
    mov     x0, sp
    bl      arm64_irq_handler
    RESTORE_REGS
    eret

el1_fiq_sp0:
el1_fiq_spx:
    SAVE_REGS
    mov     x0, sp
    bl      arm64_fiq_handler
    RESTORE_REGS
    eret

el1_serror_sp0:
el1_serror_spx:
    SAVE_REGS
    mov     x0, sp
    bl      arm64_serror_handler
    RESTORE_REGS
    eret

/* EL0 exception handlers (user exceptions) */
el0_sync_64:
    SAVE_REGS
    mrs     x0, esr_el1
    mrs     x1, elr_el1
    mrs     x2, far_el1
    mov     x3, sp
    bl      arm64_syscall_handler
    RESTORE_REGS
    eret

el0_irq_64:
    SAVE_REGS
    mov     x0, sp
    bl      arm64_irq_handler
    RESTORE_REGS
    eret

el0_fiq_64:
    SAVE_REGS
    mov     x0, sp
    bl      arm64_fiq_handler
    RESTORE_REGS
    eret

el0_serror_64:
    SAVE_REGS
    mov     x0, sp
    bl      arm64_serror_handler
    RESTORE_REGS
    eret

/* AArch32 lower EL handlers (for 32-bit compat) */
el0_sync_32:
el0_irq_32:
el0_fiq_32:
el0_serror_32:
    /* 32-bit userspace not supported in initial release */
    b       .

/* =============================================================================
 * Secondary CPU entry point (called from C code via PSCI)
 * ============================================================================= */
.global secondary_cpu_entry
secondary_cpu_entry:
    /* Get CPU ID */
    mrs     x0, mpidr_el1
    and     x0, x0, #0xFF

    /* Set up stack for this CPU */
    adrp    x1, smp_stack
    add     x1, x1, :lo12:smp_stack
    add     x2, x0, #1
    mov     x3, #STACK_SIZE
    mul     x2, x2, x3
    add     sp, x1, x2

    /* Enable MMU (same page tables) */
    ldr     x1, =((MAIR_DEVICE_nGnRnE << (ATTR_DEVICE * 8)) | \
                   (MAIR_NORMAL_NC << (ATTR_NORMAL_NC * 8)) | \
                   (MAIR_NORMAL_WT << (ATTR_NORMAL_WT * 8)) | \
                   (MAIR_NORMAL_WB << (ATTR_NORMAL_WB * 8)))
    msr     mair_el1, x1

    ldr     x1, =(TCR_T0SZ_48BIT | TCR_T1SZ_48BIT | \
                   TCR_TG0_4K | TCR_TG1_4K | \
                   TCR_IRGN0_WB | TCR_ORGN0_WB | TCR_SH0_INNER | \
                   TCR_IRGN1_WB | TCR_ORGN1_WB | TCR_SH1_INNER | \
                   TCR_IPS_48BIT)
    msr     tcr_el1, x1

    adrp    x1, pgd_l0
    msr     ttbr0_el1, x1
    msr     ttbr1_el1, x1
    isb

    mrs     x1, sctlr_el1
    orr     x1, x1, #(SCTLR_EL1_MMU | SCTLR_EL1_C | SCTLR_EL1_I)
    msr     sctlr_el1, x1
    isb

    /* Set up vector table */
    adr     x1, vector_table
    msr     vbar_el1, x1
    isb

    /* Enable FP/SIMD */
    mov     x1, #(3 << 20)
    msr     cpacr_el1, x1
    isb

    /* Call C code */
    bl      secondary_cpu_init
    b       .
