/*
 * NyxOS Kernel - Virtual Memory Manager (VMM)
 * Copyright (c) 2024 NyxOS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Manages virtual address spaces using 4-level page tables (x86_64)
 * or AArch64 translation tables (ARM64).
 *
 * x86_64: PML4 -> PDPT -> PD -> PT -> Page (4KB pages, 48-bit VA)
 * ARM64:  L0 -> L1 -> L2 -> L3 -> Page (4KB granule, 48-bit VA)
 */

#include "../../include/kernel.h"
#include "../../include/arch.h"
#include "../../include/types.h"

/* External PMM functions */
extern phys_addr_t pmm_alloc_page(void);
extern void pmm_free_page(phys_addr_t addr);

/* =========================================================================
 * x86_64 Page Table Definitions
 * ========================================================================= */
#if defined(ARCH_X86_64)

/* Page table entry */
typedef uint64_t pte_t;

/* Page table (512 entries x 8 bytes = 4KB) */
typedef struct {
    pte_t entries[512];
} page_table_t;

/* Page directory (PD) */
typedef struct {
    pte_t entries[512];
} page_directory_t;

/* Page Directory Pointer Table (PDPT) */
typedef struct {
    pte_t entries[512];
} pdpt_t;

/* Page Map Level 4 (PML4) */
typedef struct {
    pte_t entries[512];
} pml4_t;

/* Address space context */
typedef struct address_space {
    pml4_t *pml4;               /* Virtual address of PML4 */
    phys_addr_t pml4_phys;      /* Physical address of PML4 */
    uint64_t page_faults;
    uint64_t tlb_shootdowns;
    spinlock_t lock;
} address_space_t;

/* Kernel address space (shared across all processes) */
static address_space_t kernel_address_space;

/* Current address space */
static address_space_t *current_address_space;

/* Page table entry extraction macros */
#define PML4_INDEX(va)  (((va) >> 39) & 0x1FF)
#define PDPT_INDEX(va)  (((va) >> 30) & 0x1FF)
#define PD_INDEX(va)    (((va) >> 21) & 0x1FF)
#define PT_INDEX(va)    (((va) >> 12) & 0x1FF)

#define PTE_ADDR(pte)   ((pte) & 0x000FFFFFFFFFF000ULL)
#define PTE_FLAGS(pte)  ((pte) & 0xFFF0000000000FFFULL)

/* =========================================================================
 * x86_64 TLB Management
 * ========================================================================= */

static inline void tlb_invalidate_page(virt_addr_t addr)
{
    __asm__ volatile("invlpg (%0)" : : "r"(addr) : "memory");
}

static inline void tlb_flush_all(void)
{
    __asm__ volatile(
        "mov %%cr3, %%rax\n"
        "mov %%rax, %%cr3\n"
        ::: "rax", "memory"
    );
}

static inline void load_cr3(phys_addr_t pml4_phys)
{
    __asm__ volatile("mov %0, %%cr3" : : "r"(pml4_phys) : "memory");
}

/* =========================================================================
 * x86_64 Page Table Allocation
 * ========================================================================= */

static page_table_t *alloc_page_table(void)
{
    phys_addr_t phys = pmm_alloc_page();
    if (phys == 0)
        return NULL;

    /* Map the physical page temporarily to initialize it */
    page_table_t *pt = (page_table_t *)(uintptr_t)phys;
    /* In a real system we'd use the kernel mapping */

    /* Zero the page table */
    for (int i = 0; i < 512; i++)
        pt->entries[i] = 0;

    return pt;
}

