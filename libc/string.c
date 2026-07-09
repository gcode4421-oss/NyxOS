/*
 * NyxOS Kernel - String Library (libc subset)
 * Copyright (c) 2024 NyxOS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Freestanding C string/memory functions for kernel use.
 * No dependency on external libc. Optimized for common cases.
 */

#include "../include/types.h"

/* =========================================================================
 * Memory Operations
 * ========================================================================= */

/*
 * Fill memory with a byte value
 */
void *memset(void *dest, int c, size_t n)
{
    uint8_t *d = (uint8_t *)dest;

    /* Optimize for aligned writes */
    while (n >= 8 && ((uintptr_t)d & 7)) {
        *d++ = (uint8_t)c;
        n--;
    }

    /* Write 8 bytes at a time if aligned */
    if (n >= 8 && ((uintptr_t)d & 7) == 0) {
        uint64_t pattern = (uint8_t)c;
        pattern |= pattern << 8;
        pattern |= pattern << 16;
        pattern |= pattern << 32;

        uint64_t *d64 = (uint64_t *)d;
        while (n >= 8) {
            *d64++ = pattern;
            n -= 8;
        }
        d = (uint8_t *)d64;
    }

    /* Write remaining bytes */
    while (n--)
        *d++ = (uint8_t)c;

    return dest;
}

/*
 * Copy memory (non-overlapping)
 */
void *memcpy(void *dest, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dest;
    const uint8_t *s = (const uint8_t *)src;

    /* Optimize for aligned copies */
    while (n >= 8 && (((uintptr_t)d | (uintptr_t)s) & 7)) {
        *d++ = *s++;
        n--;
    }

    if (n >= 8 && ((uintptr_t)d & 7) == 0 && ((uintptr_t)s & 7) == 0) {
        uint64_t *d64 = (uint64_t *)d;
        const uint64_t *s64 = (const uint64_t *)s;

        while (n >= 64) {
            d64[0] = s64[0];
            d64[1] = s64[1];
            d64[2] = s64[2];
            d64[3] = s64[3];
            d64[4] = s64[4];
            d64[5] = s64[5];
            d64[6] = s64[6];
            d64[7] = s64[7];
            d64 += 8;
            s64 += 8;
            n -= 64;
        }

        while (n >= 8) {
            *d64++ = *s64++;
            n -= 8;
        }

        d = (uint8_t *)d64;
        s = (const uint8_t *)s64;
    }

    while (n--)
        *d++ = *s++;

    return dest;
}

/*
 * Copy memory (handles overlapping regions)
 */
void *memmove(void *dest, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dest;
    const uint8_t *s = (const uint8_t *)src;

    if (d == s || n == 0)
        return dest;

    if (d < s || d >= s + n) {
        /* Non-overlapping or dest before src: copy forward */
        return memcpy(dest, src, n);
    }

    /* Overlapping and dest after src: copy backward */
    d += n;
    s += n;
    while (n--)
        *--d = *--s;

    return dest;
}

/*
 * Compare memory regions
 */
int memcmp(const void *s1, const void *s2, size_t n)
{
    const uint8_t *a = (const uint8_t *)s1;
    const uint8_t *b = (const uint8_t *)s2;

    while (n--) {
        if (*a != *b)
            return *a - *b;
        a++;
        b++;
    }
    return 0;
}

/*
 * Find byte in memory
 */
void *memchr(const void *s, int c, size_t n)
{
    const uint8_t *p = (const uint8_t *)s;
    uint8_t ch = (uint8_t)c;

    while (n--) {
        if (*p == ch)
            return (void *)p;
        p++;
    }
    return NULL;
}

/*
 * Set memory to zero (optimized)
 */
void bzero(void *s, size_t n)
{
    memset(s, 0, n);
}

/* =========================================================================
 * String Operations
 * ========================================================================= */

/*
 * Get string length
 */
size_t strlen(const char *s)
{
    const char *p = s;
    while (*p) p++;
    return (size_t)(p - s);
}

/*
 * Get string length with maximum
 */
size_t strnlen(const char *s, size_t maxlen)
{
    const char *p = s;
    while (maxlen-- && *p) p++;
    return (size_t)(p - s);
}

/*
 * Copy string
 */
char *strcpy(char *dest, const char *src)
{
    char *d = dest;
    while ((*d++ = *src++))
        ;
    return dest;
}

/*
 * Copy string with maximum length
 */
char *strncpy(char *dest, const char *src, size_t n)
{
    char *d = dest;
    while (n && (*d = *src)) {
        d++;
        src++;
        n--;
    }
    while (n--)
        *d++ = '\0';
    return dest;
}

