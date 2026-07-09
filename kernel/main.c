/*
 * NyxOS Kernel - Main Entry Point
 * Copyright (c) 2024 NyxOS Contributors
 * SPDX-License-Identifier: MIT
 *
 * kmain() - The C entry point called from the architecture-specific
 * boot assembly. Initializes all kernel subsystems in the correct order
 * and launches the mrorr-shell.
 */

#include "../include/kernel.h"
#include "../include/arch.h"
#include "../include/types.h"

/* Forward declarations for subsystem initialization */
extern int serial_init(void);
extern void serial_putchar(char c);
extern void serial_printf(const char *fmt, ...);

extern int vga_init(void);
extern void vga_clear(void);
extern void vga_putchar(char c);
extern void vga_puts(const char *s);
extern void vga_printf(const char *fmt, ...);
extern void vga_set_color(uint8_t fg, uint8_t bg);

extern int pmm_init(phys_addr_t start, size_t size);
extern int vmm_init(void);
extern int heap_init(void);

extern int scheduler_init(void);
extern int process_init(void);

extern int vfs_init(void);
extern int mrorrfs_init(void);
extern int fat32_init(void);

extern int irq_init(void);
extern int timer_init(void);

extern int ata_init(void);

extern int shell_init(void);
extern int shell_run(void);

extern int pkg_init(void);

extern int dos_compat_init(void);

/* Global boot info pointer */
static boot_info_t *g_boot_info = NULL;

/* Detected system information */
static struct {
    uint64_t total_ram;
    uint64_t available_ram;
    uint32_t num_cpus;
    cpu_info_t cpu;
    bool framebuffer_available;
    uint32_t fb_width;
    uint32_t fb_height;
    uint32_t fb_bpp;
} system_info;

/* =========================================================================
 * Minimal printf implementation for early boot
 * ========================================================================= */

static void early_putchar(char c)
{
    /* Write to serial port for debugging */
#if defined(ARCH_X86_64) || defined(ARCH_X86)
    while (!(inb(0x3F8 + 5) & 0x20))
        ;
    outb(0x3F8, c);
#endif

    /* Also write to VGA if initialized */
    vga_putchar(c);
}

static void early_puts(const char *s)
{
    while (*s) {
        if (*s == '\n')
            early_putchar('\r');
        early_putchar(*s++);
    }
}

static void early_put_hex(uint64_t val)
{
    const char hex[] = "0123456789ABCDEF";
    char buf[17];
    int i;

    if (val == 0) {
        early_putchar('0');
        return;
    }

    buf[16] = '\0';
    for (i = 15; i >= 0 && val; i--) {
        buf[i] = hex[val & 0xF];
        val >>= 4;
    }
    early_puts(&buf[i + 1]);
}

static void early_put_dec(uint64_t val)
{
    char buf[21];
    int i;

    if (val == 0) {
        early_putchar('0');
        return;
    }

    buf[20] = '\0';
    for (i = 19; i >= 0 && val; i--) {
        buf[i] = '0' + (val % 10);
        val /= 10;
    }
    early_puts(&buf[i + 1]);
}

/* Simple kprintf for early boot (before full libc is available) */
void kprintf(const char *fmt, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, fmt);

    while (*fmt) {
        if (*fmt != '%') {
            if (*fmt == '\n')
                early_putchar('\r');
            early_putchar(*fmt++);
            continue;
        }

        fmt++; /* Skip '%' */

        /* Handle flags and width minimally */
        int width = 0;
        bool pad_zero = false;
        bool is_long = false;
        bool is_longlong = false;

        if (*fmt == '0') {
            pad_zero = true;
            fmt++;
        }

        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (*fmt - '0');
            fmt++;
        }

        if (*fmt == 'l') {
            is_long = true;
            fmt++;
            if (*fmt == 'l') {
                is_longlong = true;
                fmt++;
            }
        }

        switch (*fmt) {
        case 'd':
        case 'i': {
            int64_t val;
            if (is_longlong || sizeof(long) == 8)
                val = __builtin_va_arg(args, int64_t);
            else if (is_long)
                val = __builtin_va_arg(args, long);
            else
                val = __builtin_va_arg(args, int);

            if (val < 0) {
                early_putchar('-');
                val = -val;
            }
            early_put_dec((uint64_t)val);
            break;
        }
        case 'u': {
            uint64_t val;
            if (is_longlong || sizeof(long) == 8)
                val = __builtin_va_arg(args, uint64_t);
            else if (is_long)
                val = __builtin_va_arg(args, unsigned long);
            else
                val = __builtin_va_arg(args, unsigned int);
            early_put_dec(val);
            break;
        }
        case 'x':
        case 'X':
        case 'p': {
            uint64_t val;
            if (*fmt == 'p') {
                val = (uint64_t)(uintptr_t)__builtin_va_arg(args, void *);
                early_puts("0x");
            } else if (is_longlong || sizeof(long) == 8) {
                val = __builtin_va_arg(args, uint64_t);
            } else if (is_long) {
                val = __builtin_va_arg(args, unsigned long);
            } else {
                val = __builtin_va_arg(args, unsigned int);
            }
            early_put_hex(val);
            break;
        }
        case 's': {
            const char *s = __builtin_va_arg(args, const char *);
            if (!s) s = "(null)";
            early_puts(s);
            break;
        }
        case 'c': {
            char c = (char)__builtin_va_arg(args, int);
            early_putchar(c);
            break;
        }
        case '%':
            early_putchar('%');
            break;
        default:
            early_putchar('%');
            early_putchar(*fmt);
            break;
        }

        fmt++;
    }

    __builtin_va_end(args);
}