/* Ensure all page table levels exist for a virtual address */
static pte_t *get_or_create_pte(pml4_t *pml4, virt_addr_t va, bool create)
{
    uint64_t pml4_idx = PML4_INDEX(va);
    uint64_t pdpt_idx = PDPT_INDEX(va);
    uint64_t pd_idx = PD_INDEX(va);
    uint64_t pt_idx = PT_INDEX(va);

    /* PML4 -> PDPT */
    if (!(pml4->entries[pml4_idx] & PTE_PRESENT)) {
        if (!create) return NULL;
        phys_addr_t pdpt_phys = pmm_alloc_page();
        if (pdpt_phys == 0) return NULL;
        pml4->entries[pml4_idx] = pdpt_phys | PTE_PRESENT | PTE_WRITABLE | PTE_USER;
    }

    pdpt_t *pdpt = (pdpt_t *)(uintptr_t)PTE_ADDR(pml4->entries[pml4_idx]);

    /* PDPT -> PD */
    if (!(pdpt->entries[pdpt_idx] & PTE_PRESENT)) {
        if (!create) return NULL;
        phys_addr_t pd_phys = pmm_alloc_page();
        if (pd_phys == 0) return NULL;
        pdpt->entries[pdpt_idx] = pd_phys | PTE_PRESENT | PTE_WRITABLE | PTE_USER;
    }

    page_directory_t *pd = (page_directory_t *)(uintptr_t)PTE_ADDR(pdpt->entries[pdpt_idx]);

    /* PD -> PT */
    if (!(pd->entries[pd_idx] & PTE_PRESENT)) {
        if (!create) return NULL;
        phys_addr_t pt_phys = pmm_alloc_page();
        if (pt_phys == 0) return NULL;
        pd->entries[pd_idx] = pt_phys | PTE_PRESENT | PTE_WRITABLE | PTE_USER;
    }

    page_table_t *pt = (page_table_t *)(uintptr_t)PTE_ADDR(pd->entries[pd_idx]);

    return &pt->entries[pt_idx];
}

/* =========================================================================
 * x86_64 VMM Implementation
 * ========================================================================= */

int vmm_init(void)
{
    kprintf("[VMM] Initializing virtual memory manager (x86_64)\n");

    /* The boot code already set up initial page tables.
     * We use the existing PML4 from CR3. */
    uint64_t cr3;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));

    kernel_address_space.pml4 = (pml4_t *)(uintptr_t)cr3;
    kernel_address_space.pml4_phys = cr3 & 0x000FFFFFFFFFF000ULL;
    kernel_address_space.page_faults = 0;
    kernel_address_space.tlb_shootdowns = 0;
    kernel_address_space.lock = (spinlock_t)SPINLOCK_INIT("vmm_kernel");

    current_address_space = &kernel_address_space;

    kprintf("[VMM] Kernel PML4 at phys 0x%llx\n", kernel_address_space.pml4_phys);

    return STATUS_OK;
}

/*
 * Map a virtual page to a physical page
 *
 * @param virt   Virtual address (page-aligned)
 * @param phys   Physical address (page-aligned)
 * @param flags  Page table entry flags
 * @return       STATUS_OK on success
 */
int vmm_map_page(virt_addr_t virt, phys_addr_t phys, uint32_t flags)
{
    virt = ALIGN_DOWN(virt, PAGE_SIZE);
    phys = ALIGN_DOWN(phys, PAGE_SIZE);

    spin_lock(&current_address_space->lock);

    pte_t *pte = get_or_create_pte(current_address_space->pml4, virt, true);
    if (!pte) {
        spin_unlock(&current_address_space->lock);
        return STATUS_NO_MEMORY;
    }

    /* Build the page table entry */
    pte_t entry = phys & 0x000FFFFFFFFFF000ULL;
    if (flags & VMM_PRESENT)  entry |= PTE_PRESENT;
    if (flags & VMM_WRITABLE) entry |= PTE_WRITABLE;
    if (flags & VMM_USER)     entry |= PTE_USER;
    if (flags & VMM_NOCACHE)  entry |= PTE_PCD | PTE_PWT;
    if (flags & VMM_NX)       entry |= PTE_NX;

    /* Default: present if no flags specified */
    if (!(entry & PTE_PRESENT))
        entry |= PTE_PRESENT;

    *pte = entry;

    /* Invalidate TLB for this page */
    tlb_invalidate_page(virt);

    spin_unlock(&current_address_space->lock);
    return STATUS_OK;
}

/*
 * Unmap a virtual page
 */
int vmm_unmap_page(virt_addr_t virt)
{
    virt = ALIGN_DOWN(virt, PAGE_SIZE);

    spin_lock(&current_address_space->lock);

    pte_t *pte = get_or_create_pte(current_address_space->pml4, virt, false);
    if (!pte || !(*pte & PTE_PRESENT)) {
        spin_unlock(&current_address_space->lock);
        return STATUS_NOT_FOUND;
    }

    *pte = 0;
    tlb_invalidate_page(virt);

    spin_unlock(&current_address_space->lock);
    return STATUS_OK;
}

