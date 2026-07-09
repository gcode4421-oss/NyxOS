/*
 * NyxOS Kernel - DOS Compatibility Layer
 * Copyright (c) 2024 NyxOS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Provides MS-DOS API compatibility including:
 * - INT 21h handler (basic DOS API)
 * - Drive letter mapping
 * - 8.3 filename support
 * - DOS environment variables
 * - AUTOEXEC.BAT + CONFIG.SYS parsing
 */

#include "../include/kernel.h"
#include "../include/types.h"

/* DOS INT 21h function numbers */
#define DOS_FN_TERMINATE        0x00
#define DOS_FN_CHAR_OUTPUT      0x02
#define DOS_FN_CHAR_INPUT       0x01
#define DOS_FN_DIRECT_IO        0x06
#define DOS_FN_GET_DATE         0x2A
#define DOS_FN_GET_TIME         0x2C
#define DOS_FN_SET_DTA          0x1A
#define DOS_FN_FIND_FIRST       0x4E
#define DOS_FN_FIND_NEXT        0x4F
#define DOS_FN_GET_VERSION      0x30
#define DOS_FN_SET_VERIFY       0x2E
#define DOS_FN_OPEN_FILE        0x3D
#define DOS_FN_CLOSE_FILE       0x3E
#define DOS_FN_READ_FILE        0x3F
#define DOS_FN_WRITE_FILE       0x40
#define DOS_FN_DELETE_FILE      0x41
#define DOS_FN_SEEK             0x42
#define DOS_FN_GET_ATTR         0x43
#define DOS_FN_GET_PSP          0x62
#define DOS_FN_CHDIR            0x3B
#define DOS_FN_MKDIR            0x39
#define DOS_FN_RMDIR            0x3A
#define DOS_FN_GET_CWD          0x47

/* Drive mapping table */
typedef struct {
    char letter;                /* A-Z */
    char device[64];            /* Device path */
    char mount_point[128];      /* VFS mount point */
    bool active;
} dos_drive_t;

/* DOS environment block */
typedef struct {
    char *data;
    size_t size;
    size_t used;
} dos_env_t;

/* DOS state */
static struct {
    dos_drive_t drives[26];     /* A through Z */
    char current_drive;
    char cwd[260];
    dos_env_t environment;
    bool initialized;
    bool autoexec_parsed;
    bool config_parsed;
} dos;

/*
 * Initialize DOS compatibility layer
 */
int dos_compat_init(void)
{
    kprintf("[DOS] Initializing DOS compatibility layer\n");

    /* Clear state */
    for (int i = 0; i < 26; i++) {
        dos.drives[i].active = false;
        dos.drives[i].letter = 'A' + i;
    }

    /* Map default drives */
    dos.drives[0].active = true;  /* A: = floppy */
    dos.drives[0].letter = 'A';
    const char *floppy = "/dev/fd0";
    int i = 0;
    while (floppy[i] && i < 63) { dos.drives[0].device[i] = floppy[i]; i++; }
    dos.drives[0].device[i] = '\0';

    dos.drives[2].active = true;  /* C: = primary hard disk */
    dos.drives[2].letter = 'C';
    const char *hdd = "/dev/sda1";
    i = 0;
    while (hdd[i] && i < 63) { dos.drives[2].device[i] = hdd[i]; i++; }
    dos.drives[2].device[i] = '\0';

    const char *root = "/";
    i = 0;
    while (root[i] && i < 127) { dos.drives[2].mount_point[i] = root[i]; i++; }
    dos.drives[2].mount_point[i] = '\0';

    dos.current_drive = 'C';
    const char *cwd = "C:\\";
    i = 0;
    while (cwd[i] && i < 259) { dos.cwd[i] = cwd[i]; i++; }
    dos.cwd[i] = '\0';

    /* Initialize environment block */
    dos.environment.size = 1024;
    dos.environment.data = (char *)kmalloc(dos.environment.size);
    if (dos.environment.data) {
        dos.environment.used = 0;
        /* Set default DOS environment */
        const char *defaults[] = {
            "COMSPEC=C:\\COMMAND.COM",
            "PATH=C:\\;C:\\DOS;C:\\SYSTEM",
            "PROMPT=$P$G",
            "TEMP=C:\\TEMP",
            NULL
        };
        for (int d = 0; defaults[d]; d++) {
            const char *s = defaults[d];
            while (*s && dos.environment.used < dos.environment.size - 1) {
                dos.environment.data[dos.environment.used++] = *s++;
            }
            if (dos.environment.used < dos.environment.size)
                dos.environment.data[dos.environment.used++] = '\0';
        }
    }

    dos.initialized = true;

    kprintf("[DOS] Drive mapping: A:=floppy, C:=primary HDD\n");
    return STATUS_OK;
}