/* =========================================================================
 * Kernel Panic Handler
 * ========================================================================= */
void kpanic(const char *fmt, ...)
{
    cli();

    /* Set VGA to red background for panic */
    vga_set_color(0x0F, 0x04); /* White on red */
    kprintf("\n");
    kprintf("================================================\n");
    kprintf("  KERNEL PANIC - NyxOS v%s\n", NYXOS_VERSION_STRING);
    kprintf("================================================\n");
    kprintf("  ");

    /* Print panic message */
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    /* Reuse kprintf-style output */
    const char *p = fmt;
    while (*p) {
        if (*p != '%') {
            if (*p == '\n')
                early_putchar('\r');
            early_putchar(*p++);
            continue;
        }
        p++;
        switch (*p) {
        case 's': {
            const char *s = __builtin_va_arg(args, const char *);
            if (s) early_puts(s);
            break;
        }
        case 'd': {
            int val = __builtin_va_arg(args, int);
            if (val < 0) { early_putchar('-'); val = -val; }
            early_put_dec((uint64_t)val);
            break;
        }
        case 'x': {
            uint64_t val = __builtin_va_arg(args, uint64_t);
            early_put_hex(val);
            break;
        }
        default:
            early_putchar(*p);
            break;
        }
        p++;
    }
    __builtin_va_end(args);

    kprintf("\n");
    kprintf("================================================\n");
    kprintf("  System halted. Please reboot.\n");
    kprintf("================================================\n");

    /* Halt the system */
    for (;;) {
#if defined(ARCH_X86_64) || defined(ARCH_X86)
        __asm__ volatile("hlt");
#elif defined(ARCH_ARM64)
        __asm__ volatile("wfi");
#endif
    }
}

/* =========================================================================
 * Log function
 * ========================================================================= */
void klog(int level, const char *subsys, const char *fmt, ...)
{
    static const char *level_names[] = {
        "EMERG", "ALERT", "CRIT", "ERR",
        "WARN", "NOTE", "INFO", "DEBUG"
    };

    if (level > KLOG_INFO)
        return; /* Skip debug messages for now */

    kprintf("[%s] %s: ", level_names[level], subsys);

    __builtin_va_list args;
    __builtin_va_start(args, fmt);

    const char *p = fmt;
    while (*p) {
        if (*p != '%') {
            if (*p == '\n') early_putchar('\r');
            early_putchar(*p++);
            continue;
        }
        p++;
        switch (*p) {
        case 's': {
            const char *s = __builtin_va_arg(args, const char *);
            if (s) early_puts(s);
            break;
        }
        case 'd': {
            int val = __builtin_va_arg(args, int);
            if (val < 0) { early_putchar('-'); val = -val; }
            early_put_dec((uint64_t)val);
            break;
        }
        case 'u': {
            unsigned int val = __builtin_va_arg(args, unsigned int);
            early_put_dec(val);
            break;
        }
        case 'x': {
            uint64_t val = __builtin_va_arg(args, uint64_t);
            early_put_hex(val);
            break;
        }
        case 'p': {
            void *val = __builtin_va_arg(args, void *);
            early_puts("0x");
            early_put_hex((uint64_t)(uintptr_t)val);
            break;
        }
        default:
            early_putchar(*p);
            break;
        }
        p++;
    }

    __builtin_va_end(args);
    early_putchar('\r');
    early_putchar('\n');
}

/* =========================================================================
 * Memory detection and setup
 * ========================================================================= */