/*
 * Concatenate strings
 */
char *strcat(char *dest, const char *src)
{
    char *d = dest;
    while (*d) d++;
    while ((*d++ = *src++))
        ;
    return dest;
}

/*
 * Concatenate strings with maximum length
 */
char *strncat(char *dest, const char *src, size_t n)
{
    char *d = dest;
    while (*d) d++;
    while (n-- && (*d = *src)) {
        d++;
        src++;
    }
    *d = '\0';
    return dest;
}

/*
 * Compare strings
 */
int strcmp(const char *s1, const char *s2)
{
    while (*s1 && *s1 == *s2) {
        s1++;
        s2++;
    }
    return (unsigned char)*s1 - (unsigned char)*s2;
}

/*
 * Compare strings with maximum length
 */
int strncmp(const char *s1, const char *s2, size_t n)
{
    while (n && *s1 && *s1 == *s2) {
        s1++;
        s2++;
        n--;
    }
    if (n == 0)
        return 0;
    return (unsigned char)*s1 - (unsigned char)*s2;
}

/*
 * Case-insensitive string comparison
 */
int strcasecmp(const char *s1, const char *s2)
{
    while (*s1 && *s2) {
        char c1 = *s1, c2 = *s2;
        if (c1 >= 'A' && c1 <= 'Z') c1 += 32;
        if (c2 >= 'A' && c2 <= 'Z') c2 += 32;
        if (c1 != c2)
            return (unsigned char)c1 - (unsigned char)c2;
        s1++;
        s2++;
    }
    return (unsigned char)*s1 - (unsigned char)*s2;
}

/*
 * Case-insensitive compare with max length
 */
int strncasecmp(const char *s1, const char *s2, size_t n)
{
    while (n && *s1 && *s2) {
        char c1 = *s1, c2 = *s2;
        if (c1 >= 'A' && c1 <= 'Z') c1 += 32;
        if (c2 >= 'A' && c2 <= 'Z') c2 += 32;
        if (c1 != c2)
            return (unsigned char)c1 - (unsigned char)c2;
        s1++;
        s2++;
        n--;
    }
    if (n == 0) return 0;

    char c1 = *s1, c2 = *s2;
    if (c1 >= 'A' && c1 <= 'Z') c1 += 32;
    if (c2 >= 'A' && c2 <= 'Z') c2 += 32;
    return (unsigned char)c1 - (unsigned char)c2;
}

/*
 * Find character in string
 */
char *strchr(const char *s, int c)
{
    while (*s) {
        if (*s == (char)c)
            return (char *)s;
        s++;
    }
    return (c == '\0') ? (char *)s : NULL;
}

/*
 * Find last occurrence of character in string
 */
char *strrchr(const char *s, int c)
{
    const char *last = NULL;
    while (*s) {
        if (*s == (char)c)
            last = s;
        s++;
    }
    if (c == '\0')
        return (char *)s;
    return (char *)last;
}

/*
 * Find substring
 */
char *strstr(const char *haystack, const char *needle)
{
    if (!*needle)
        return (char *)haystack;

    size_t needle_len = strlen(needle);

    while (*haystack) {
        if (*haystack == *needle) {
            if (strncmp(haystack, needle, needle_len) == 0)
                return (char *)haystack;
        }
        haystack++;
    }
    return NULL;
}

/*
 * Duplicate a string (allocates memory)
 */
extern void *kmalloc(size_t size);

char *strdup(const char *s)
{
    size_t len = strlen(s) + 1;
    char *d = (char *)kmalloc(len);
    if (d)
        memcpy(d, s, len);
    return d;
}

/*
 * Tokenize a string
 */
char *strtok_r(char *str, const char *delim, char **saveptr)
{
    if (!str)
        str = *saveptr;

    /* Skip leading delimiters */
    while (*str && strchr(delim, *str))
        str++;

    if (!*str) {
        *saveptr = str;
        return NULL;
    }

    /* Find end of token */
    char *token = str;
    while (*str && !strchr(delim, *str))
        str++;

    if (*str) {
        *str = '\0';
        *saveptr = str + 1;
    } else {
        *saveptr = str;
    }

    return token;
}

/* =========================================================================
 * String to Number Conversion
 * ========================================================================= */

/*
 * Convert string to long integer
 */
