/*
 * NyxOS Kernel - VGA Text Mode Driver
 * Copyright (c) 2024 NyxOS Contributors
 * SPDX-License-Identifier: MIT
 *
 * VGA text mode driver for x86_64/x86.
 * Supports 80x25 text mode with 16-color foreground and 8-color background.
 * Also provides framebuffer support for ARM platforms via generic fbdev.
 */

#include "../../include/kernel.h"
#include "../../include/arch.h"
#include "../../include/types.h"

/* =========================================================================
 * VGA Hardware Constants
 * ========================================================================= */

#if defined(ARCH_X86_64) || defined(ARCH_X86)

#define VGA_MEMORY_BASE     0xB8000
#define VGA_WIDTH           80
#define VGA_HEIGHT          25
#define VGA_BUFFER_SIZE     (VGA_WIDTH * VGA_HEIGHT * 2)

/* VGA I/O ports */
#define VGA_PORT_MISC       0x3CC
#define VGA_PORT_SEQ_IDX    0x3C4
#define VGA_PORT_SEQ_DATA   0x3C5
#define VGA_PORT_CRTC_IDX   0x3D4
#define VGA_PORT_CRTC_DATA  0x3D5
#define VGA_PORT_ATTR_IDX   0x3C0
#define VGA_PORT_ATTR_DATA  0x3C1
#define VGA_PORT_GC_IDX     0x3CE
#define VGA_PORT_GC_DATA    0x3CF

/* VGA color codes (4-bit) */
#define VGA_BLACK           0x0
#define VGA_BLUE            0x1
#define VGA_GREEN           0x2
#define VGA_CYAN            0x3
#define VGA_RED             0x4
#define VGA_MAGENTA         0x5
#define VGA_BROWN           0x6
#define VGA_LIGHT_GRAY      0x7
#define VGA_DARK_GRAY       0x8
#define VGA_LIGHT_BLUE      0x9
#define VGA_LIGHT_GREEN     0xA
#define VGA_LIGHT_CYAN      0xB
#define VGA_LIGHT_RED       0xC
#define VGA_LIGHT_MAGENTA   0xD
#define VGA_YELLOW          0xE
#define VGA_WHITE           0xF

/* =========================================================================
 * VGA State
 * ========================================================================= */

static struct {
    uint16_t *buffer;           /* VGA text buffer (memory-mapped at 0xB8000) */
    uint32_t width;
    uint32_t height;
    uint32_t cursor_x;
    uint32_t cursor_y;
    uint8_t  color;             /* Current color attribute */
    bool     cursor_visible;
    bool     initialized;
    spinlock_t lock;
} vga;

/* =========================================================================
 * VGA Hardware Functions
 * ========================================================================= */

/* Make VGA color attribute byte */
static inline uint8_t vga_color(uint8_t fg, uint8_t bg)
{
    return (bg << 4) | (fg & 0x0F);
}

/* Make VGA character entry (char + attribute) */
static inline uint16_t vga_entry(char c, uint8_t color)
{
    return (uint16_t)c | ((uint16_t)color << 8);
}

/* Update hardware cursor position */
static void vga_update_cursor(void)
{
    uint16_t pos = vga.cursor_y * vga.width + vga.cursor_x;

    /* Set cursor location low byte */
    outb(VGA_PORT_CRTC_IDX, 0x0F);
    outb(VGA_PORT_CRTC_DATA, (uint8_t)(pos & 0xFF));

    /* Set cursor location high byte */
    outb(VGA_PORT_CRTC_IDX, 0x0E);
    outb(VGA_PORT_CRTC_DATA, (uint8_t)((pos >> 8) & 0xFF));
}

/* Enable/disable hardware cursor */
static void vga_set_cursor_visible(bool visible)
{
    outb(VGA_PORT_CRTC_IDX, 0x0A);
    if (visible) {
        outb(VGA_PORT_CRTC_DATA, 0x00); /* Cursor scanline start */
    } else {
        outb(VGA_PORT_CRTC_DATA, 0x20); /* Disable cursor (bit 5) */
    }
    vga.cursor_visible = visible;
}

/* Scroll the screen up by one line */
static void vga_scroll(void)
{
    if (vga.cursor_y < vga.height)
        return;

    /* Move all lines up by one */
    for (uint32_t y = 0; y < vga.height - 1; y++) {
        for (uint32_t x = 0; x < vga.width; x++) {
            vga.buffer[y * vga.width + x] =
                vga.buffer[(y + 1) * vga.width + x];
        }
    }

    /* Clear the last line */
    uint16_t blank = vga_entry(' ', vga.color);
    for (uint32_t x = 0; x < vga.width; x++) {
        vga.buffer[(vga.height - 1) * vga.width + x] = blank;
    }

    vga.cursor_y = vga.height - 1;
}

/* =========================================================================
 * Public API
 * ========================================================================= */

/*
 * Initialize VGA text mode
 */