/*
 * Get the physical address mapped to a virtual address
 */
phys_addr_t vmm_get_physical(virt_addr_t virt)
{
    virt = ALIGN_DOWN(virt, PAGE_SIZE);

    pte_t *pte = get_or_create_pte(current_address_space->pml4, virt, false);
    if (!pte || !(*pte & PTE_PRESENT))
        return 0;

    return PTE_ADDR(*pte) | (virt & (PAGE_SIZE - 1));
}

/*
 * Create a new address space (for user processes)
 */
address_space_t *vmm_create_address_space(void)
{
    /* Allocate a new PML4 */
    phys_addr_t pml4_phys = pmm_alloc_page();
    if (pml4_phys == 0)
        return NULL;

    address_space_t *as = (address_space_t *)kmalloc(sizeof(address_space_t));
    if (!as) {
        pmm_free_page(pml4_phys);
        return NULL;
    }

    as->pml4 = (pml4_t *)(uintptr_t)pml4_phys;
    as->pml4_phys = pml4_phys;
    as->page_faults = 0;
    as->tlb_shootdowns = 0;
    as->lock = (spinlock_t)SPINLOCK_INIT("vmm_user");

    /* Copy kernel mappings (upper half) to new address space */
    spin_lock(&kernel_address_space.lock);
    for (int i = 256; i < 512; i++) {
        as->pml4->entries[i] = kernel_address_space.pml4->entries[i];
    }
    spin_unlock(&kernel_address_space.lock);

    return as;
}

/*
 * Switch to a different address space
 */
void vmm_switch_address_space(address_space_t *as)
{
    if (as == current_address_space)
        return;

    current_address_space = as;
    load_cr3(as->pml4_phys);
}

/*
 * Map a range of virtual pages
 */
int vmm_map_range(virt_addr_t virt_start, phys_addr_t phys_start,
                  size_t size, uint32_t flags)
{
    size = ALIGN(size, PAGE_SIZE);
    virt_addr_t va = ALIGN_DOWN(virt_start, PAGE_SIZE);
    phys_addr_t pa = ALIGN_DOWN(phys_start, PAGE_SIZE);

    for (size_t offset = 0; offset < size; offset += PAGE_SIZE) {
        int status = vmm_map_page(va + offset, pa + offset, flags);
        if (status != STATUS_OK)
            return status;
    }

    return STATUS_OK;
}

/*
 * Handle page fault
 */
int vmm_handle_page_fault(virt_addr_t addr, uint64_t error_code)
{
    current_address_space->page_faults++;

    bool present = error_code & 0x1;    /* Page not present */
    bool write = error_code & 0x2;       /* Write operation */
    bool user = error_code & 0x4;        /* User mode */
    bool reserved = error_code & 0x8;    /* Reserved bits set */
    bool instr = error_code & 0x10;      /* Instruction fetch */

    (void)write;
    (void)instr;

    klog(KLOG_DEBUG, "VMM", "Page fault at 0x%llx (P=%d W=%d U=%d R=%d)\n",
         addr, present, write, user, reserved);

    if (reserved) {
        /* Reserved bits set in page table - kernel bug */
        kpanic("Page fault: reserved bits set at VA 0x%llx", addr);
    }

    if (!present) {
        /* Page not present - could be demand paging or invalid access */
        /* For now, allocate and map a new page */
        phys_addr_t phys = pmm_alloc_page();
        if (phys == 0)
            return STATUS_NO_MEMORY;

        uint32_t flags = VMM_PRESENT | VMM_WRITABLE;
        if (user)
            flags |= VMM_USER;

        int status = vmm_map_page(addr, phys, flags);
        if (status != STATUS_OK) {
            pmm_free_page(phys);
            return status;
        }

        return STATUS_OK;
    }

    /* Protection violation */
    return STATUS_PERMISSION;
}

/* =========================================================================
 * Kernel Heap Implementation
 * ========================================================================= */

/* Simple free list allocator for kernel heap */
#define HEAP_MAGIC      0xDEADBEEF
#define HEAP_MIN_ALLOC  16

