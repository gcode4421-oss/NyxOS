/*
 * NyxOS Kernel - Physical Memory Manager (PMM)
 * Copyright (c) 2024 NyxOS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Buddy allocator system for physical page frame management.
 * Tracks pages with minimal overhead (< 2MB for page tracking).
 * Supports allocation of single pages and contiguous multi-page blocks.
 *
 * Memory overhead: Uses a bitmap where 1 bit = 1 page (4KB).
 * For 4GB RAM: 4GB / 4KB = 1M pages = 128KB bitmap.
 */

#include "../../include/kernel.h"
#include "../../include/types.h"

/* =========================================================================
 * Configuration
 * ========================================================================= */

/* Maximum supported RAM: 4GB (can be extended) */
#define PMM_MAX_PAGES           (4ULL * 1024 * 1024 * 1024 / PAGE_SIZE)
#define PMM_BITMAP_SIZE         (PMM_MAX_PAGES / 8)  /* 128KB for 4GB */

/* Buddy allocator orders (2^order pages) */
#define PMM_MAX_ORDER           11  /* Max allocation: 2^10 * 4KB = 4MB */
#define PMM_MIN_ORDER           0   /* Min allocation: 1 page = 4KB */

/* Page flags */
#define PAGE_FLAG_FREE          0x00
#define PAGE_FLAG_USED          0x01
#define PAGE_FLAG_RESERVED      0x02
#define PAGE_FLAG_KERNEL        0x04
#define PAGE_FLAG_DMA           0x08

/* =========================================================================
 * Data Structures
 * ========================================================================= */

/* Free list entry for buddy allocator */
typedef struct free_block {
    struct free_block *next;
    struct free_block *prev;
} free_block_t;

/* PMM statistics */
typedef struct {
    uint64_t total_pages;
    uint64_t free_pages;
    uint64_t reserved_pages;
    uint64_t kernel_pages;
    uint64_t alloc_count;
    uint64_t free_count;
    uint64_t alloc_failures;
} pmm_stats_t;

/* =========================================================================
 * Global State
 * ========================================================================= */

/* Page bitmap: 1 = used, 0 = free */
static uint8_t pmm_bitmap[PMM_BITMAP_SIZE] ALIGNED(4096);

/* Buddy allocator free lists (one per order) */
static free_block_t pmm_free_lists[PMM_MAX_ORDER + 1];

/* Base physical address of managed memory */
static phys_addr_t pmm_base_addr;

/* Total size of managed memory */
static size_t pmm_total_size;

/* Number of managed pages */
static size_t pmm_num_pages;

/* Statistics */
static pmm_stats_t pmm_stats;

/* Lock for thread safety */
static spinlock_t pmm_lock = SPINLOCK_INIT("pmm");

/* =========================================================================
 * Bitmap Operations
 * ========================================================================= */

static inline void bitmap_set(size_t page_idx)
{
    pmm_bitmap[page_idx / 8] |= (1 << (page_idx % 8));
}

static inline void bitmap_clear(size_t page_idx)
{
    pmm_bitmap[page_idx / 8] &= ~(1 << (page_idx % 8));
}

static inline int bitmap_test(size_t page_idx)
{
    return (pmm_bitmap[page_idx / 8] >> (page_idx % 8)) & 1;
}

static inline void bitmap_set_range(size_t start, size_t count)
{
    for (size_t i = start; i < start + count; i++)
        bitmap_set(i);
}

static inline void bitmap_clear_range(size_t start, size_t count)
{
    for (size_t i = start; i < start + count; i++)
        bitmap_clear(i);
}

/* =========================================================================
 * Address/Index Conversions
 * ========================================================================= */

static inline phys_addr_t page_to_phys(size_t page_idx)
{
    return pmm_base_addr + (page_idx * PAGE_SIZE);
}

static inline size_t phys_to_page(phys_addr_t addr)
{
    return (addr - pmm_base_addr) / PAGE_SIZE;
}

/* =========================================================================
 * Buddy Allocator Implementation
 * ========================================================================= */

/* Initialize free list */
static void free_list_init(free_block_t *list)
{
    list->next = list;
    list->prev = list;
}