static int detect_memory(boot_info_t *bi)
{
    kprintf("[INIT] Detecting system memory...\n");

    if (!bi || bi->magic != BOOT_MAGIC) {
        kprintf("[WARN] Invalid boot info magic, using defaults\n");
        /* Default: assume 128MB for testing */
        system_info.total_ram = 128UL * 1024 * 1024;
        system_info.available_ram = 96UL * 1024 * 1024;
        return STATUS_OK;
    }

    /* Parse memory map from boot info */
    if (bi->memory_map_addr && bi->memory_map_entries) {
        memory_map_entry_t *mmap = (memory_map_entry_t *)(uintptr_t)bi->memory_map_addr;
        uint64_t total = 0;
        uint64_t available = 0;

        for (uint32_t i = 0; i < bi->memory_map_entries; i++) {
            kprintf("  Region %u: base=0x%llx len=0x%llx type=%u\n",
                    i, mmap[i].base, mmap[i].length, mmap[i].type);

            uint64_t end = mmap[i].base + mmap[i].length;
            if (end > total)
                total = end;

            if (mmap[i].type == MMAP_TYPE_AVAILABLE)
                available += mmap[i].length;
        }

        system_info.total_ram = total;
        system_info.available_ram = available;
    } else {
        /* Fallback: assume 128MB */
        system_info.total_ram = 128UL * 1024 * 1024;
        system_info.available_ram = 96UL * 1024 * 1024;
    }

    kprintf("[INIT] Total RAM: %llu MB, Available: %llu MB\n",
            system_info.total_ram / (1024 * 1024),
            system_info.available_ram / (1024 * 1024));

    return STATUS_OK;
}

/* =========================================================================
 * CPU detection
 * ========================================================================= */
static void detect_cpu(void)
{
    kprintf("[INIT] Detecting CPU...\n");

#if defined(ARCH_X86_64) || defined(ARCH_X86)
    uint32_t eax, ebx, ecx, edx;

    /* Get vendor string */
    __asm__ volatile("cpuid"
                     : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
                     : "a"(0));

    *(uint32_t *)&system_info.cpu.vendor[0] = ebx;
    *(uint32_t *)&system_info.cpu.vendor[4] = edx;
    *(uint32_t *)&system_info.cpu.vendor[8] = ecx;
    system_info.cpu.vendor[12] = '\0';

    /* Get processor info */
    __asm__ volatile("cpuid"
                     : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
                     : "a"(1));

    system_info.cpu.stepping = eax & 0xF;
    system_info.cpu.model_id = (eax >> 4) & 0xF;
    system_info.cpu.family = (eax >> 8) & 0xF;
    system_info.cpu.features = edx;
    system_info.cpu.features_ext = ecx;

    /* Get brand string if supported */
    __asm__ volatile("cpuid"
                     : "=a"(eax) : "a"(0x80000000));
    if (eax >= 0x80000004) {
        for (uint32_t i = 0; i < 3; i++) {
            __asm__ volatile("cpuid"
                             : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
                             : "a"(0x80000002 + i));
            *(uint32_t *)&system_info.cpu.model[i * 16 + 0] = eax;
            *(uint32_t *)&system_info.cpu.model[i * 16 + 4] = ebx;
            *(uint32_t *)&system_info.cpu.model[i * 16 + 8] = ecx;
            *(uint32_t *)&system_info.cpu.model[i * 16 + 12] = edx;
        }
        system_info.cpu.model[48] = '\0';
    } else {
        /* Fallback model name */
        const char *fallback = "Unknown x86_64 Processor";
        int i = 0;
        while (fallback[i]) {
            system_info.cpu.model[i] = fallback[i];
            i++;
        }
        system_info.cpu.model[i] = '\0';
    }

    kprintf("[INIT] CPU: %s\n", system_info.cpu.model);
    kprintf("[INIT] Vendor: %s, Family: %u, Model: %u\n",
            system_info.cpu.vendor, system_info.cpu.family,
            system_info.cpu.model_id);

#elif defined(ARCH_ARM64)
    const char *model = "AArch64 Processor";
    int i = 0;
    while (model[i]) {
        system_info.cpu.model[i] = model[i];
        i++;
    }
    system_info.cpu.model[i] = '\0';

    const char *vendor = "ARM";
    i = 0;
    while (vendor[i]) {
        system_info.cpu.vendor[i] = vendor[i];
        i++;
    }
    system_info.cpu.vendor[i] = '\0';

    kprintf("[INIT] CPU: %s\n", system_info.cpu.model);
#endif

    system_info.num_cpus = 1; /* SMP detection happens later */
}