int vga_init(void)
{
    vga.buffer = (uint16_t *)VGA_MEMORY_BASE;
    vga.width = VGA_WIDTH;
    vga.height = VGA_HEIGHT;
    vga.cursor_x = 0;
    vga.cursor_y = 0;
    vga.color = vga_color(VGA_LIGHT_GRAY, VGA_BLACK);
    vga.cursor_visible = true;
    vga.lock = (spinlock_t)SPINLOCK_INIT("vga");
    vga.initialized = true;

    /* Clear screen */
    vga_clear();

    /* Show cursor */
    vga_set_cursor_visible(true);

    return STATUS_OK;
}

/*
 * Clear the screen
 */
void vga_clear(void)
{
    uint16_t blank = vga_entry(' ', vga.color);

    for (uint32_t i = 0; i < vga.width * vga.height; i++)
        vga.buffer[i] = blank;

    vga.cursor_x = 0;
    vga.cursor_y = 0;
    vga_update_cursor();
}

/*
 * Set foreground and background colors
 */
void vga_set_color(uint8_t fg, uint8_t bg)
{
    vga.color = vga_color(fg, bg);
}

/*
 * Set cursor position
 */
void vga_set_cursor(uint32_t x, uint32_t y)
{
    vga.cursor_x = MIN(x, vga.width - 1);
    vga.cursor_y = MIN(y, vga.height - 1);
    vga_update_cursor();
}

/*
 * Put a single character on screen
 */
void vga_putchar(char c)
{
    if (!vga.initialized)
        return;

    spin_lock(&vga.lock);

    switch (c) {
    case '\n':
        vga.cursor_x = 0;
        vga.cursor_y++;
        break;

    case '\r':
        vga.cursor_x = 0;
        break;

    case '\t':
        /* Tab to next 8-column boundary */
        vga.cursor_x = (vga.cursor_x + 8) & ~7;
        if (vga.cursor_x >= vga.width) {
            vga.cursor_x = 0;
            vga.cursor_y++;
        }
        break;

    case '\b':
        if (vga.cursor_x > 0) {
            vga.cursor_x--;
            vga.buffer[vga.cursor_y * vga.width + vga.cursor_x] =
                vga_entry(' ', vga.color);
        }
        break;

    default:
        vga.buffer[vga.cursor_y * vga.width + vga.cursor_x] =
            vga_entry(c, vga.color);
        vga.cursor_x++;
        if (vga.cursor_x >= vga.width) {
            vga.cursor_x = 0;
            vga.cursor_y++;
        }
        break;
    }

    /* Scroll if needed */
    vga_scroll();
    vga_update_cursor();

    spin_unlock(&vga.lock);
}

/*
 * Put a string on screen
 */
void vga_puts(const char *s)
{
    while (*s) {
        vga_putchar(*s);
        s++;
    }
}

/*
 * VGA printf - simplified formatted output
 */
void vga_printf(const char *fmt, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, fmt);

    while (*fmt) {
        if (*fmt != '%') {
            if (*fmt == '\n')
                vga_putchar('\r');
            vga_putchar(*fmt++);
            continue;
        }

        fmt++;

        /* Parse width and flags */
        int width = 0;
        bool pad_zero = false;
        bool left_align = false;
        bool is_long = false;

        if (*fmt == '0') { pad_zero = true; fmt++; }
        if (*fmt == '-') { left_align = true; fmt++; }

        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (*fmt - '0');
            fmt++;
        }

        if (*fmt == 'l') { is_long = true; fmt++; }
        if (*fmt == 'l') { fmt++; } /* long long */

        char buf[64];
        int len = 0;

        switch (*fmt) {
        case 'd':
        case 'i': {
            int64_t val = is_long ? __builtin_va_arg(args, long) :
                                      __builtin_va_arg(args, int);
            bool neg = val < 0;
            if (neg) val = -val;

            char tmp[21];
            int tmp_len = 0;
            if (val == 0) { tmp[tmp_len++] = '0'; }
            while (val > 0) {
                tmp[tmp_len++] = '0' + (val % 10);
                val /= 10;
            }
            if (neg) buf[len++] = '-';
            for (int i = tmp_len - 1; i >= 0; i--)
                buf[len++] = tmp[i];
            break;
        }

        case 'u': {
            uint64_t val = is_long ? __builtin_va_arg(args, unsigned long) :
                                       __builtin_va_arg(args, unsigned int);
            char tmp[21];
            int tmp_len = 0;
            if (val == 0) { tmp[tmp_len++] = '0'; }
            while (val > 0) {
                tmp[tmp_len++] = '0' + (val % 10);
                val /= 10;
            }
            for (int i = tmp_len - 1; i >= 0; i--)
                buf[len++] = tmp[i];
            break;
        }

        case 'x':
        case 'X':
        case 'p': {
            uint64_t val;
            if (*fmt == 'p') {
                val = (uint64_t)(uintptr_t)__builtin_va_arg(args, void *);
                buf[len++] = '0';
                buf[len++] = 'x';
            } else {
                val = is_long ? __builtin_va_arg(args, uint64_t) :
                                  __builtin_va_arg(args, unsigned int);
            }
            const char *hex = (*fmt == 'X') ?
                "0123456789ABCDEF" : "0123456789abcdef";
            char tmp[17];
            int tmp_len = 0;
            if (val == 0) { tmp[tmp_len++] = '0'; }
            while (val > 0) {
                tmp[tmp_len++] = hex[val & 0xF];
                val >>= 4;
            }
            for (int i = tmp_len - 1; i >= 0; i--)
                buf[len++] = tmp[i];
            break;
        }

        case 's': {
            const char *s = __builtin_va_arg(args, const char *);
            if (!s) s = "(null)";
            while (*s && len < 62) buf[len++] = *s++;
            break;
        }

        case 'c':
            buf[len++] = (char)__builtin_va_arg(args, int);
            break;

        case '%':
            buf[len++] = '%';
            break;

        default:
            buf[len++] = '%';
            buf[len++] = *fmt;
            break;
        }
        buf[len] = '\0';

        /* Apply padding */
        if (width > len) {
            char pad = pad_zero ? '0' : ' ';
            if (!left_align) {
                for (int i = 0; i < width - len; i++)
                    vga_putchar(pad);
            }
            for (int i = 0; i < len; i++)
                vga_putchar(buf[i]);
            if (left_align) {
                for (int i = 0; i < width - len; i++)
                    vga_putchar(' ');
            }
        } else {
            for (int i = 0; i < len; i++)
                vga_putchar(buf[i]);
        }

        fmt++;
    }

    __builtin_va_end(args);
}