/* Add block to free list */
static void free_list_add(free_block_t *list, free_block_t *block)
{
    block->next = list->next;
    block->prev = list;
    list->next->prev = block;
    list->next = block;
}

/* Remove block from free list */
static void free_list_remove(free_block_t *block)
{
    block->prev->next = block->next;
    block->next->prev = block->prev;
    block->next = block;
    block->prev = block;
}

/* Check if free list is empty */
static inline int free_list_empty(free_block_t *list)
{
    return list->next == list;
}

/* Pop first block from free list */
static free_block_t *free_list_pop(free_block_t *list)
{
    if (free_list_empty(list))
        return NULL;

    free_block_t *block = list->next;
    free_list_remove(block);
    return block;
}

/* Get the buddy address for a given block */
static inline phys_addr_t get_buddy_addr(phys_addr_t addr, int order)
{
    size_t block_size = (1UL << order) * PAGE_SIZE;
    return addr ^ block_size;
}

/* Split a higher-order block into lower-order blocks */
static void buddy_split(phys_addr_t addr, int from_order, int to_order)
{
    for (int order = from_order; order > to_order; order--) {
        size_t half_size = (1UL << (order - 1)) * PAGE_SIZE;
        phys_addr_t buddy_addr = addr + half_size;

        /* Add the buddy half to the appropriate free list */
        free_block_t *buddy_block = (free_block_t *)(uintptr_t)buddy_addr;
        free_list_add(&pmm_free_lists[order - 1], buddy_block);

        /* Mark pages in bitmap as free */
        size_t buddy_page = phys_to_page(buddy_addr);
        size_t buddy_pages = half_size / PAGE_SIZE;
        bitmap_clear_range(buddy_page, buddy_pages);
    }
}

/* Try to merge a block with its buddy */
static phys_addr_t buddy_merge(phys_addr_t addr, int order)
{
    if (order >= PMM_MAX_ORDER)
        return addr;

    phys_addr_t buddy_addr = get_buddy_addr(addr, order);

    /* Check if buddy is within managed memory range */
    if (buddy_addr < pmm_base_addr ||
        buddy_addr >= pmm_base_addr + pmm_total_size)
        return addr;

    /* Check if buddy is free (all pages in buddy block are free) */
    size_t buddy_page = phys_to_page(buddy_addr);
    size_t block_pages = (1UL << order);

    /* Check if all pages in buddy block are free */
    for (size_t i = 0; i < block_pages; i++) {
        if (bitmap_test(buddy_page + i))
            return addr; /* Buddy is not fully free */
    }

    /* Remove buddy from free list */
    free_block_t *buddy_block = (free_block_t *)(uintptr_t)buddy_addr;
    free_list_remove(buddy_block);

    /* Merge: use the lower address */
    phys_addr_t merged_addr = (addr < buddy_addr) ? addr : buddy_addr;

    /* Recursively try to merge at next order */
    return buddy_merge(merged_addr, order + 1);
}

/* =========================================================================
 * Public API
 * ========================================================================= */

/*
 * Initialize the Physical Memory Manager
 *
 * @param start  Physical address of first managed page
 * @param size   Total size of managed memory in bytes
 * @return       STATUS_OK on success
 */