long strtol(const char *nptr, char **endptr, int base)
{
    const char *s = nptr;
    long result = 0;
    int sign = 1;

    /* Skip whitespace */
    while (*s == ' ' || *s == '\t' || *s == '\n')
        s++;

    /* Handle sign */
    if (*s == '-') {
        sign = -1;
        s++;
    } else if (*s == '+') {
        s++;
    }

    /* Handle base prefix */
    if (base == 0 || base == 16) {
        if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
            base = 16;
            s += 2;
        } else if (base == 0) {
            base = (s[0] == '0') ? 8 : 10;
        }
    }

    if (base == 0)
        base = 10;

    /* Convert digits */
    while (*s) {
        int digit;
        if (*s >= '0' && *s <= '9')
            digit = *s - '0';
        else if (*s >= 'a' && *s <= 'z')
            digit = *s - 'a' + 10;
        else if (*s >= 'A' && *s <= 'Z')
            digit = *s - 'A' + 10;
        else
            break;

        if (digit >= base)
            break;

        result = result * base + digit;
        s++;
    }

    if (endptr)
        *endptr = (char *)s;

    return sign * result;
}

/*
 * Convert string to unsigned long
 */
unsigned long strtoul(const char *nptr, char **endptr, int base)
{
    return (unsigned long)strtol(nptr, endptr, base);
}

/*
 * Convert string to integer
 */
int atoi(const char *nptr)
{
    return (int)strtol(nptr, NULL, 10);
}

/*
 * Convert string to long
 */
long atol(const char *nptr)
{
    return strtol(nptr, NULL, 10);
}

/* =========================================================================
 * Number to String Conversion
 * ========================================================================= */

/*
 * Convert integer to string (non-standard but useful)
 */
char *itoa(int value, char *str, int base)
{
    char *p = str;
    char *p1, *p2;
    unsigned int uvalue;
    bool negative = false;

    if (base < 2 || base > 36) {
        *str = '\0';
        return str;
    }

    if (value < 0 && base == 10) {
        negative = true;
        uvalue = (unsigned int)(-(value + 1)) + 1;
    } else {
        uvalue = (unsigned int)value;
    }

    /* Generate digits in reverse order */
    do {
        unsigned int digit = uvalue % base;
        *p++ = (digit < 10) ? ('0' + digit) : ('a' + digit - 10);
        uvalue /= base;
    } while (uvalue);

    if (negative)
        *p++ = '-';

    *p = '\0';

    /* Reverse the string */
    p1 = str;
    p2 = p - 1;
    while (p1 < p2) {
        char tmp = *p1;
        *p1++ = *p2;
        *p2-- = tmp;
    }

    return str;
}

/* =========================================================================
 * snprintf - Formatted string output to buffer
 * ========================================================================= */

static void put_char(char **buf, size_t *remaining, char c)
{
    if (*remaining > 1) {
        **buf = c;
        (*buf)++;
        (*remaining)--;
    }
}

static void put_string(char **buf, size_t *remaining, const char *s)
{
    while (*s)
        put_char(buf, remaining, *s++);
}

static void put_number(char **buf, size_t *remaining,
                        uint64_t value, int base, bool uppercase,
                        int width, char pad_char, bool negative)
{
    char tmp[65];
    int len = 0;
    const char *digits = uppercase ?
        "0123456789ABCDEF" : "0123456789abcdef";

    if (value == 0) {
        tmp[len++] = '0';
    } else {
        while (value > 0) {
            tmp[len++] = digits[value % base];
            value /= base;
        }
    }

    if (negative)
        tmp[len++] = '-';

    /* Pad */
    while (len < width)
        tmp[len++] = pad_char;

    /* Output in reverse */
    while (len > 0)
        put_char(buf, remaining, tmp[--len]);
}

