/*
 * NyxOS Kernel - Core Type Definitions
 * Copyright (c) 2024 NyxOS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Fundamental types used throughout the kernel.
 */

#ifndef _NYXOS_TYPES_H
#define _NYXOS_TYPES_H

/* Fixed-width integer types */
typedef unsigned char           uint8_t;
typedef signed char             int8_t;
typedef unsigned short          uint16_t;
typedef signed short            int16_t;
typedef unsigned int            uint32_t;
typedef signed int              int32_t;
typedef unsigned long long      uint64_t;
typedef signed long long        int64_t;

/* Size types */
typedef unsigned long           size_t;
typedef signed long             ssize_t;
typedef signed long             ptrdiff_t;

/* Physical and virtual address types */
typedef uint64_t                phys_addr_t;
typedef uint64_t                virt_addr_t;
typedef uint64_t                dma_addr_t;

/* Process/Thread IDs */
typedef int32_t                 pid_t;
typedef int32_t                 tid_t;
typedef int32_t                 uid_t;
typedef int32_t                 gid_t;

/* File types */
typedef int64_t                 off_t;
typedef int64_t                 loff_t;
typedef uint32_t                mode_t;
typedef uint32_t                dev_t;
typedef uint32_t                ino_t;
typedef int32_t                 fd_t;

/* Time types */
typedef int64_t                 time_t;
typedef int64_t                 clock_t;
typedef uint64_t                ticks_t;

/* Boolean type for C */
#ifndef __cplusplus
#ifndef __bool_true_false_are_defined
typedef _Bool                   bool;
#define true                    1
#define false                   0
#define __bool_true_false_are_defined 1
#endif
#endif

/* NULL pointer */
#ifndef NULL
#define NULL                    ((void *)0)
#endif

/* Limits */
#define UINT8_MAX               0xFF
#define UINT16_MAX              0xFFFF
#define UINT32_MAX              0xFFFFFFFF
#define UINT64_MAX              0xFFFFFFFFFFFFFFFFULL
#define INT8_MIN                (-128)
#define INT8_MAX                127
#define INT16_MIN               (-32768)
#define INT16_MAX               32767
#define INT32_MIN               (-2147483647 - 1)
#define INT32_MAX               2147483647
#define INT64_MIN               (-9223372036854775807LL - 1)
#define INT64_MAX               9223372036854775807LL
#define SIZE_MAX                UINT64_MAX

/* Page size constants */
#define PAGE_SIZE               4096UL
#define PAGE_SHIFT              12
#define PAGE_MASK               (~(PAGE_SIZE - 1))

/* Kernel memory constants */
#define KERNEL_BASE             0xFFFFFFFF80000000ULL
#define KERNEL_VIRT_OFFSET      0xFFFF000000000000ULL

/* Alignment macros */
#define ALIGN(x, a)             (((x) + ((a) - 1)) & ~((a) - 1))
#define ALIGN_DOWN(x, a)        ((x) & ~((a) - 1))
#define IS_ALIGNED(x, a)        (((x) & ((a) - 1)) == 0)

/* Min/Max macros */
#define MIN(a, b)               ((a) < (b) ? (a) : (b))
#define MAX(a, b)               ((a) > (b) ? (a) : (b))
#define CLAMP(val, lo, hi)      (MIN(MAX(val, lo), hi))

/* Bit manipulation */
#define BIT(n)                  (1UL << (n))
#define BITS_PER_LONG           64
#define BIT_MASK(n)             (BIT(n) - 1)

/* Compiler attributes */
#define PACKED                  __attribute__((packed))
#define ALIGNED(n)              __attribute__((aligned(n)))
#define UNUSED                  __attribute__((unused))
#define NORETURN                __attribute__((noreturn))
#define LIKELY(x)               __builtin_expect(!!(x), 1)
#define UNLIKELY(x)             __builtin_expect(!!(x), 0)
#define WEAK                    __attribute__((weak))
#define SECTION(s)              __attribute__((section(s)))

/* Container of macro */
#define container_of(ptr, type, member) \
    ((type *)((char *)(ptr) - __builtin_offsetof(type, member)))

/* Array size */
#define ARRAY_SIZE(arr)         (sizeof(arr) / sizeof((arr)[0]))

/* Status codes */
typedef int32_t status_t;
#define STATUS_OK               0
#define STATUS_ERROR            (-1)
#define STATUS_NO_MEMORY        (-2)
#define STATUS_INVALID_ARG      (-3)
#define STATUS_NOT_FOUND        (-4)
#define STATUS_BUSY             (-5)
#define STATUS_TIMEOUT          (-6)
#define STATUS_PERMISSION       (-7)
#define STATUS_NOT_SUPPORTED    (-8)
#define STATUS_IO_ERROR         (-9)
#define STATUS_END_OF_FILE      (-10)

/* Doubly linked list node */
struct list_head {
    struct list_head *next;
    struct list_head *prev;
};

#define LIST_HEAD_INIT(name)    { &(name), &(name) }
#define LIST_HEAD(name)         struct list_head name = LIST_HEAD_INIT(name)

static inline void list_init(struct list_head *list)
{
    list->next = list;
    list->prev = list;
}

static inline void list_add(struct list_head *new_node, struct list_head *head)
{
    new_node->next = head->next;
    new_node->prev = head;
    head->next->prev = new_node;
    head->next = new_node;
}

static inline void list_add_tail(struct list_head *new_node, struct list_head *head)
{
    new_node->next = head;
    new_node->prev = head->prev;
    head->prev->next = new_node;
    head->prev = new_node;
}

static inline void list_del(struct list_head *entry)
{
    entry->prev->next = entry->next;
    entry->next->prev = entry->prev;
    entry->next = entry;
    entry->prev = entry;
}

static inline int list_empty(const struct list_head *head)
{
    return head->next == head;
}

#define list_entry(ptr, type, member) \
    container_of(ptr, type, member)

#define list_for_each(pos, head) \
    for (pos = (head)->next; pos != (head); pos = pos->next)

#define list_for_each_safe(pos, n, head) \
    for (pos = (head)->next, n = pos->next; pos != (head); \
         pos = n, n = pos->next)

#define list_for_each_entry(pos, head, member) \
    for (pos = list_entry((head)->next, typeof(*pos), member); \
         &pos->member != (head); \
         pos = list_entry(pos->member.next, typeof(*pos), member))

#endif /* _NYXOS_TYPES_H */
