/*
 * NyxOS Kernel - Architecture Abstraction Header
 * Copyright (c) 2024 NyxOS Contributors
 * SPDX-License-Identifier: MIT
 */

#ifndef _NYXOS_ARCH_H
#define _NYXOS_ARCH_H

#include "types.h"

/* Architecture identification */
#if defined(__x86_64__) || defined(_M_X64)
    #define ARCH_NAME           "x86_64"
    #define ARCH_X86_64         1
    #define ARCH_BITS           64
#elif defined(__i386__) || defined(_M_IX86)
    #define ARCH_NAME           "x86"
    #define ARCH_X86            1
    #define ARCH_BITS           32
#elif defined(__aarch64__) || defined(_M_ARM64)
    #define ARCH_NAME           "arm64"
    #define ARCH_ARM64          1
    #define ARCH_BITS           64
#elif defined(__arm__)
    #if defined(__ARM_ARCH_7A__) || defined(__ARM_ARCH_7R__)
        #define ARCH_NAME       "armv7"
        #define ARCH_ARMV7      1
    #elif defined(__ARM_ARCH_8A__)
        #define ARCH_NAME       "armv8"
        #define ARCH_ARMV8      1
    #else
        #define ARCH_NAME       "arm32"
        #define ARCH_ARM32      1
    #endif
    #define ARCH_BITS           32
#else
    #error "Unsupported architecture"
#endif

/* x86 specific definitions */
#if defined(ARCH_X86_64) || defined(ARCH_X86)

/* GDT segment selectors */
#define GDT_NULL_SEL           0x00
#define GDT_KCODE_SEL          0x08
#define GDT_KDATA_SEL          0x10
#define GDT_UCODE_SEL          0x18
#define GDT_UDATA_SEL          0x20
#define GDT_TSS_SEL            0x28
#define GDT_ENTRIES            7

/* IDT vectors */
#define IDT_DIVIDE_ERROR       0
#define IDT_DEBUG              1
#define IDT_NMI                2
#define IDT_BREAKPOINT         3
#define IDT_OVERFLOW           4
#define IDT_BOUND_RANGE        5
#define IDT_INVALID_OPCODE     6
#define IDT_DEVICE_NA          7
#define IDT_DOUBLE_FAULT       8
#define IDT_INVALID_TSS        10
#define IDT_SEG_NOT_PRESENT    11
#define IDT_STACK_FAULT        12
#define IDT_GPF                13
#define IDT_PAGE_FAULT         14
#define IDT_X87_FPE            16
#define IDT_ALIGNMENT          17
#define IDT_MACHINE_CHECK      18
#define IDT_SIMD_FPE           19
#define IDT_VIRT_EXCEPTION     20
#define IDT_SECURITY           30

/* IRQ vectors (remapped) */
#define IRQ_BASE               32
#define IRQ_TIMER              (IRQ_BASE + 0)
#define IRQ_KEYBOARD           (IRQ_BASE + 1)
#define IRQ_CASCADE            (IRQ_BASE + 2)
#define IRQ_COM2               (IRQ_BASE + 3)
#define IRQ_COM1               (IRQ_BASE + 4)
#define IRQ_LPT2               (IRQ_BASE + 5)
#define IRQ_FLOPPY             (IRQ_BASE + 6)
#define IRQ_LPT1               (IRQ_BASE + 7)
#define IRQ_CMOS_RTC           (IRQ_BASE + 8)
#define IRQ_MOUSE              (IRQ_BASE + 12)
#define IRQ_FPU                (IRQ_BASE + 13)
#define IRQ_ATA_PRIMARY        (IRQ_BASE + 14)
#define IRQ_ATA_SECONDARY      (IRQ_BASE + 15)

/* Syscall vector */
#define SYSCALL_VECTOR         0x80

/* PIC ports */
#define PIC1_CMD               0x20
#define PIC1_DATA              0x21
#define PIC2_CMD               0xA0
#define PIC2_DATA              0xA1

/* I/O port addresses */
#define PORT_PIT_CH0           0x40
#define PORT_PIT_CMD           0x43
#define PORT_KBD_DATA          0x60
#define PORT_KBD_STATUS        0x64
#define PORT_VGA_CRTC          0x3D4
#define PORT_VGA_DATA          0x3D5
#define PORT_SERIAL1           0x3F8
#define PORT_SERIAL2           0x2F8

/* CR0 flags */
#define CR0_PE                 BIT(0)
#define CR0_MP                 BIT(1)
#define CR0_EM                 BIT(2)
#define CR0_TS                 BIT(3)
#define CR0_ET                 BIT(4)
#define CR0_NE                 BIT(5)
#define CR0_WP                 BIT(16)
#define CR0_AM                 BIT(18)
#define CR0_NW                 BIT(29)
#define CR0_CD                 BIT(30)
#define CR0_PG                 BIT(31)

/* CR4 flags */
#define CR4_PSE                BIT(4)
#define CR4_PAE                BIT(5)
#define CR4_PGE                BIT(7)
#define CR4_OSFXSR             BIT(9)
#define CR4_OSXMMEXCPT         BIT(10)
#define CR4_FSGSBASE           BIT(16)