/*
 * Handle DOS INT 21h call (called from VM8086 or emulator)
 */
int dos_int21_handler(uint8_t function, uint16_t *ax, uint16_t *bx,
                      uint16_t *cx, uint16_t *dx)
{
    switch (function) {
    case DOS_FN_CHAR_OUTPUT:
        /* DL = character to output */
        vga_putchar((char)(*dx & 0xFF));
        return STATUS_OK;

    case DOS_FN_GET_VERSION:
        /* Return DOS version 6.22 compatible */
        *ax = 0x0616;  /* Version 6.22 */
        return STATUS_OK;

    case DOS_FN_GET_DATE:
        /* Return current date */
        *cx = 2024;    /* Year */
        *dx = 0x0101;  /* Month=1, Day=1 */
        return STATUS_OK;

    case DOS_FN_GET_TIME:
        /* Return current time */
        *cx = 0x0C00;  /* Hour=12, Min=0 */
        *dx = 0x0000;  /* Sec=0, 1/100=0 */
        return STATUS_OK;

    case DOS_FN_CHDIR:
        /* DS:DX = path (not implemented fully) */
        return STATUS_OK;

    case DOS_FN_GET_CWD:
        /* DS:SI = buffer for path */
        return STATUS_OK;

    default:
        klog(KLOG_DEBUG, "DOS", "Unhandled INT 21h function 0x%02x", function);
        return STATUS_NOT_SUPPORTED;
    }
}

/*
 * Parse AUTOEXEC.BAT
 */
int dos_parse_autoexec(const char *path)
{
    if (!path) path = "C:\\AUTOEXEC.BAT";

    kprintf("[DOS] Parsing %s\n", path);

    /* In a real implementation:
     * 1. Open file via VFS
     * 2. Read line by line
     * 3. Execute commands (SET, PATH, LOADHIGH, etc.)
     */

    dos.autoexec_parsed = true;
    return STATUS_OK;
}

/*
 * Parse CONFIG.SYS
 */
int dos_parse_config(const char *path)
{
    if (!path) path = "C:\\CONFIG.SYS";

    kprintf("[DOS] Parsing %s\n", path);

    /* In a real implementation:
     * 1. Open file via VFS
     * 2. Parse directives (DEVICE=, FILES=, BUFFERS=, etc.)
     * 3. Load device drivers
     */

    dos.config_parsed = true;
    return STATUS_OK;
}

/*
 * Convert 8.3 filename to long filename
 */
void dos_83_to_long(const char *name83, char *longname, size_t max)
{
    if (!name83 || !longname || max < 13)
        return;

    size_t i = 0;
    /* Copy name part (first 8 chars, trim spaces) */
    while (i < 8 && name83[i] && name83[i] != ' ') {
        longname[i] = name83[i];
        i++;
    }

    /* Check for extension */
    if (name83[8] && name83[8] != ' ') {
        longname[i++] = '.';
        for (int j = 8; j < 11 && name83[j] && name83[j] != ' '; j++)
            longname[i++] = name83[j];
    }

    longname[i] = '\0';
}

/*
 * Convert long filename to 8.3 format
 */
void dos_long_to_83(const char *longname, char *name83)
{
    if (!longname || !name83)
        return;

    /* Initialize with spaces */
    for (int i = 0; i < 11; i++)
        name83[i] = ' ';

    /* Copy name part */
    int i = 0;
    while (*longname && *longname != '.' && i < 8) {
        char c = *longname;
        if (c >= 'a' && c <= 'z') c -= 32;
        name83[i++] = c;
        longname++;
    }

    /* Find extension */
    const char *dot = longname;
    while (*dot && *dot != '.') dot++;
    if (*dot == '.') {
        dot++;
        int j = 8;
        while (*dot && j < 11) {
            char c = *dot;
            if (c >= 'a' && c <= 'z') c -= 32;
            name83[j++] = c;
            dot++;
        }
    }
}