typedef struct heap_block {
    uint32_t magic;
    uint32_t size;          /* Size including header */
    bool free;
    struct heap_block *next;
    struct heap_block *prev;
} heap_block_t;

/* Heap configuration */
#define KERNEL_HEAP_START   0xFFFF800000000000ULL
#define KERNEL_HEAP_INITIAL (4 * 1024 * 1024)  /* 4MB initial heap */
#define KERNEL_HEAP_MAX     (32 * 1024 * 1024)  /* 32MB max heap */

static heap_block_t *heap_head = NULL;
static size_t heap_size = 0;
static spinlock_t heap_lock = SPINLOCK_INIT("heap");

/* Initialize kernel heap */
int heap_init(void)
{
    kprintf("[HEAP] Initializing kernel heap\n");

    /* Allocate physical pages for initial heap */
    size_t pages_needed = KERNEL_HEAP_INITIAL / PAGE_SIZE;
    phys_addr_t heap_phys_start = 0;

    for (size_t i = 0; i < pages_needed; i++) {
        phys_addr_t page = pmm_alloc_page();
        if (page == 0) {
            kprintf("[HEAP] Warning: Could only allocate %llu of %llu pages\n",
                    (uint64_t)i, (uint64_t)pages_needed);
            pages_needed = i;
            break;
        }
        if (i == 0)
            heap_phys_start = page;
    }

    if (pages_needed == 0)
        return STATUS_NO_MEMORY;

    heap_size = pages_needed * PAGE_SIZE;

    /* Map heap pages into virtual address space */
    for (size_t i = 0; i < pages_needed; i++) {
        phys_addr_t phys = heap_phys_start + i * PAGE_SIZE;
        virt_addr_t virt = KERNEL_HEAP_START + i * PAGE_SIZE;
        vmm_map_page(virt, phys, VMM_PRESENT | VMM_WRITABLE);
    }

    /* Initialize first free block */
    heap_head = (heap_block_t *)KERNEL_HEAP_START;
    heap_head->magic = HEAP_MAGIC;
    heap_head->size = heap_size;
    heap_head->free = true;
    heap_head->next = NULL;
    heap_head->prev = NULL;

    kprintf("[HEAP] Kernel heap: %llu KB at 0x%llx\n",
            (uint64_t)(heap_size / 1024), KERNEL_HEAP_START);

    return STATUS_OK;
}

/* Kernel malloc */
void *kmalloc(size_t size)
{
    if (size == 0)
        return NULL;

    /* Align to 16 bytes */
    size = ALIGN(size, 16);
    size_t total_size = size + sizeof(heap_block_t);

    spin_lock(&heap_lock);

    /* First-fit search */
    heap_block_t *block = heap_head;
    while (block) {
        if (block->magic != HEAP_MAGIC) {
            spin_unlock(&heap_lock);
            kpanic("Heap corruption detected at 0x%llx", (uint64_t)(uintptr_t)block);
        }

        if (block->free && block->size >= total_size) {
            /* Found a suitable block */

            /* Split if there's enough remaining space */
            if (block->size >= total_size + sizeof(heap_block_t) + HEAP_MIN_ALLOC) {
                heap_block_t *new_block = (heap_block_t *)((uint8_t *)block + total_size);
                new_block->magic = HEAP_MAGIC;
                new_block->size = block->size - total_size;
                new_block->free = true;
                new_block->next = block->next;
                new_block->prev = block;

                if (block->next)
                    block->next->prev = new_block;

                block->next = new_block;
                block->size = total_size;
            }

            block->free = false;
            spin_unlock(&heap_lock);
            return (void *)((uint8_t *)block + sizeof(heap_block_t));
        }

        block = block->next;
    }

    spin_unlock(&heap_lock);
    klog(KLOG_WARN, "HEAP", "kmalloc(%llu) failed - out of heap space", (uint64_t)size);
    return NULL;
}

/* Kernel calloc */
void *kcalloc(size_t count, size_t size)
{
    size_t total = count * size;
    void *ptr = kmalloc(total);
    if (ptr) {
        volatile uint8_t *p = (volatile uint8_t *)ptr;
        for (size_t i = 0; i < total; i++)
            p[i] = 0;
    }
    return ptr;
}

