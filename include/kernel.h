/*
 * NyxOS Kernel - Main Kernel Header
 * Copyright (c) 2024 NyxOS Contributors
 * SPDX-License-Identifier: MIT
 */

#ifndef _NYXOS_KERNEL_H
#define _NYXOS_KERNEL_H

#include "types.h"

/* Kernel version information */
#define NYXOS_NAME              "mrorr OS"
#define NYXOS_VERSION_MAJOR     0
#define NYXOS_VERSION_MINOR     1
#define NYXOS_VERSION_PATCH     0
#define NYXOS_VERSION_SUFFIX    "-alpha"
#define NYXOS_VERSION_STRING    "0.1.0-alpha"
#define NYXOS_CODENAME          "Genesis"

/* Memory budget constants (in bytes) */
#define KERNEL_CORE_BUDGET      (16UL * 1024 * 1024)
#define VFS_BUDGET              (8UL * 1024 * 1024)
#define DRIVER_BUDGET           (16UL * 1024 * 1024)
#define SHELL_BUDGET            (4UL * 1024 * 1024)
#define PKG_BUDGET              (8UL * 1024 * 1024)
#define NETWORK_BUDGET          (16UL * 1024 * 1024)
#define ALLOCATOR_BUDGET        (8UL * 1024 * 1024)
#define KSTACK_BUDGET           (16UL * 1024 * 1024)
#define BUFFER_BUDGET           (32UL * 1024 * 1024)
#define KERNEL_TOTAL_BUDGET     (124UL * 1024 * 1024)
#define USER_RESERVE            (76UL * 1024 * 1024)
#define TOTAL_RAM_BUDGET        (200UL * 1024 * 1024)

/* Process limits */
#define MAX_PROCESSES           4096
#define MAX_THREADS_PER_PROC    256
#define MAX_OPEN_FILES          1024
#define KERNEL_STACK_SIZE       (16 * 1024)
#define USER_STACK_SIZE         (64 * 1024)

/* Scheduler constants */
#define SCHED_TIMESLICE_MS      10
#define SCHED_GAMING_TIMESLICE  2
#define SCHED_MAX_PRIORITY      140
#define SCHED_DEFAULT_PRIORITY  20
#define SCHED_HIGH_PRIORITY     0
#define SCHED_LOW_PRIORITY      139

/* Timer constants */
#define TIMER_HZ                1000    /* 1ms resolution */
#define PIT_FREQUENCY          1193182

/* Forward declarations */
struct process;
struct thread;
struct vfs_mount;
struct vfs_inode;
struct vfs_file;
struct device;
struct driver;

/* Kernel print functions */
void kprintf(const char *fmt, ...);
void kpanic(const char *fmt, ...) NORETURN;
void klog(int level, const char *subsys, const char *fmt, ...);

/* Log levels */
#define KLOG_EMERG              0
#define KLOG_ALERT              1
#define KLOG_CRIT               2
#define KLOG_ERR                3
#define KLOG_WARN               4
#define KLOG_NOTICE             5
#define KLOG_INFO               6
#define KLOG_DEBUG              7

/* Architecture-specific initialization */
void arch_init(void);
void arch_cpu_init(void);
void arch_mm_init(void);
void arch_irq_init(void);
void arch_timer_init(void);

/* Memory management */
void *kmalloc(size_t size);
void *kcalloc(size_t count, size_t size);
void *krealloc(void *ptr, size_t size);
void kfree(void *ptr);
void *kmalloc_aligned(size_t size, size_t alignment);

/* Physical memory management */
int pmm_init(phys_addr_t start, size_t size);
phys_addr_t pmm_alloc_page(void);
phys_addr_t pmm_alloc_pages(size_t count);
void pmm_free_page(phys_addr_t addr);
void pmm_free_pages(phys_addr_t addr, size_t count);
size_t pmm_get_free_pages(void);
size_t pmm_get_total_pages(void);

/* Virtual memory management */
int vmm_init(void);
int vmm_map_page(virt_addr_t virt, phys_addr_t phys, uint32_t flags);
int vmm_unmap_page(virt_addr_t virt);
phys_addr_t vmm_get_physical(virt_addr_t virt);

/* Page table flags */
#define VMM_PRESENT             BIT(0)
#define VMM_WRITABLE            BIT(1)
#define VMM_USER                BIT(2)
#define VMM_NOCACHE             BIT(4)
#define VMM_NX                  BIT(63)

/* Process management */
struct process *process_create(const char *name);
int process_destroy(struct process *proc);
void process_yield(void);
struct process *process_current(void);

/* Scheduler */
void scheduler_init(void);
void scheduler_tick(void);
void scheduler_schedule(void);
void scheduler_add_thread(struct thread *t);
void scheduler_remove_thread(struct thread *t);
void scheduler_set_gaming_mode(int enable);