int pmm_init(phys_addr_t start, size_t size)
{
    /* Align start to page boundary */
    start = ALIGN(start, PAGE_SIZE);
    size = ALIGN_DOWN(size, PAGE_SIZE);

    pmm_base_addr = start;
    pmm_total_size = size;
    pmm_num_pages = size / PAGE_SIZE;

    if (pmm_num_pages > PMM_MAX_PAGES)
        pmm_num_pages = PMM_MAX_PAGES;

    /* Initialize bitmap - mark all as used initially */
    for (size_t i = 0; i < PMM_BITMAP_SIZE; i++)
        pmm_bitmap[i] = 0xFF;

    /* Initialize free lists */
    for (int i = 0; i <= PMM_MAX_ORDER; i++)
        free_list_init(&pmm_free_lists[i]);

    /* Mark pages as free and build buddy allocator */
    bitmap_clear_range(0, pmm_num_pages);

    /* Add pages to buddy allocator in largest possible blocks */
    size_t remaining = pmm_num_pages;
    phys_addr_t current = pmm_base_addr;

    while (remaining > 0) {
        /* Find the largest order that fits */
        int order = PMM_MAX_ORDER;
        while (order >= 0) {
            size_t block_pages = (1UL << order);
            size_t page_idx = phys_to_page(current);

            /* Block must be naturally aligned and fit in remaining */
            if (block_pages <= remaining &&
                (page_idx & (block_pages - 1)) == 0)
                break;
            order--;
        }

        if (order < 0) {
            /* Should not happen, but handle gracefully */
            break;
        }

        size_t block_pages = (1UL << order);
        free_block_t *block = (free_block_t *)(uintptr_t)current;
        free_list_add(&pmm_free_lists[order], block);

        current += block_pages * PAGE_SIZE;
        remaining -= block_pages;
    }

    /* Initialize statistics */
    pmm_stats.total_pages = pmm_num_pages;
    pmm_stats.free_pages = pmm_num_pages;
    pmm_stats.reserved_pages = 0;
    pmm_stats.kernel_pages = 0;
    pmm_stats.alloc_count = 0;
    pmm_stats.free_count = 0;
    pmm_stats.alloc_failures = 0;

    return STATUS_OK;
}

/*
 * Allocate a single physical page
 *
 * @return  Physical address of allocated page, or 0 on failure
 */
phys_addr_t pmm_alloc_page(void)
{
    return pmm_alloc_pages(1);
}

/*
 * Allocate contiguous physical pages
 *
 * @param count  Number of contiguous pages to allocate (rounded up to power of 2)
 * @return       Physical address of first page, or 0 on failure
 */
phys_addr_t pmm_alloc_pages(size_t count)
{
    if (count == 0)
        return 0;

    /* Round up to power of 2 */
    int order = 0;
    size_t needed = 1;
    while (needed < count) {
        needed <<= 1;
        order++;
    }

    if (order > PMM_MAX_ORDER)
        return 0;

    spin_lock(&pmm_lock);

    /* Find a free block of sufficient order */
    int current_order = order;
    while (current_order <= PMM_MAX_ORDER &&
           free_list_empty(&pmm_free_lists[current_order])) {
        current_order++;
    }

    if (current_order > PMM_MAX_ORDER) {
        /* No free block available */
        spin_unlock(&pmm_lock);
        pmm_stats.alloc_failures++;
        return 0;
    }

    /* Pop block from free list */
    free_block_t *block = free_list_pop(&pmm_free_lists[current_order]);
    phys_addr_t addr = (phys_addr_t)(uintptr_t)block;

    /* Split if we got a larger block than needed */
    if (current_order > order) {
        buddy_split(addr, current_order, order);
    }

    /* Mark pages as used in bitmap */
    size_t page_idx = phys_to_page(addr);
    size_t alloc_pages = (1UL << order);
    bitmap_set_range(page_idx, alloc_pages);

    /* Update statistics */
    pmm_stats.free_pages -= alloc_pages;
    pmm_stats.alloc_count++;

    spin_unlock(&pmm_lock);

    /* Zero the allocated memory */
    volatile uint8_t *mem = (volatile uint8_t *)(uintptr_t)addr;
    for (size_t i = 0; i < alloc_pages * PAGE_SIZE; i++)
        mem[i] = 0;

    return addr;
}

/*
 * Free a single physical page
 *
 * @param addr  Physical address of page to free
 */
void pmm_free_page(phys_addr_t addr)
{
    pmm_free_pages(addr, 1);
}

/*
 * Free contiguous physical pages
 *
 * @param addr   Physical address of first page
 * @param count  Number of pages to free
 */