/* Kernel free */
void kfree(void *ptr)
{
    if (!ptr)
        return;

    heap_block_t *block = (heap_block_t *)((uint8_t *)ptr - sizeof(heap_block_t));

    if (block->magic != HEAP_MAGIC) {
        klog(KLOG_ERR, "HEAP", "kfree: invalid block magic at 0x%llx", (uint64_t)(uintptr_t)block);
        return;
    }

    spin_lock(&heap_lock);

    block->free = true;

    /* Coalesce with next block if free */
    if (block->next && block->next->free) {
        block->size += block->next->size;
        block->next = block->next->next;
        if (block->next)
            block->next->prev = block;
    }

    /* Coalesce with previous block if free */
    if (block->prev && block->prev->free) {
        block->prev->size += block->size;
        block->prev->next = block->next;
        if (block->next)
            block->next->prev = block->prev;
    }

    spin_unlock(&heap_lock);
}

/* Kernel realloc */
void *krealloc(void *ptr, size_t new_size)
{
    if (!ptr)
        return kmalloc(new_size);

    if (new_size == 0) {
        kfree(ptr);
        return NULL;
    }

    heap_block_t *block = (heap_block_t *)((uint8_t *)ptr - sizeof(heap_block_t));
    size_t old_size = block->size - sizeof(heap_block_t);

    if (new_size <= old_size)
        return ptr;

    void *new_ptr = kmalloc(new_size);
    if (!new_ptr)
        return NULL;

    /* Copy old data */
    volatile uint8_t *dst = (volatile uint8_t *)new_ptr;
    volatile uint8_t *src = (volatile uint8_t *)ptr;
    for (size_t i = 0; i < old_size; i++)
        dst[i] = src[i];

    kfree(ptr);
    return new_ptr;
}

void *kmalloc_aligned(size_t size, size_t alignment)
{
    /* Over-allocate to guarantee alignment */
    void *ptr = kmalloc(size + alignment);
    if (!ptr)
        return NULL;

    uintptr_t addr = (uintptr_t)ptr;
    uintptr_t aligned = ALIGN(addr, alignment);
    return (void *)aligned;
}

/* =========================================================================
 * Slab Allocator (for fixed-size kernel objects)
 * ========================================================================= */

#define SLAB_MAGIC      0x5A1AB000
#define SLAB_MAX_CACHES 32

typedef struct slab {
    struct slab *next;
    uint32_t magic;
    uint32_t obj_size;
    uint32_t total_objs;
    uint32_t free_objs;
    uint8_t *free_list;
    uint8_t data[];
} slab_t;

typedef struct slab_cache {
    const char *name;
    uint32_t obj_size;
    uint32_t objs_per_slab;
    slab_t *slabs;
    uint32_t total_alloc;
    uint32_t total_free;
    spinlock_t lock;
} slab_cache_t;

static slab_cache_t slab_caches[SLAB_MAX_CACHES];
static int num_slab_caches = 0;
static spinlock_t slab_global_lock = SPINLOCK_INIT("slab");

slab_cache_t *slab_cache_create(const char *name, uint32_t obj_size)
{
    if (num_slab_caches >= SLAB_MAX_CACHES)
        return NULL;

    spin_lock(&slab_global_lock);

    slab_cache_t *cache = &slab_caches[num_slab_caches++];
    cache->name = name;
    cache->obj_size = ALIGN(MAX(obj_size, (uint32_t)sizeof(void *)), 16);
    cache->objs_per_slab = (PAGE_SIZE - sizeof(slab_t)) / cache->obj_size;
    cache->slabs = NULL;
    cache->total_alloc = 0;
    cache->total_free = 0;
    cache->lock = (spinlock_t)SPINLOCK_INIT(name);

    spin_unlock(&slab_global_lock);

    return cache;
}