/* =========================================================================
 * Serial port initialization (early console)
 * ========================================================================= */
static int early_serial_init(void)
{
#if defined(ARCH_X86_64) || defined(ARCH_X86)
    /* Disable interrupts */
    outb(0x3F8 + 1, 0x00);

    /* Enable DLAB (set baud rate divisor) */
    outb(0x3F8 + 3, 0x80);

    /* Set divisor to 1 (115200 baud) */
    outb(0x3F8 + 0, 0x01);
    outb(0x3F8 + 1, 0x00);

    /* 8 bits, no parity, one stop bit */
    outb(0x3F8 + 3, 0x03);

    /* Enable FIFO, clear them, with 14-byte threshold */
    outb(0x3F8 + 2, 0xC7);

    /* IRQs enabled, RTS/DSR set */
    outb(0x3F8 + 4, 0x0B);

    /* Set in loopback mode, test the serial chip */
    outb(0x3F8 + 4, 0x1E);

    /* Test serial chip (send byte 0xAE and check if serial returns same byte) */
    outb(0x3F8 + 0, 0xAE);

    if (inb(0x3F8 + 0) != 0xAE) {
        return STATUS_ERROR;
    }

    /* Set normal operation mode */
    outb(0x3F8 + 4, 0x0F);
#endif

    return STATUS_OK;
}

/* =========================================================================
 * Print boot banner
 * ========================================================================= */
static void print_banner(void)
{
    vga_set_color(0x0B, 0x00); /* Light cyan on black */
    kprintf("\n");
    kprintf("  _   _              ___  ____  \n");
    kprintf(" | \\ | |_   ___  __ / _ \\/ ___| \n");
    kprintf(" |  \\| | | | \\ \\/ / | | |\\___ \\ \n");
    kprintf(" | |\\  | |_| |>  <  | |_| |___) |\n");
    kprintf(" |_| \\_|\\__, /_/\\_\\  \\___/|____/ \n");
    kprintf("         |___/                    \n");
    vga_set_color(0x07, 0x00); /* Light gray on black */
    kprintf("  mrorr OS v%s (%s)\n", NYXOS_VERSION_STRING, ARCH_NAME);
    kprintf("  Hybrid Microkernel | Built: %s %s\n", __DATE__, __TIME__);
    kprintf("  RAM: %lluMB | CPU: %s\n",
            system_info.total_ram / (1024 * 1024),
            system_info.cpu.model);
    kprintf("  ────────────────────────────────────────\n\n");
}

/* =========================================================================
 * Initialize all kernel subsystems
 * ========================================================================= */