/* EFER MSR */
#define MSR_EFER               0xC0000080
#define EFER_SCE               BIT(0)
#define EFER_LME               BIT(8)
#define EFER_NXE               BIT(11)

/* Page table entry flags */
#define PTE_PRESENT            BIT(0)
#define PTE_WRITABLE           BIT(1)
#define PTE_USER               BIT(2)
#define PTE_PWT                BIT(3)
#define PTE_PCD                BIT(4)
#define PTE_ACCESSED           BIT(5)
#define PTE_DIRTY              BIT(6)
#define PTE_HUGE               BIT(7)
#define PTE_GLOBAL             BIT(8)
#define PTE_NX                 BIT(63)

/* Register context for x86_64 */
typedef struct PACKED {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;
    uint64_t int_no, err_code;
    uint64_t rip, cs, rflags, rsp, ss;
} irq_context_t;

/* GDT entry */
typedef struct PACKED {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t  base_mid;
    uint8_t  access;
    uint8_t  granularity;
    uint8_t  base_high;
} gdt_entry_t;

/* GDT pointer */
typedef struct PACKED {
    uint16_t limit;
    uint64_t base;
} gdt_ptr_t;

/* IDT entry */
typedef struct PACKED {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t  ist;
    uint8_t  type_attr;
    uint16_t offset_mid;
    uint32_t offset_high;
    uint32_t zero;
} idt_entry_t;

/* IDT pointer */
typedef struct PACKED {
    uint16_t limit;
    uint64_t base;
} idt_ptr_t;

/* TSS (64-bit) */
typedef struct PACKED {
    uint32_t reserved0;
    uint64_t rsp0;
    uint64_t rsp1;
    uint64_t rsp2;
    uint64_t reserved1;
    uint64_t ist1;
    uint64_t ist2;
    uint64_t ist3;
    uint64_t ist4;
    uint64_t ist5;
    uint64_t ist6;
    uint64_t ist7;
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iopb;
} tss_t;

#endif /* x86/x86_64 */

/* ARM64 specific definitions */
#if defined(ARCH_ARM64)

/* Exception levels */
#define EL0                     0   /* User */
#define EL1                     1   /* Kernel */
#define EL2                     2   /* Hypervisor */
#define EL3                     3   /* Secure monitor */

/* ARM64 system registers */
#define SCTLR_EL1_MMU          BIT(0)
#define SCTLR_EL1_CACHE        BIT(2)
#define SCTLR_EL1_ICACHE       BIT(12)

/* Translation table descriptors */
#define ARM64_DESC_VALID        BIT(0)
#define ARM64_DESC_TABLE        BIT(1)
#define ARM64_DESC_PAGE         BIT(1)
#define ARM64_DESC_BLOCK        0
#define ARM64_AF                BIT(10)
#define ARM64_SH_INNER         (3ULL << 8)
#define ARM64_ATTR_IDX(n)      ((uint64_t)(n) << 2)
#define ARM64_AP_RW_EL1        (0ULL << 6)
#define ARM64_AP_RW_ALL        (1ULL << 6)
#define ARM64_AP_RO_EL1        (2ULL << 6)
#define ARM64_AP_RO_ALL        (3ULL << 6)
#define ARM64_PXN              BIT(53)
#define ARM64_UXN              BIT(54)

/* GIC (Generic Interrupt Controller) */
#define GICD_BASE               0x08000000UL
#define GICC_BASE               0x08010000UL

/* Exception vector table size */
#define ARM64_VECTOR_TABLE_SIZE 2048

/* Register context for ARM64 */
typedef struct {
    uint64_t x[31];     /* X0-X30 */
    uint64_t sp;
    uint64_t pc;
    uint64_t pstate;
    uint64_t spsr_el1;
    uint64_t elr_el1;
    uint64_t esr_el1;
    uint64_t far_el1;
} irq_context_t;

#endif /* ARM64 */

/* Architecture-independent interrupt handler type */
typedef void (*irq_handler_t)(irq_context_t *ctx, void *data);

/* IRQ management */
int irq_register(int irq, irq_handler_t handler, void *data, const char *name);
int irq_unregister(int irq);
void irq_enable(int irq);
void irq_disable(int irq);

/* CPU information */
typedef struct {
    char vendor[16];
    char model[64];
    uint32_t family;
    uint32_t model_id;
    uint32_t stepping;
    uint32_t features;
    uint32_t features_ext;
    uint32_t max_cpus;
    uint32_t cache_line_size;
    uint64_t tsc_frequency;
} cpu_info_t;

void cpu_detect(cpu_info_t *info);

/* Feature bits */
#define CPU_FEATURE_FPU         BIT(0)
#define CPU_FEATURE_SSE         BIT(1)
#define CPU_FEATURE_SSE2        BIT(2)
#define CPU_FEATURE_SSE3        BIT(3)
#define CPU_FEATURE_AVX         BIT(4)
#define CPU_FEATURE_AVX2        BIT(5)
#define CPU_FEATURE_APIC        BIT(6)
#define CPU_FEATURE_PAE         BIT(7)
#define CPU_FEATURE_NX          BIT(8)
#define CPU_FEATURE_LONG_MODE   BIT(9)

#endif /* _NYXOS_ARCH_H */