static slab_t *slab_alloc_new(slab_cache_t *cache)
{
    phys_addr_t phys = pmm_alloc_page();
    if (phys == 0)
        return NULL;

    slab_t *slab = (slab_t *)(uintptr_t)phys;
    slab->magic = SLAB_MAGIC;
    slab->obj_size = cache->obj_size;
    slab->total_objs = cache->objs_per_slab;
    slab->free_objs = cache->objs_per_slab;
    slab->next = NULL;

    /* Build free list within the slab */
    slab->free_list = slab->data;
    for (uint32_t i = 0; i < cache->objs_per_slab - 1; i++) {
        uint8_t *obj = slab->data + i * cache->obj_size;
        uint8_t **next_ptr = (uint8_t **)obj;
        *next_ptr = slab->data + (i + 1) * cache->obj_size;
    }
    /* Last object points to NULL */
    uint8_t **last = (uint8_t **)(slab->data + (cache->objs_per_slab - 1) * cache->obj_size);
    *last = NULL;

    return slab;
}

void *slab_alloc(slab_cache_t *cache)
{
    spin_lock(&cache->lock);

    /* Find a slab with free objects */
    slab_t *slab = cache->slabs;
    while (slab && slab->free_objs == 0)
        slab = slab->next;

    /* No free objects, allocate a new slab */
    if (!slab) {
        slab = slab_alloc_new(cache);
        if (!slab) {
            spin_unlock(&cache->lock);
            return NULL;
        }
        slab->next = cache->slabs;
        cache->slabs = slab;
    }

    /* Pop object from free list */
    void *obj = slab->free_list;
    slab->free_list = *(uint8_t **)obj;
    slab->free_objs--;
    cache->total_alloc++;

    spin_unlock(&cache->lock);
    return obj;
}

void slab_free(slab_cache_t *cache, void *obj)
{
    if (!obj) return;

    spin_lock(&cache->lock);

    /* Find which slab this object belongs to */
    slab_t *slab = cache->slabs;
    while (slab) {
        uint8_t *slab_start = slab->data;
        uint8_t *slab_end = slab->data + slab->total_objs * cache->obj_size;

        if ((uint8_t *)obj >= slab_start && (uint8_t *)obj < slab_end) {
            /* Push object back to free list */
            *(uint8_t **)obj = slab->free_list;
            slab->free_list = (uint8_t *)obj;
            slab->free_objs++;
            cache->total_free++;
            break;
        }

        slab = slab->next;
    }

    spin_unlock(&cache->lock);
}

#endif /* ARCH_X86_64 */

/* =========================================================================
 * ARM64 VMM Implementation
 * ========================================================================= */
#if defined(ARCH_ARM64)

/* ARM64 uses the same external interface but different internals */

/* ARM64 translation table entry */
typedef uint64_t arm64_pte_t;

typedef struct {
    arm64_pte_t entries[512];
} arm64_page_table_t;

typedef struct address_space {
    arm64_page_table_t *pgd;    /* Level 0 table */
    phys_addr_t pgd_phys;
    uint64_t page_faults;
    spinlock_t lock;
} address_space_t;

static address_space_t kernel_address_space;
static address_space_t *current_address_space;

/* ARM64 page table indices */
#define ARM64_L0_INDEX(va)  (((va) >> 39) & 0x1FF)
#define ARM64_L1_INDEX(va)  (((va) >> 30) & 0x1FF)
#define ARM64_L2_INDEX(va)  (((va) >> 21) & 0x1FF)
#define ARM64_L3_INDEX(va)  (((va) >> 12) & 0x1FF)

static inline void arm64_tlb_invalidate_all(void)
{
    __asm__ volatile(
        "dsb ishst\n"
        "tlbi vmalle1is\n"
        "dsb ish\n"
        "isb\n"
        ::: "memory"
    );
}

static inline void arm64_tlb_invalidate_page(virt_addr_t va)
{
    uint64_t page = va >> 12;
    __asm__ volatile(
        "dsb ishst\n"
        "tlbi vale1is, %0\n"
        "dsb ish\n"
        "isb\n"
        : : "r"(page) : "memory"
    );
}

static inline void arm64_load_ttbr0(phys_addr_t pgd_phys)
{
    __asm__ volatile(
        "msr ttbr0_el1, %0\n"
        "isb\n"
        : : "r"(pgd_phys) : "memory"
    );
}