static int kernel_init(void)
{
    status_t status;

    /* Phase 1: Core hardware initialization */
    kprintf("[BOOT] Phase 1: Core Hardware Init\n");

    /* Initialize serial console for debug output */
    if (early_serial_init() == STATUS_OK)
        kprintf("[OK]   Serial console initialized (115200 baud)\n");
    else
        kprintf("[WARN] Serial console failed, using VGA only\n");

    /* Initialize VGA text mode display */
    status = vga_init();
    if (status == STATUS_OK)
        kprintf("[OK]   VGA text mode initialized (80x25)\n");
    else
        kprintf("[WARN] VGA init failed\n");

    /* Detect CPU */
    detect_cpu();

    /* Detect memory */
    status = detect_memory(g_boot_info);
    if (status != STATUS_OK)
        kpanic("Memory detection failed");

    /* Phase 2: Memory management */
    kprintf("[BOOT] Phase 2: Memory Management\n");

    /* Initialize physical memory manager */
    /* Reserve first 16MB for kernel, rest available */
    phys_addr_t pmm_start = 0x1000000;  /* 16MB */
    size_t pmm_size = system_info.available_ram - pmm_start;
    if (pmm_size > system_info.available_ram)
        pmm_size = system_info.available_ram / 2;

    status = pmm_init(pmm_start, pmm_size);
    if (status != STATUS_OK)
        kpanic("Physical memory manager initialization failed");
    kprintf("[OK]   Physical memory manager: %llu pages free (%llu MB)\n",
            (uint64_t)pmm_get_free_pages(),
            (uint64_t)(pmm_get_free_pages() * PAGE_SIZE / (1024 * 1024)));

    /* Initialize virtual memory manager */
    status = vmm_init();
    if (status != STATUS_OK)
        kpanic("Virtual memory manager initialization failed");
    kprintf("[OK]   Virtual memory manager initialized\n");

    /* Initialize kernel heap */
    status = heap_init();
    if (status != STATUS_OK)
        kpanic("Kernel heap initialization failed");
    kprintf("[OK]   Kernel heap initialized\n");

    /* Phase 3: Interrupt and timer */
    kprintf("[BOOT] Phase 3: Interrupt System\n");

    /* Initialize interrupt controller */
    status = irq_init();
    if (status != STATUS_OK)
        kpanic("Interrupt controller initialization failed");
    kprintf("[OK]   Interrupt controller initialized\n");

    /* Initialize system timer (1ms resolution) */
    status = timer_init();
    if (status != STATUS_OK)
        kpanic("Timer initialization failed");
    kprintf("[OK]   System timer initialized (%u Hz)\n", TIMER_HZ);

    /* Phase 4: Device drivers */
    kprintf("[BOOT] Phase 4: Device Drivers\n");

    /* Initialize storage drivers */
    status = ata_init();
    if (status == STATUS_OK)
        kprintf("[OK]   ATA/SATA storage driver initialized\n");
    else
        kprintf("[WARN] ATA driver not available\n");

    /* Phase 5: File system */
    kprintf("[BOOT] Phase 5: File System\n");

    /* Initialize VFS layer */
    status = vfs_init();
    if (status != STATUS_OK)
        kpanic("VFS initialization failed");
    kprintf("[OK]   Virtual File System initialized\n");

    /* Initialize mrorr-FS (native filesystem) */
    status = mrorrfs_init();
    if (status == STATUS_OK)
        kprintf("[OK]   mrorr-FS native filesystem ready\n");
    else
        kprintf("[WARN] mrorr-FS initialization failed\n");

    /* Initialize FAT32 support */
    status = fat32_init();
    if (status == STATUS_OK)
        kprintf("[OK]   FAT32 filesystem support ready\n");

    /* Phase 6: Process management */
    kprintf("[BOOT] Phase 6: Process Management\n");

    /* Initialize process table */
    status = process_init();
    if (status != STATUS_OK)
        kpanic("Process manager initialization failed");
    kprintf("[OK]   Process manager initialized (max %u)\n", MAX_PROCESSES);

    /* Initialize scheduler */
    status = scheduler_init();
    if (status != STATUS_OK)
        kpanic("Scheduler initialization failed");
    kprintf("[OK]   CFS-lite scheduler initialized\n");

    /* Phase 7: User interface */
    kprintf("[BOOT] Phase 7: User Interface\n");

    /* Initialize package manager */
    status = pkg_init();
    if (status == STATUS_OK)
        kprintf("[OK]   mrorr package manager ready\n");
    else
        kprintf("[WARN] Package manager init failed\n");

    /* Initialize DOS compatibility layer */
    status = dos_compat_init();
    if (status == STATUS_OK)
        kprintf("[OK]   DOS compatibility layer ready\n");

    /* Initialize shell */
    status = shell_init();
    if (status != STATUS_OK)
        kpanic("Shell initialization failed");
    kprintf("[OK]   mrorr-shell ready\n");

    /* Enable interrupts */
    sti();
    kprintf("[OK]   Interrupts enabled\n");

    return STATUS_OK;
}

/* =========================================================================
 * kmain - Kernel entry point
 * Called from boot assembly after mode transition and basic setup
 *
 * Parameters:
 *   bi  - Boot information structure from bootloader
 *   extra - Architecture-specific extra data (multiboot info / DTB addr)
 * ========================================================================= */
void kmain(boot_info_t *bi, void *extra)
{
    (void)extra;

    /* Save boot info pointer */
    g_boot_info = bi;

    /* Clear screen and initialize VGA */
    vga_clear();

    /* Print early boot messages */
    kprintf("[BOOT] NyxOS Kernel v%s starting...\n", NYXOS_VERSION_STRING);
    kprintf("[BOOT] Architecture: %s (%d-bit)\n", ARCH_NAME, ARCH_BITS);

    /* Initialize all subsystems */
    if (kernel_init() != STATUS_OK)
        kpanic("Kernel initialization failed");

    /* Print boot banner */
    print_banner();

    /* Boot complete - launch shell */
    kprintf("[BOOT] Boot complete! Starting mrorr-shell...\n\n");

    /* Enable interrupts and enter shell */
    sti();

    /* Run the shell (this should not return unless system is shutting down) */
    shell_run();

    /* If shell exits, halt */
    kprintf("\n[SYSTEM] Shell exited. System halted.\n");
    for (;;) {
#if defined(ARCH_X86_64) || defined(ARCH_X86)
        __asm__ volatile("hlt");
#elif defined(ARCH_ARM64)
        __asm__ volatile("wfi");
#endif
    }
}
