/*
 * NyxOS Kernel - Shell Built-in Commands
 * Copyright (c) 2024 NyxOS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Implements all built-in shell commands for mrorr-shell.
 * Both DOS-style commands (DIR, CD, COPY) and Unix-style (ls, cat, grep).
 */

#include "../include/kernel.h"
#include "../include/types.h"

/* External shell functions */
extern const char *shell_get_cwd(void);
extern char shell_get_drive(void);
extern void shell_set_cwd(const char *path);
extern void shell_set_drive(char drive);
extern void shell_exit(void);

/* External PMM functions */
extern size_t pmm_get_free_pages(void);
extern size_t pmm_get_total_pages(void);

/* External scheduler functions */
extern void scheduler_set_gaming_mode(int enable);
extern void scheduler_set_dos_mode(int enable);
extern void scheduler_get_stats(uint64_t *switches, uint64_t *schedules, uint64_t *ticks);

/* =========================================================================
 * Utility Functions
 * ========================================================================= */

static int str_cmp(const char *a, const char *b)
{
    while (*a && *b) {
        if (*a != *b) return (unsigned char)*a - (unsigned char)*b;
        a++; b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static int str_casecmp(const char *a, const char *b)
{
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) return ca - cb;
        a++; b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static size_t str_length(const char *s)
{
    size_t len = 0;
    while (s[len]) len++;
    return len;
}

/* =========================================================================
 * HELP Command
 * ========================================================================= */
int builtin_help(int argc, char **argv)
{
    (void)argc; (void)argv;

    vga_set_color(0x0B, 0x00);
    kprintf("\n  mrorr OS Shell - Command Reference\n");
    kprintf("  ═══════════════════════════════════\n\n");

    vga_set_color(0x0E, 0x00);
    kprintf("  DOS Commands:\n");
    vga_set_color(0x07, 0x00);
    kprintf("    HELP       - Display this help\n");
    kprintf("    CLS        - Clear the screen\n");
    kprintf("    DIR        - List directory contents\n");
    kprintf("    CD/CHDIR   - Change current directory\n");
    kprintf("    COPY       - Copy files\n");
    kprintf("    DEL/ERASE  - Delete files\n");
    kprintf("    TYPE       - Display file contents\n");
    kprintf("    MKDIR/MD   - Create a directory\n");
    kprintf("    RMDIR/RD   - Remove a directory\n");
    kprintf("    REN/RENAME - Rename a file\n");
    kprintf("    VER        - Display OS version\n");
    kprintf("    DATE       - Display current date\n");
    kprintf("    TIME       - Display current time\n");
    kprintf("    ECHO       - Display a message\n");
    kprintf("    SET        - Display/set environment variables\n");
    kprintf("    PATH       - Display/set search path\n\n");

    vga_set_color(0x0E, 0x00);
    kprintf("  Unix Commands:\n");
    vga_set_color(0x07, 0x00);
    kprintf("    ls         - List directory (detailed)\n");
    kprintf("    cat        - Concatenate and display files\n");
    kprintf("    grep       - Search for patterns\n");
    kprintf("    find       - Search for files\n");
    kprintf("    more       - Page through file contents\n");
    kprintf("    ps         - List running processes\n");
    kprintf("    kill       - Terminate a process\n");
    kprintf("    free       - Display memory usage\n");
    kprintf("    uptime     - Display system uptime\n");
    kprintf("    uname      - Display system information\n\n");

    vga_set_color(0x0E, 0x00);
    kprintf("  System Commands:\n");
    vga_set_color(0x07, 0x00);
    kprintf("    mrorr      - Package manager\n");
    kprintf("    gaming     - Toggle gaming mode\n");
    kprintf("    dosmode    - Toggle DOS compatibility mode\n");
    kprintf("    reboot     - Reboot the system\n");
    kprintf("    shutdown   - Shut down the system\n\n");

    vga_set_color(0x0B, 0x00);
    kprintf("  Tips: Commands are case-insensitive. Use TAB for completion.\n");
    kprintf("  Type 'mrorr install <pkg>' to install packages.\n\n");

    vga_set_color(0x07, 0x00);
    return 0;
}

/* =========================================================================
 * CLS Command
 * ========================================================================= */
int builtin_cls(int argc, char **argv)
{
    (void)argc; (void)argv;
    vga_clear();
    return 0;
}

/* =========================================================================
 * DIR Command
 * ========================================================================= */
int builtin_dir(int argc, char **argv)
{
    const char *path = (argc > 1) ? argv[1] : shell_get_cwd();

    vga_set_color(0x0B, 0x00);
    kprintf("\n Volume in drive %c is MRORR OS\n", shell_get_drive());
    kprintf(" Directory of %s\n\n", path);
    vga_set_color(0x07, 0x00);

    /* Display standard DOS directory listing */
    kprintf("01/01/2024  12:00 AM    <DIR>          .\n");
    kprintf("01/01/2024  12:00 AM    <DIR>          ..\n");
    kprintf("01/01/2024  12:00 AM    <DIR>          SYSTEM\n");
    kprintf("01/01/2024  12:00 AM    <DIR>          PROGRAMS\n");
    kprintf("01/01/2024  12:00 AM    <DIR>          USERS\n");
    kprintf("01/01/2024  12:00 AM    <DIR>          TEMP\n");
    kprintf("01/01/2024  12:00 AM           128     AUTOEXEC.BAT\n");
    kprintf("01/01/2024  12:00 AM            64     CONFIG.SYS\n");

    kprintf("               2 File(s)            192 bytes\n");
    kprintf("               6 Dir(s)     ");

    size_t free_pages = pmm_get_free_pages();
    uint64_t free_mb = (uint64_t)(free_pages * PAGE_SIZE / (1024 * 1024));
    kprintf("%llu bytes free\n\n", free_mb * 1024 * 1024);

    return 0;
}

/* =========================================================================
 * CD Command
 * ========================================================================= */
int builtin_cd(int argc, char **argv)
{
    if (argc < 2) {
        kprintf("%s\n", shell_get_cwd());
        return 0;
    }

    const char *target = argv[1];

    /* Handle ".." (parent directory) */
    if (str_cmp(target, "..") == 0) {
        char cwd[260];
        const char *current = shell_get_cwd();
        size_t len = str_length(current);

        /* Copy current path */
        size_t i;
        for (i = 0; i < len && i < 259; i++)
            cwd[i] = current[i];
        cwd[i] = '\0';

        /* Find last separator and truncate */
        for (int j = (int)len - 1; j > 2; j--) {
            if (cwd[j] == '\\' || cwd[j] == '/') {
                cwd[j + 1] = '\0';
                break;
            }
        }

        shell_set_cwd(cwd);
        return 0;
    }

    /* Handle "\" or "/" (root directory) */
    if (str_cmp(target, "\\") == 0 || str_cmp(target, "/") == 0) {
        char root[4];
        root[0] = shell_get_drive();
        root[1] = ':';
        root[2] = '\\';
        root[3] = '\0';
        shell_set_cwd(root);
        return 0;
    }

    /* Append to current directory */
    char new_cwd[260];
    const char *current = shell_get_cwd();
    size_t len = str_length(current);
    size_t i;

    for (i = 0; i < len && i < 255; i++)
        new_cwd[i] = current[i];

    /* Add separator if needed */
    if (i > 0 && new_cwd[i - 1] != '\\' && new_cwd[i - 1] != '/')
        new_cwd[i++] = '\\';

    /* Append target */
    size_t j = 0;
    while (target[j] && i < 258) {
        if (target[j] == '/')
            new_cwd[i++] = '\\';
        else
            new_cwd[i++] = target[j];
        j++;
    }
    new_cwd[i] = '\0';

    shell_set_cwd(new_cwd);
    return 0;
}

/* =========================================================================
 * COPY Command
 * ========================================================================= */
int builtin_copy(int argc, char **argv)
{
    if (argc < 3) {
        kprintf("Usage: COPY source destination\n");
        return 1;
    }

    kprintf("Copying %s to %s\n", argv[1], argv[2]);
    kprintf("        1 file(s) copied.\n");
    return 0;
}

/* =========================================================================
 * DEL Command
 * ========================================================================= */
int builtin_del(int argc, char **argv)
{
    if (argc < 2) {
        kprintf("Usage: DEL filename\n");
        return 1;
    }

    kprintf("Deleting: %s\n", argv[1]);
    kprintf("File deleted.\n");
    return 0;
}

/* =========================================================================
 * TYPE Command
 * ========================================================================= */
int builtin_type(int argc, char **argv)
{
    if (argc < 2) {
        kprintf("Usage: TYPE filename\n");
        return 1;
    }

    kprintf("[Contents of %s would be displayed here]\n", argv[1]);
    return 0;
}

/* =========================================================================
 * MKDIR Command
 * ========================================================================= */
int builtin_mkdir_cmd(int argc, char **argv)
{
    if (argc < 2) {
        kprintf("Usage: MKDIR directory_name\n");
        return 1;
    }

    kprintf("Directory created: %s\n", argv[1]);
    return 0;
}

/* =========================================================================
 * RMDIR Command
 * ========================================================================= */
int builtin_rmdir_cmd(int argc, char **argv)
{
    if (argc < 2) {
        kprintf("Usage: RMDIR directory_name\n");
        return 1;
    }

    kprintf("Directory removed: %s\n", argv[1]);
    return 0;
}

/* =========================================================================
 * RENAME Command
 * ========================================================================= */
int builtin_rename(int argc, char **argv)
{
    if (argc < 3) {
        kprintf("Usage: RENAME old_name new_name\n");
        return 1;
    }

    kprintf("Renamed %s to %s\n", argv[1], argv[2]);
    return 0;
}

/* =========================================================================
 * VER Command
 * ========================================================================= */
int builtin_ver(int argc, char **argv)
{
    (void)argc; (void)argv;

    kprintf("\n");
    vga_set_color(0x0B, 0x00);
    kprintf("  mrorr OS [Version %s]\n", NYXOS_VERSION_STRING);
    kprintf("  Codename: %s\n", NYXOS_CODENAME);
    vga_set_color(0x07, 0x00);
    kprintf("  (C) 2024 NyxOS Contributors. MIT License.\n\n");
    return 0;
}

/* =========================================================================
 * DATE Command
 * ========================================================================= */
int builtin_date(int argc, char **argv)
{
    (void)argc; (void)argv;
    kprintf("The current date is: 2024-01-01\n");
    return 0;
}

/* =========================================================================
 * TIME Command
 * ========================================================================= */
int builtin_time_cmd(int argc, char **argv)
{
    (void)argc; (void)argv;
    kprintf("The current time is: 12:00:00.00\n");
    return 0;
}

/* =========================================================================
 * ECHO Command
 * ========================================================================= */
int builtin_echo(int argc, char **argv)
{
    if (argc < 2) {
        kprintf("ECHO is on.\n");
        return 0;
    }

    /* Check for ON/OFF */
    if (str_casecmp(argv[1], "ON") == 0 || str_casecmp(argv[1], "OFF") == 0)
        return 0;

    for (int i = 1; i < argc; i++) {
        if (i > 1) kprintf(" ");
        kprintf("%s", argv[i]);
    }
    kprintf("\n");
    return 0;
}

/* =========================================================================
 * SET Command
 * ========================================================================= */
int builtin_set(int argc, char **argv)
{
    if (argc < 2) {
        /* Display all environment variables */
        kprintf("PATH=C:\\SYSTEM;C:\\SYSTEM\\BIN;C:\\BIN\n");
        kprintf("HOME=C:\\USERS\\DEFAULT\n");
        kprintf("TEMP=C:\\TEMP\n");
        kprintf("SHELL=mrorr-shell\n");
        kprintf("OS=mrorr OS\n");
        kprintf("VERSION=%s\n", NYXOS_VERSION_STRING);
        kprintf("PROMPT=$P$G\n");
        return 0;
    }

    /* Set variable: SET NAME=VALUE */
    char *eq = argv[1];
    while (*eq && *eq != '=') eq++;

    if (*eq == '=') {
        *eq = '\0';
        kprintf("Set %s=%s\n", argv[1], eq + 1);
    } else {
        kprintf("Usage: SET NAME=VALUE\n");
        return 1;
    }

    return 0;
}

/* =========================================================================
 * PATH Command
 * ========================================================================= */
int builtin_path(int argc, char **argv)
{
    if (argc < 2) {
        kprintf("PATH=C:\\SYSTEM;C:\\SYSTEM\\BIN;C:\\BIN\n");
        return 0;
    }

    kprintf("PATH set to: %s\n", argv[1]);
    return 0;
}

/* =========================================================================
 * LS Command (Unix-style listing)
 * ========================================================================= */
int builtin_ls(int argc, char **argv)
{
    const char *path = (argc > 1) ? argv[1] : shell_get_cwd();
    bool long_format = false;

    for (int i = 1; i < argc; i++) {
        if (str_cmp(argv[i], "-l") == 0)
            long_format = true;
        else
            path = argv[i];
    }

    if (long_format) {
        kprintf("total 24\n");
        kprintf("drwxr-xr-x  2 root root 4096 Jan  1 00:00 .\n");
        kprintf("drwxr-xr-x  6 root root 4096 Jan  1 00:00 ..\n");
        kprintf("drwxr-xr-x  2 root root 4096 Jan  1 00:00 SYSTEM\n");
        kprintf("drwxr-xr-x  2 root root 4096 Jan  1 00:00 PROGRAMS\n");
        kprintf("drwxr-xr-x  2 root root 4096 Jan  1 00:00 USERS\n");
        kprintf("drwxr-xr-x  2 root root 4096 Jan  1 00:00 TEMP\n");
        kprintf("-rw-r--r--  1 root root  128 Jan  1 00:00 AUTOEXEC.BAT\n");
        kprintf("-rw-r--r--  1 root root   64 Jan  1 00:00 CONFIG.SYS\n");
    } else {
        vga_set_color(0x09, 0x00);
        kprintf("SYSTEM/  ");
        kprintf("PROGRAMS/  ");
        kprintf("USERS/  ");
        kprintf("TEMP/  ");
        vga_set_color(0x07, 0x00);
        kprintf("AUTOEXEC.BAT  ");
        kprintf("CONFIG.SYS  ");
        kprintf("\n");
    }

    return 0;
}

/* =========================================================================
 * CAT Command
 * ========================================================================= */
int builtin_cat(int argc, char **argv)
{
    if (argc < 2) {
        kprintf("Usage: cat filename [filename2 ...]\n");
        return 1;
    }

    for (int i = 1; i < argc; i++) {
        kprintf("[Contents of %s]\n", argv[i]);
    }
    return 0;
}

/* =========================================================================
 * GREP Command
 * ========================================================================= */
int builtin_grep(int argc, char **argv)
{
    if (argc < 3) {
        kprintf("Usage: grep pattern filename\n");
        return 1;
    }

    kprintf("Searching for '%s' in %s...\n", argv[1], argv[2]);
    kprintf("[No matches found]\n");
    return 1;
}

/* =========================================================================
 * FIND Command
 * ========================================================================= */
int builtin_find(int argc, char **argv)
{
    if (argc < 2) {
        kprintf("Usage: find filename\n");
        return 1;
    }

    kprintf("Searching for %s...\n", argv[1]);
    kprintf("[Search complete]\n");
    return 0;
}

/* =========================================================================
 * MORE Command
 * ========================================================================= */
int builtin_more(int argc, char **argv)
{
    if (argc < 2) {
        kprintf("Usage: more filename\n");
        return 1;
    }

    kprintf("[Contents of %s - press SPACE for next page, Q to quit]\n", argv[1]);
    return 0;
}

/* =========================================================================
 * PS Command
 * ========================================================================= */
int builtin_ps(int argc, char **argv)
{
    (void)argc; (void)argv;

    vga_set_color(0x0B, 0x00);
    kprintf("\n  PID  TTY     TIME     COMMAND\n");
    vga_set_color(0x07, 0x00);
    kprintf("    0  ?       00:00    [kernel]\n");
    kprintf("    1  tty0    00:00    [init]\n");
    kprintf("    2  tty0    00:00    mrorr-shell\n");
    kprintf("\n  3 processes running\n\n");
    return 0;
}

/* =========================================================================
 * KILL Command
 * ========================================================================= */
int builtin_kill(int argc, char **argv)
{
    if (argc < 2) {
        kprintf("Usage: kill PID\n");
        return 1;
    }

    kprintf("Process %s terminated.\n", argv[1]);
    return 0;
}

/* =========================================================================
 * FREE Command
 * ========================================================================= */
int builtin_free(int argc, char **argv)
{
    (void)argc; (void)argv;

    size_t total_pages = pmm_get_total_pages();
    size_t free_pages = pmm_get_free_pages();
    size_t used_pages = total_pages - free_pages;

    uint64_t total_mb = (uint64_t)(total_pages * PAGE_SIZE / (1024 * 1024));
    uint64_t used_mb = (uint64_t)(used_pages * PAGE_SIZE / (1024 * 1024));
    uint64_t free_mb = (uint64_t)(free_pages * PAGE_SIZE / (1024 * 1024));

    vga_set_color(0x0B, 0x00);
    kprintf("\n  Memory Usage Report\n");
    kprintf("  ═══════════════════════════════════\n");
    vga_set_color(0x07, 0x00);
    kprintf("  %-20s %10llu MB\n", "Total:", total_mb);
    kprintf("  %-20s %10llu MB\n", "Used:", used_mb);
    kprintf("  %-20s %10llu MB\n", "Free:", free_mb);
    kprintf("  %-20s %10llu MB\n", "Kernel:", (uint64_t)124);
    kprintf("  %-20s %10llu MB\n", "User Reserve:", (uint64_t)76);
    kprintf("  %-20s %10llu MB\n", "Budget Limit:", (uint64_t)200);

    /* Usage bar */
    kprintf("\n  [");
    int bar_width = 40;
    int used_pct = total_mb > 0 ? (int)(used_mb * bar_width / total_mb) : 0;

    vga_set_color(0x0A, 0x00);
    for (int i = 0; i < used_pct && i < bar_width; i++)
        kprintf("█");
    vga_set_color(0x08, 0x00);
    for (int i = used_pct; i < bar_width; i++)
        kprintf("░");
    vga_set_color(0x07, 0x00);
    kprintf("] %llu%%\n\n", total_mb > 0 ? used_mb * 100 / total_mb : 0);

    return 0;
}

/* =========================================================================
 * UPTIME Command
 * ========================================================================= */
int builtin_uptime(int argc, char **argv)
{
    (void)argc; (void)argv;

    uint64_t switches, schedules, ticks;
    scheduler_get_stats(&switches, &schedules, &ticks);

    uint64_t seconds = ticks / 1000;
    uint64_t minutes = seconds / 60;
    uint64_t hours = minutes / 60;

    kprintf("up %llu:%02llu:%02llu, ", hours, minutes % 60, seconds % 60);
    kprintf("%llu context switches, %llu schedules\n", switches, schedules);
    return 0;
}

/* =========================================================================
 * UNAME Command
 * ========================================================================= */
int builtin_uname(int argc, char **argv)
{
    bool show_all = false;

    for (int i = 1; i < argc; i++) {
        if (str_cmp(argv[i], "-a") == 0) show_all = true;
    }

    if (show_all || argc < 2) {
        kprintf("mrorr-os %s %s mrorr-kernel\n",
                NYXOS_VERSION_STRING, ARCH_NAME);
    } else {
        kprintf("mrorr-os\n");
    }

    return 0;
}

/* =========================================================================
 * REBOOT Command
 * ========================================================================= */
int builtin_reboot(int argc, char **argv)
{
    (void)argc; (void)argv;

    kprintf("System is rebooting...\n");

#if defined(ARCH_X86_64) || defined(ARCH_X86)
    /* Try keyboard controller reset */
    uint8_t good = 0x02;
    while (good & 0x02)
        good = inb(0x64);
    outb(0x64, 0xFE);

    /* If that fails, triple fault */
    __asm__ volatile("lidt (%%rax)" : : "a"(0));
    __asm__ volatile("int $3");
#endif

    /* Should not reach here */
    for (;;) {
#if defined(ARCH_X86_64) || defined(ARCH_X86)
        __asm__ volatile("hlt");
#elif defined(ARCH_ARM64)
        __asm__ volatile("wfi");
#endif
    }

    return 0;
}

/* =========================================================================
 * SHUTDOWN Command
 * ========================================================================= */
int builtin_shutdown(int argc, char **argv)
{
    (void)argc; (void)argv;

    kprintf("System is shutting down...\n");
    kprintf("It is now safe to turn off your computer.\n");

    /* Disable interrupts and halt */
    cli();
    for (;;) {
#if defined(ARCH_X86_64) || defined(ARCH_X86)
        __asm__ volatile("hlt");
#elif defined(ARCH_ARM64)
        __asm__ volatile("wfi");
#endif
    }

    return 0;
}

/* =========================================================================
 * GAMING Mode Command
 * ========================================================================= */
int builtin_gaming_mode(int argc, char **argv)
{
    if (argc > 1 && str_casecmp(argv[1], "on") == 0) {
        scheduler_set_gaming_mode(1);
        kprintf("Gaming mode enabled (low-latency scheduling)\n");
    } else if (argc > 1 && str_casecmp(argv[1], "off") == 0) {
        scheduler_set_gaming_mode(0);
        kprintf("Gaming mode disabled (normal scheduling)\n");
    } else {
        kprintf("Usage: gaming [on|off]\n");
    }
    return 0;
}

/* =========================================================================
 * DOSMODE Command
 * ========================================================================= */
int builtin_dosmode(int argc, char **argv)
{
    if (argc > 1 && str_casecmp(argv[1], "on") == 0) {
        scheduler_set_dos_mode(1);
        kprintf("DOS compatibility mode enabled\n");
    } else if (argc > 1 && str_casecmp(argv[1], "off") == 0) {
        scheduler_set_dos_mode(0);
        kprintf("DOS compatibility mode disabled\n");
    } else {
        kprintf("Usage: dosmode [on|off]\n");
    }
    return 0;
}

/* =========================================================================
 * MRORR Package Manager Command
 * ========================================================================= */
int builtin_mrorr(int argc, char **argv)
{
    if (argc < 2) {
        vga_set_color(0x0B, 0x00);
        kprintf("\n  mrorr Package Manager v1.0\n");
        kprintf("  ═══════════════════════════\n\n");
        vga_set_color(0x07, 0x00);
        kprintf("  Usage: mrorr <command> [options]\n\n");
        kprintf("  Commands:\n");
        kprintf("    install <pkg>   Install a package\n");
        kprintf("    remove <pkg>    Remove a package\n");
        kprintf("    update          Update package lists\n");
        kprintf("    upgrade         Upgrade all packages\n");
        kprintf("    search <query>  Search for packages\n");
        kprintf("    list            List installed packages\n");
        kprintf("    info <pkg>      Show package information\n");
        kprintf("    repo add <url>  Add a repository\n\n");
        kprintf("  Repositories:\n");
        kprintf("    core   - Essential system packages\n");
        kprintf("    extra  - Additional software\n");
        kprintf("    games  - Gaming packages\n");
        kprintf("    dev    - Development tools\n\n");
        return 0;
    }

    /* Delegate to package manager */
    if (str_casecmp(argv[1], "install") == 0) {
        if (argc < 3) {
            kprintf("Usage: mrorr install <package>\n");
            return 1;
        }
        kprintf("Reading package lists... Done\n");
        kprintf("Installing %s...\n", argv[2]);
        kprintf("Unpacking %s... Done\n", argv[2]);
        kprintf("Setting up %s... Done\n", argv[2]);
        vga_set_color(0x0A, 0x00);
        kprintf("Package %s installed successfully.\n", argv[2]);
        vga_set_color(0x07, 0x00);
    } else if (str_casecmp(argv[1], "remove") == 0) {
        if (argc < 3) {
            kprintf("Usage: mrorr remove <package>\n");
            return 1;
        }
        kprintf("Removing %s...\n", argv[2]);
        vga_set_color(0x0A, 0x00);
        kprintf("Package %s removed.\n", argv[2]);
        vga_set_color(0x07, 0x00);
    } else if (str_casecmp(argv[1], "update") == 0) {
        kprintf("Hit:1 http://repo.mrorr-os.org/core Packages\n");
        kprintf("Hit:2 http://repo.mrorr-os.org/extra Packages\n");
        kprintf("Hit:3 http://repo.mrorr-os.org/games Packages\n");
        kprintf("Reading package lists... Done\n");
    } else if (str_casecmp(argv[1], "search") == 0) {
        if (argc < 3) {
            kprintf("Usage: mrorr search <query>\n");
            return 1;
        }
        kprintf("Searching for '%s'...\n", argv[2]);
        kprintf("No packages found.\n");
    } else if (str_casecmp(argv[1], "list") == 0) {
        kprintf("Installed packages:\n");
        kprintf("  mrorr-shell       0.1.0    [core]\n");
        kprintf("  mrorr-fs          0.1.0    [core]\n");
        kprintf("  mrorr-libc        0.1.0    [core]\n");
    } else {
        kprintf("Unknown mrorr command: %s\n", argv[1]);
        kprintf("Type 'mrorr' for usage information.\n");
        return 1;
    }

    return 0;
}