int vmm_init(void)
{
    kprintf("[VMM] Initializing virtual memory manager (ARM64)\n");

    /* Read current TTBR1 for kernel mappings */
    uint64_t ttbr1;
    __asm__ volatile("mrs %0, ttbr1_el1" : "=r"(ttbr1));

    kernel_address_space.pgd = (arm64_page_table_t *)(uintptr_t)ttbr1;
    kernel_address_space.pgd_phys = ttbr1 & 0x0000FFFFFFFFF000ULL;
    kernel_address_space.page_faults = 0;
    kernel_address_space.lock = (spinlock_t)SPINLOCK_INIT("vmm_kernel");

    current_address_space = &kernel_address_space;

    return STATUS_OK;
}

int vmm_map_page(virt_addr_t virt, phys_addr_t phys, uint32_t flags)
{
    virt = ALIGN_DOWN(virt, PAGE_SIZE);
    phys = ALIGN_DOWN(phys, PAGE_SIZE);

    spin_lock(&current_address_space->lock);

    /* Walk page tables, creating as needed */
    arm64_page_table_t *l0 = current_address_space->pgd;
    uint64_t l0_idx = ARM64_L0_INDEX(virt);
    uint64_t l1_idx = ARM64_L1_INDEX(virt);
    uint64_t l2_idx = ARM64_L2_INDEX(virt);
    uint64_t l3_idx = ARM64_L3_INDEX(virt);

    /* L0 -> L1 */
    if (!(l0->entries[l0_idx] & 0x1)) {
        phys_addr_t l1_phys = pmm_alloc_page();
        if (l1_phys == 0) {
            spin_unlock(&current_address_space->lock);
            return STATUS_NO_MEMORY;
        }
        l0->entries[l0_idx] = l1_phys | 0x3; /* Valid + Table */
    }
    arm64_page_table_t *l1 = (arm64_page_table_t *)(uintptr_t)(l0->entries[l0_idx] & 0x0000FFFFFFFFF000ULL);

    /* L1 -> L2 */
    if (!(l1->entries[l1_idx] & 0x1)) {
        phys_addr_t l2_phys = pmm_alloc_page();
        if (l2_phys == 0) {
            spin_unlock(&current_address_space->lock);
            return STATUS_NO_MEMORY;
        }
        l1->entries[l1_idx] = l2_phys | 0x3;
    }
    arm64_page_table_t *l2 = (arm64_page_table_t *)(uintptr_t)(l1->entries[l1_idx] & 0x0000FFFFFFFFF000ULL);

    /* L2 -> L3 */
    if (!(l2->entries[l2_idx] & 0x1)) {
        phys_addr_t l3_phys = pmm_alloc_page();
        if (l3_phys == 0) {
            spin_unlock(&current_address_space->lock);
            return STATUS_NO_MEMORY;
        }
        l2->entries[l2_idx] = l3_phys | 0x3;
    }
    arm64_page_table_t *l3 = (arm64_page_table_t *)(uintptr_t)(l2->entries[l2_idx] & 0x0000FFFFFFFFF000ULL);

    /* Build L3 page descriptor */
    arm64_pte_t pte = phys & 0x0000FFFFFFFFF000ULL;
    pte |= (1 << 0);   /* Valid */
    pte |= (1 << 1);   /* Page (not block) */
    pte |= (1 << 10);  /* Access flag */
    pte |= (3ULL << 8); /* Inner shareable */

    /* Attribute index (normal write-back cacheable = 3) */
    pte |= (3ULL << 2);

    if (flags & VMM_WRITABLE)
        pte |= (0ULL << 6);    /* AP: RW at EL1 */
    else
        pte |= (2ULL << 6);    /* AP: RO at EL1 */

    if (flags & VMM_USER)
        pte &= ~(1ULL << 6);   /* AP: RW at all ELs */

    if (!(flags & VMM_NX))
        ; /* UXN not set = executable */
    else
        pte |= (1ULL << 54);   /* UXN */

    l3->entries[l3_idx] = pte;

    arm64_tlb_invalidate_page(virt);

    spin_unlock(&current_address_space->lock);
    return STATUS_OK;
}