int snprintf(char *buf, size_t size, const char *fmt, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, fmt);

    char *p = buf;
    size_t remaining = size;

    while (*fmt && remaining > 1) {
        if (*fmt != '%') {
            put_char(&p, &remaining, *fmt++);
            continue;
        }
        fmt++;

        /* Parse flags */
        bool pad_zero = false;
        bool left_align = false;
        bool show_sign = false;
        bool alt_form = false;

        while (*fmt == '0' || *fmt == '-' || *fmt == '+' ||
               *fmt == ' ' || *fmt == '#') {
            if (*fmt == '0') pad_zero = true;
            if (*fmt == '-') left_align = true;
            if (*fmt == '+') show_sign = true;
            if (*fmt == '#') alt_form = true;
            fmt++;
        }

        (void)show_sign;
        (void)alt_form;

        /* Parse width */
        int width = 0;
        if (*fmt == '*') {
            width = __builtin_va_arg(args, int);
            fmt++;
        } else {
            while (*fmt >= '0' && *fmt <= '9') {
                width = width * 10 + (*fmt - '0');
                fmt++;
            }
        }

        /* Parse precision */
        int precision = -1;
        if (*fmt == '.') {
            fmt++;
            precision = 0;
            if (*fmt == '*') {
                precision = __builtin_va_arg(args, int);
                fmt++;
            } else {
                while (*fmt >= '0' && *fmt <= '9') {
                    precision = precision * 10 + (*fmt - '0');
                    fmt++;
                }
            }
        }

        /* Parse length modifier */
        bool is_long = false;
        bool is_longlong = false;
        bool is_short = false;
        if (*fmt == 'l') {
            is_long = true;
            fmt++;
            if (*fmt == 'l') {
                is_longlong = true;
                fmt++;
            }
        } else if (*fmt == 'h') {
            is_short = true;
            fmt++;
            if (*fmt == 'h') fmt++;
        } else if (*fmt == 'z') {
            is_long = (sizeof(size_t) == 8);
            fmt++;
        }

        char pad = pad_zero ? '0' : ' ';

        switch (*fmt) {
        case 'd':
        case 'i': {
            int64_t val;
            if (is_longlong) val = __builtin_va_arg(args, long long);
            else if (is_long) val = __builtin_va_arg(args, long);
            else if (is_short) val = (short)__builtin_va_arg(args, int);
            else val = __builtin_va_arg(args, int);

            bool neg = val < 0;
            if (neg) val = -val;
            put_number(&p, &remaining, (uint64_t)val, 10, false,
                       width, pad, neg);
            break;
        }

        case 'u': {
            uint64_t val;
            if (is_longlong) val = __builtin_va_arg(args, unsigned long long);
            else if (is_long) val = __builtin_va_arg(args, unsigned long);
            else if (is_short) val = (unsigned short)__builtin_va_arg(args, unsigned int);
            else val = __builtin_va_arg(args, unsigned int);

            put_number(&p, &remaining, val, 10, false, width, pad, false);
            break;
        }

        case 'x':
        case 'X': {
            uint64_t val;
            if (is_longlong) val = __builtin_va_arg(args, unsigned long long);
            else if (is_long) val = __builtin_va_arg(args, unsigned long);
            else val = __builtin_va_arg(args, unsigned int);

            if (alt_form && val != 0) {
                put_char(&p, &remaining, '0');
                put_char(&p, &remaining, (*fmt == 'X') ? 'X' : 'x');
            }
            put_number(&p, &remaining, val, 16, *fmt == 'X',
                       width, pad, false);
            break;
        }

        case 'o': {
            uint64_t val;
            if (is_longlong) val = __builtin_va_arg(args, unsigned long long);
            else if (is_long) val = __builtin_va_arg(args, unsigned long);
            else val = __builtin_va_arg(args, unsigned int);

            put_number(&p, &remaining, val, 8, false, width, pad, false);
            break;
        }

        case 'p': {
            uintptr_t val = (uintptr_t)__builtin_va_arg(args, void *);
            put_char(&p, &remaining, '0');
            put_char(&p, &remaining, 'x');
            put_number(&p, &remaining, val, 16, false,
                       sizeof(void *) * 2, '0', false);
            break;
        }

        case 's': {
            const char *s = __builtin_va_arg(args, const char *);
            if (!s) s = "(null)";

            int slen = (int)strlen(s);
            if (precision >= 0 && slen > precision)
                slen = precision;

            if (!left_align) {
                while (slen < width--) put_char(&p, &remaining, ' ');
            }
            for (int i = 0; i < slen; i++)
                put_char(&p, &remaining, s[i]);
            if (left_align) {
                while (slen < width--) put_char(&p, &remaining, ' ');
            }
            break;
        }

        case 'c':
            put_char(&p, &remaining, (char)__builtin_va_arg(args, int));
            break;

        case '%':
            put_char(&p, &remaining, '%');
            break;

        case 'n': {
            int *np = __builtin_va_arg(args, int *);
            if (np) *np = (int)(size - remaining);
            break;
        }

        default:
            put_char(&p, &remaining, '%');
            put_char(&p, &remaining, *fmt);
            break;
        }

        fmt++;
    }

    /* Null-terminate */
    if (size > 0)
        *p = '\0';

    __builtin_va_end(args);
    return (int)(size - remaining);
}

/* sprintf - same as snprintf but with unlimited size */
int sprintf(char *buf, const char *fmt, ...)
{
    return snprintf(buf, (size_t)-1, fmt);
}