/*
 * Write a string at a specific position with specific color
 */
void vga_write_at(const char *s, uint32_t x, uint32_t y, uint8_t color)
{
    uint32_t ox = vga.cursor_x;
    uint32_t oy = vga.cursor_y;
    uint8_t oc = vga.color;

    vga.cursor_x = x;
    vga.cursor_y = y;
    vga.color = color;

    while (*s) {
        vga.buffer[vga.cursor_y * vga.width + vga.cursor_x] =
            vga_entry(*s, vga.color);
        vga.cursor_x++;
        if (vga.cursor_x >= vga.width) {
            vga.cursor_x = 0;
            vga.cursor_y++;
            if (vga.cursor_y >= vga.height)
                vga_scroll();
        }
        s++;
    }

    vga.cursor_x = ox;
    vga.cursor_y = oy;
    vga.color = oc;
    vga_update_cursor();
}

/*
 * Draw a horizontal line
 */
void vga_hline(uint32_t y, char ch, uint8_t color)
{
    uint16_t entry = vga_entry(ch, color);
    for (uint32_t x = 0; x < vga.width; x++)
        vga.buffer[y * vga.width + x] = entry;
}

/*
 * Draw a box
 */
void vga_box(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint8_t color)
{
    uint16_t h_entry = vga_entry(0xC4, color); /* ─ */
    uint16_t v_entry = vga_entry(0xB3, color); /* │ */
    uint16_t tl = vga_entry(0xDA, color);      /* ┌ */
    uint16_t tr = vga_entry(0xBF, color);      /* ┐ */
    uint16_t bl = vga_entry(0xC0, color);      /* └ */
    uint16_t br = vga_entry(0xD9, color);      /* ┘ */

    vga.buffer[y * vga.width + x] = tl;
    vga.buffer[y * vga.width + x + w - 1] = tr;
    vga.buffer[(y + h - 1) * vga.width + x] = bl;
    vga.buffer[(y + h - 1) * vga.width + x + w - 1] = br;

    for (uint32_t i = x + 1; i < x + w - 1; i++) {
        vga.buffer[y * vga.width + i] = h_entry;
        vga.buffer[(y + h - 1) * vga.width + i] = h_entry;
    }

    for (uint32_t i = y + 1; i < y + h - 1; i++) {
        vga.buffer[i * vga.width + x] = v_entry;
        vga.buffer[i * vga.width + x + w - 1] = v_entry;
    }
}

#else /* ARM platforms - use serial output only */

int vga_init(void) { return STATUS_OK; }
void vga_clear(void) {}
void vga_putchar(char c)
{
    /* On ARM, output goes to UART. See uart_arm.c */
    (void)c;
}
void vga_puts(const char *s) { (void)s; }
void vga_printf(const char *fmt, ...) { (void)fmt; }
void vga_set_color(uint8_t fg, uint8_t bg) { (void)fg; (void)bg; }
void vga_set_cursor(uint32_t x, uint32_t y) { (void)x; (void)y; }
void vga_write_at(const char *s, uint32_t x, uint32_t y, uint8_t c) { (void)s; (void)x; (void)y; (void)c; }
void vga_hline(uint32_t y, char ch, uint8_t color) { (void)y; (void)ch; (void)color; }
void vga_box(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint8_t c) { (void)x; (void)y; (void)w; (void)h; (void)c; }

#endif /* Architecture selection */