/* I/O port access (x86) */
static inline void outb(uint16_t port, uint8_t val)
{
#if defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("outb %0, %1" : : "a"(val), "Nd"(port));
#endif
}

static inline uint8_t inb(uint16_t port)
{
    uint8_t ret = 0;
#if defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("inb %1, %0" : "=a"(ret) : "Nd"(port));
#endif
    return ret;
}

static inline void outw(uint16_t port, uint16_t val)
{
#if defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("outw %0, %1" : : "a"(val), "Nd"(port));
#endif
}

static inline uint16_t inw(uint16_t port)
{
    uint16_t ret = 0;
#if defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("inw %1, %0" : "=a"(ret) : "Nd"(port));
#endif
    return ret;
}

static inline void outl(uint16_t port, uint32_t val)
{
#if defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("outl %0, %1" : : "a"(val), "Nd"(port));
#endif
}

static inline uint32_t inl(uint16_t port)
{
    uint32_t ret = 0;
#if defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("inl %1, %0" : "=a"(ret) : "Nd"(port));
#endif
    return ret;
}

static inline void io_wait(void)
{
#if defined(__x86_64__) || defined(__i386__)
    outb(0x80, 0);
#endif
}

/* Interrupt control */
static inline void cli(void)
{
#if defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("cli");
#elif defined(__aarch64__)
    __asm__ volatile("msr daifset, #2");
#endif
}

static inline void sti(void)
{
#if defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("sti");
#elif defined(__aarch64__)
    __asm__ volatile("msr daifclr, #2");
#endif
}

static inline uint64_t save_flags(void)
{
    uint64_t flags;
#if defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("pushf; pop %0" : "=r"(flags));
#elif defined(__aarch64__)
    __asm__ volatile("mrs %0, daif" : "=r"(flags));
#else
    flags = 0;
#endif
    return flags;
}

static inline void restore_flags(uint64_t flags)
{
#if defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("push %0; popf" : : "r"(flags) : "flags");
#elif defined(__aarch64__)
    __asm__ volatile("msr daif, %0" : : "r"(flags));
#else
    (void)flags;
#endif
}

/* Memory barriers */
static inline void mb(void)
{
#if defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("mfence" ::: "memory");
#elif defined(__aarch64__)
    __asm__ volatile("dmb sy" ::: "memory");
#endif
}

static inline void rmb(void)
{
#if defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("lfence" ::: "memory");
#elif defined(__aarch64__)
    __asm__ volatile("dmb ld" ::: "memory");
#endif
}

static inline void wmb(void)
{
#if defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("sfence" ::: "memory");
#elif defined(__aarch64__)
    __asm__ volatile("dmb st" ::: "memory");
#endif
}

/* Spinlock */
typedef struct {
    volatile uint32_t lock;
    const char *name;
    const char *file;
    int line;
} spinlock_t;

#define SPINLOCK_INIT(n)    { .lock = 0, .name = (n), .file = NULL, .line = 0 }

static inline void spin_lock(spinlock_t *lock)
{
    while (__sync_lock_test_and_set(&lock->lock, 1)) {
        while (lock->lock) {
#if defined(__x86_64__) || defined(__i386__)
            __asm__ volatile("pause");
#elif defined(__aarch64__)
            __asm__ volatile("yield");
#endif
        }
    }
}

static inline void spin_unlock(spinlock_t *lock)
{
    __sync_lock_release(&lock->lock);
}

static inline int spin_trylock(spinlock_t *lock)
{
    return !__sync_lock_test_and_set(&lock->lock, 1);
}

/* Boot information passed from bootloader */
typedef struct {
    uint32_t magic;                 /* 0x4E595842 "NYXB" */
    uint32_t version;
    uint64_t memory_map_addr;
    uint32_t memory_map_entries;
    uint64_t cmdline_addr;
    uint32_t cmdline_len;
    uint64_t framebuffer_addr;
    uint32_t framebuffer_width;
    uint32_t framebuffer_height;
    uint32_t framebuffer_pitch;
    uint32_t framebuffer_bpp;
    uint64_t dtb_addr;             /* ARM: Device Tree Blob */
    uint64_t acpi_rsdp;            /* x86: ACPI RSDP address */
    uint32_t boot_cpu;
    uint32_t num_cpus;
} boot_info_t;

#define BOOT_MAGIC              0x4E595842

/* Memory map entry */
typedef struct {
    phys_addr_t base;
    uint64_t length;
    uint32_t type;
    uint32_t flags;
} memory_map_entry_t;

#define MMAP_TYPE_AVAILABLE     1
#define MMAP_TYPE_RESERVED      2
#define MMAP_TYPE_ACPI_RECLM    3
#define MMAP_TYPE_ACPI_NVS      4
#define MMAP_TYPE_BAD           5

#endif /* _NYXOS_KERNEL_H */