void pmm_free_pages(phys_addr_t addr, size_t count)
{
    if (count == 0 || addr < pmm_base_addr ||
        addr >= pmm_base_addr + pmm_total_size)
        return;

    /* Round count up to power of 2 to match allocation */
    int order = 0;
    size_t block_pages = 1;
    while (block_pages < count) {
        block_pages <<= 1;
        order++;
    }

    spin_lock(&pmm_lock);

    /* Mark pages as free in bitmap */
    size_t page_idx = phys_to_page(addr);
    bitmap_clear_range(page_idx, block_pages);

    /* Try to merge with buddy */
    phys_addr_t merged_addr = buddy_merge(addr, order);

    /* Calculate final order after merging */
    int final_order = order;
    while (final_order < PMM_MAX_ORDER) {
        size_t merged_pages = (1UL << (final_order + 1));
        size_t merged_start = phys_to_page(merged_addr);
        bool all_free = true;

        for (size_t i = 0; i < merged_pages && all_free; i++) {
            if (bitmap_test(merged_start + i))
                all_free = false;
        }

        if (!all_free)
            break;
        final_order++;
    }

    /* Add merged block to appropriate free list */
    free_block_t *block = (free_block_t *)(uintptr_t)merged_addr;
    free_list_add(&pmm_free_lists[final_order], block);

    /* Update statistics */
    pmm_stats.free_pages += block_pages;
    pmm_stats.free_count++;

    spin_unlock(&pmm_lock);
}

/*
 * Reserve a range of physical pages (mark as used)
 *
 * @param start  Physical start address
 * @param size   Size in bytes
 * @return       STATUS_OK on success
 */
int pmm_reserve_region(phys_addr_t start, size_t size)
{
    start = ALIGN_DOWN(start, PAGE_SIZE);
    size = ALIGN(size, PAGE_SIZE);

    if (start < pmm_base_addr)
        return STATUS_INVALID_ARG;

    spin_lock(&pmm_lock);

    size_t page_idx = phys_to_page(start);
    size_t pages = size / PAGE_SIZE;

    for (size_t i = 0; i < pages; i++) {
        if (page_idx + i < pmm_num_pages && !bitmap_test(page_idx + i)) {
            bitmap_set(page_idx + i);
            pmm_stats.free_pages--;
            pmm_stats.reserved_pages++;
        }
    }

    spin_unlock(&pmm_lock);
    return STATUS_OK;
}

/*
 * Get number of free pages
 */
size_t pmm_get_free_pages(void)
{
    return pmm_stats.free_pages;
}

/*
 * Get total number of managed pages
 */
size_t pmm_get_total_pages(void)
{
    return pmm_stats.total_pages;
}

/*
 * Get PMM statistics
 */
void pmm_get_stats(pmm_stats_t *stats)
{
    if (stats)
        *stats = pmm_stats;
}

/*
 * Check if a physical address is within managed memory
 */
int pmm_is_managed(phys_addr_t addr)
{
    return (addr >= pmm_base_addr &&
            addr < pmm_base_addr + pmm_total_size);
}

/*
 * Allocate pages for DMA (physically contiguous, low memory)
 */
phys_addr_t pmm_alloc_dma(size_t count, size_t max_addr)
{
    if (count == 0)
        return 0;

    /* Round up to power of 2 */
    int order = 0;
    size_t needed = 1;
    while (needed < count) {
        needed <<= 1;
        order++;
    }

    spin_lock(&pmm_lock);

    /* Search free lists for a block within DMA range */
    for (int current_order = order; current_order <= PMM_MAX_ORDER; current_order++) {
        free_block_t *list = &pmm_free_lists[current_order];
        free_block_t *block = list->next;

        while (block != list) {
            phys_addr_t addr = (phys_addr_t)(uintptr_t)block;
            size_t block_size = (1UL << current_order) * PAGE_SIZE;

            if (addr + block_size <= max_addr) {
                /* Found suitable block */
                free_list_remove(block);

                if (current_order > order)
                    buddy_split(addr, current_order, order);

                size_t page_idx = phys_to_page(addr);
                size_t alloc_pages = (1UL << order);
                bitmap_set_range(page_idx, alloc_pages);

                pmm_stats.free_pages -= alloc_pages;
                pmm_stats.alloc_count++;

                spin_unlock(&pmm_lock);
                return addr;
            }

            block = block->next;
        }
    }

    spin_unlock(&pmm_lock);
    pmm_stats.alloc_failures++;
    return 0;
}