int vmm_unmap_page(virt_addr_t virt)
{
    virt = ALIGN_DOWN(virt, PAGE_SIZE);

    spin_lock(&current_address_space->lock);

    arm64_page_table_t *l0 = current_address_space->pgd;
    uint64_t l0_idx = ARM64_L0_INDEX(virt);

    if (!(l0->entries[l0_idx] & 0x1)) {
        spin_unlock(&current_address_space->lock);
        return STATUS_NOT_FOUND;
    }

    arm64_page_table_t *l1 = (arm64_page_table_t *)(uintptr_t)(l0->entries[l0_idx] & 0x0000FFFFFFFFF000ULL);
    uint64_t l1_idx = ARM64_L1_INDEX(virt);

    if (!(l1->entries[l1_idx] & 0x1)) {
        spin_unlock(&current_address_space->lock);
        return STATUS_NOT_FOUND;
    }

    arm64_page_table_t *l2 = (arm64_page_table_t *)(uintptr_t)(l1->entries[l1_idx] & 0x0000FFFFFFFFF000ULL);
    uint64_t l2_idx = ARM64_L2_INDEX(virt);

    if (!(l2->entries[l2_idx] & 0x1)) {
        spin_unlock(&current_address_space->lock);
        return STATUS_NOT_FOUND;
    }

    arm64_page_table_t *l3 = (arm64_page_table_t *)(uintptr_t)(l2->entries[l2_idx] & 0x0000FFFFFFFFF000ULL);
    uint64_t l3_idx = ARM64_L3_INDEX(virt);

    l3->entries[l3_idx] = 0;
    arm64_tlb_invalidate_page(virt);

    spin_unlock(&current_address_space->lock);
    return STATUS_OK;
}

phys_addr_t vmm_get_physical(virt_addr_t virt)
{
    virt = ALIGN_DOWN(virt, PAGE_SIZE);

    arm64_page_table_t *l0 = current_address_space->pgd;
    uint64_t l0_idx = ARM64_L0_INDEX(virt);

    if (!(l0->entries[l0_idx] & 0x1))
        return 0;

    arm64_page_table_t *l1 = (arm64_page_table_t *)(uintptr_t)(l0->entries[l0_idx] & 0x0000FFFFFFFFF000ULL);
    if (!(l1->entries[ARM64_L1_INDEX(virt)] & 0x1))
        return 0;

    arm64_page_table_t *l2 = (arm64_page_table_t *)(uintptr_t)(l1->entries[ARM64_L1_INDEX(virt)] & 0x0000FFFFFFFFF000ULL);
    if (!(l2->entries[ARM64_L2_INDEX(virt)] & 0x1))
        return 0;

    arm64_page_table_t *l3 = (arm64_page_table_t *)(uintptr_t)(l2->entries[ARM64_L2_INDEX(virt)] & 0x0000FFFFFFFFF000ULL);
    uint64_t l3_idx = ARM64_L3_INDEX(virt);

    if (!(l3->entries[l3_idx] & 0x1))
        return 0;

    return (l3->entries[l3_idx] & 0x0000FFFFFFFFF000ULL) | (virt & (PAGE_SIZE - 1));
}

int heap_init(void)
{
    kprintf("[HEAP] ARM64 heap init (using simple page allocator)\n");
    return STATUS_OK;
}

/* Simplified ARM64 kmalloc using page allocator */
void *kmalloc(size_t size)
{
    size_t pages = (size + PAGE_SIZE - 1) / PAGE_SIZE;
    phys_addr_t phys = pmm_alloc_pages(pages);
    if (phys == 0)
        return NULL;
    return (void *)(uintptr_t)phys;
}

void kfree(void *ptr)
{
    if (ptr)
        pmm_free_page((phys_addr_t)(uintptr_t)ptr);
}

void *kcalloc(size_t count, size_t size)
{
    void *ptr = kmalloc(count * size);
    if (ptr) {
        volatile uint8_t *p = (volatile uint8_t *)ptr;
        for (size_t i = 0; i < count * size; i++)
            p[i] = 0;
    }
    return ptr;
}

void *krealloc(void *ptr, size_t new_size)
{
    void *new_ptr = kmalloc(new_size);
    if (new_ptr && ptr) {
        kfree(ptr);
    }
    return new_ptr;
}

void *kmalloc_aligned(size_t size, size_t alignment)
{
    (void)alignment;
    return kmalloc(size);
}

#endif /* ARCH_ARM64 */
