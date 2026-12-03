#include <default_pmm.h>
#include <best_fit_pmm.h>
#include <defs.h>
#include <error.h>
#include <memlayout.h>
#include <mmu.h>
#include <pmm.h>
#include <kmalloc.h>
#include <sbi.h>
#include <stdio.h>
#include <string.h>
#include <../sync/sync.h>
#include <riscv.h>
#include <dtb.h>

// virtual address of physical page array
struct Page *pages;
// amount of physical memory (in pages)
size_t npage = 0;
// the kernel image is mapped at VA=KERNBASE and PA=info.base
uint64_t va_pa_offset;
// memory starts at 0x80000000 in RISC-V
// DRAM_BASE defined in riscv.h as 0x80000000
const size_t nbase = DRAM_BASE / PGSIZE;

// virtual address of boot-time page directory
uintptr_t *satp_virtual = NULL;
// physical address of boot-time page directory
uintptr_t satp_physical;

// physical memory management
const struct pmm_manager *pmm_manager;


static void check_alloc_page(void);
static void check_pgdir(void);
static void check_boot_pgdir(void);
pde_t *boot_pgdir_va = NULL;
uintptr_t boot_pgdir_pa;

// Read-only Sv39 walk. R/W/X marks a leaf even at the 1 GiB/2 MiB levels.
static void print_pgdir_level(pde_t *table, int level, uintptr_t base)
{
    uintptr_t span = (uintptr_t)PGSIZE << (9 * level);
    for (size_t i = 0; i < NPTEENTRY; ++i)
    {
        pte_t entry = table[i];
        if (!(entry & PTE_V))
            continue;
        uintptr_t va = base + i * span;
        if (entry & (PTE_R | PTE_W | PTE_X))
        {
            // Sign-extend bit 38 for the upper half of the Sv39 address space.
            uintptr_t canonical = va;
            if (va & (1UL << 38))
                canonical |= ~((1UL << 39) - 1);
            cprintf("  L%d va 0x%016lx-0x%016lx -> pa 0x%016lx %c%c%c%c\n",
                    level, canonical, canonical + span - 1, PTE_ADDR(entry),
                    (entry & PTE_U) ? 'u' : 's',
                    (entry & PTE_R) ? 'r' : '-',
                    (entry & PTE_W) ? 'w' : '-',
                    (entry & PTE_X) ? 'x' : '-');
        }
        else if (level > 0)
        {
            print_pgdir_level(KADDR(PDE_ADDR(entry)), level - 1, va);
        }
    }
}

void print_pgdir(void)
{
    // satp holds the running process's physical root, not always boot_pgdir.
    uintptr_t root_pa = (read_csr(satp) & ((1UL << 44) - 1)) << PGSHIFT;
    cprintf("Sv39 page table root=0x%016lx\n", root_pa);
    print_pgdir_level(KADDR(root_pa), 2, 0);
}

// init_pmm_manager - initialize a pmm_manager instance
static void init_pmm_manager(void) {
    pmm_manager = &default_pmm_manager;
    cprintf("memory management: %s\n", pmm_manager->name);
    pmm_manager->init();
}

// init_memmap - call pmm->init_memmap to build Page struct for free memory
static void init_memmap(struct Page *base, size_t n) {
    pmm_manager->init_memmap(base, n);
}

// alloc_pages - call pmm->alloc_pages to allocate a continuous n*PAGESIZE
// memory
struct Page *alloc_pages(size_t n) {
    struct Page *page = NULL;
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        page = pmm_manager->alloc_pages(n);
    }
    local_intr_restore(intr_flag);
    return page;
}

// free_pages - call pmm->free_pages to free a continuous n*PAGESIZE memory
void free_pages(struct Page *base, size_t n) {
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        pmm_manager->free_pages(base, n);
    }
    local_intr_restore(intr_flag);
}

// nr_free_pages - call pmm->nr_free_pages to get the size (nr*PAGESIZE)
// of current free memory
size_t nr_free_pages(void) {
    size_t ret;
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        ret = pmm_manager->nr_free_pages();
    }
    local_intr_restore(intr_flag);
    return ret;
}

// Physical page initialization carried over from Lab2.
static void page_init(void) {
    extern char end[];
    uint64_t mem_base = get_memory_base();
    uint64_t mem_size = get_memory_size();
    const uintptr_t addr_max = (uintptr_t)-1;

    /* nbase and the boot mapping require RAM to start at DRAM_BASE. */
    if (mem_base != DRAM_BASE || mem_size == 0 ||
        mem_size > addr_max - mem_base) {
        panic("page_init: invalid DTB memory base/size");
    }
    uintptr_t mem_end = mem_base + mem_size;
    if (mem_end > PHYSICAL_MEMORY_END || mem_end <= mem_base) {
        panic("page_init: DTB memory exceeds the supported physical range");
    }

    va_pa_offset = PHYSICAL_MEMORY_OFFSET;
    uintptr_t kernel_pa = PADDR(KERNBASE);
    uintptr_t end_va = (uintptr_t)end;
    uintptr_t usable_end = ROUNDDOWN(mem_end, PGSIZE);
    if (kernel_pa < mem_base || kernel_pa >= usable_end ||
        end_va < KERNBASE || end_va > addr_max - (PGSIZE - 1)) {
        panic("page_init: invalid kernel address layout");
    }
    uintptr_t end_pa = PADDR(end_va);
    if (end_pa < kernel_pa || end_pa >= usable_end) {
        panic("page_init: physical memory cannot contain the kernel");
    }

    /* npage is an exclusive physical page number, not a page count. */
    npage = PPN(usable_end);
    if (npage <= nbase) {
        panic("page_init: no manageable physical pages");
    }
    size_t count = npage - nbase;
    if (count > (size_t)-1 / sizeof(struct Page)) {
        panic("page_init: Page array size overflow");
    }
    size_t descriptors_size = count * sizeof(struct Page);
    uintptr_t pages_va = ROUNDUP(end_va, PGSIZE);
    uintptr_t pages_pa = PADDR(pages_va);
    if (pages_pa >= usable_end ||
        descriptors_size > addr_max - pages_va ||
        descriptors_size > addr_max - pages_pa) {
        panic("page_init: Page array address overflow or no metadata space");
    }
    uintptr_t descriptors_end = pages_pa + descriptors_size;
    if (descriptors_end > usable_end ||
        descriptors_end > addr_max - (PGSIZE - 1)) {
        panic("page_init: physical memory cannot contain the Page array");
    }
    uintptr_t free_pa = ROUNDUP(descriptors_end, PGSIZE);
    if (free_pa >= usable_end) {
        panic("page_init: no complete free page after the Page array");
    }

    /* Keep firmware, kernel, metadata and alignment gaps reserved. */
    pages = (struct Page *)pages_va;
    memset(pages, 0, descriptors_size);
    for (size_t i = 0; i < count; i++) {
        SetPageReserved(&pages[i]);
        list_init(&pages[i].page_link);
        list_init(&pages[i].pra_page_link);
    }

    size_t free_count = (usable_end - free_pa) >> PGSHIFT;
    init_memmap(pa2page(free_pa), free_count);

    cprintf("physical memory: [0x%016lx, 0x%016lx)\n", mem_base, mem_end);
    cprintf("page_init: offset=0x%016lx, nbase=%lu, npage=%lu\n",
            va_pa_offset, nbase, npage);
    cprintf("Page array: VA 0x%016lx, PA [0x%016lx, 0x%016lx), %lu pages\n",
            pages_va, pages_pa, descriptors_end, count);
    cprintf("free memory: PA [0x%016lx, 0x%016lx), %lu pages\n",
            free_pa, usable_end, free_count);
}

/* pmm_init - initialize the physical memory management */
void pmm_init(void) {
    // We need to alloc/free the physical memory (granularity is 4KB or other size).
    // So a framework of physical memory manager (struct pmm_manager)is defined in pmm.h
    // First we should init a physical memory manager(pmm) based on the framework.
    // Then pmm can alloc/free the physical memory.
    // Now the first_fit/best_fit/worst_fit/buddy_system pmm are available.
    init_pmm_manager();

    // detect physical memory space, reserve already used memory,
    // then use pmm->init_memmap to create free page list
    page_init();

    // use pmm->check to verify the correctness of the alloc/free function in a pmm
    check_alloc_page();

    extern char boot_page_table_sv39[];
    satp_virtual = (pte_t*)boot_page_table_sv39;
    satp_physical = PADDR(satp_virtual);
    boot_pgdir_va = satp_virtual;
    boot_pgdir_pa = satp_physical;
    cprintf("satp virtual address: 0x%016lx\nsatp physical address: 0x%016lx\n", satp_virtual, satp_physical);

    // Lab4 checks remain active: unfinished exercises must fail visibly.
    check_pgdir();
    static_assert(KERNBASE % PTSIZE == 0 && KERNTOP % PTSIZE == 0);
    check_boot_pgdir();
    kmalloc_init();
}

static void check_alloc_page(void) {
    pmm_manager->check();
    cprintf("check_alloc_page() succeeded!\n");
}

// get_pte - get pte and return the kernel virtual address of this pte for la
//        - if the PT contians this pte didn't exist, alloc a page for PT
// parameter:
//  pgdir:  the kernel virtual base address of PDT
//  la:     the linear address need to map
//  create: a logical value to decide if alloc a page for PT
// return vaule: the kernel virtual address of this pte
pte_t *get_pte(pde_t *pgdir, uintptr_t la, bool create)
{
    pde_t *pdep1 = &pgdir[PDX1(la)];
    if (!(*pdep1 & PTE_V))
    {
        struct Page *page;
        if (!create || (page = alloc_page()) == NULL)
        {
            return NULL;
        }
        set_page_ref(page, 1);
        uintptr_t pa = page2pa(page);
        memset(KADDR(pa), 0, PGSIZE);
        *pdep1 = pte_create(page2ppn(page), PTE_U | PTE_V);
    }
    if (*pdep1 & (PTE_R | PTE_W | PTE_X)) {
        return NULL; // 1GiB leaf: splitting boot mappings is outside this interface.
    }
    pde_t *pdep0 = &((pte_t *)KADDR(PDE_ADDR(*pdep1)))[PDX0(la)];
    if (!(*pdep0 & PTE_V))
    {
        struct Page *page;
        if (!create || (page = alloc_page()) == NULL)
        {
            return NULL;
        }
        set_page_ref(page, 1);
        uintptr_t pa = page2pa(page);
        memset(KADDR(pa), 0, PGSIZE);
        *pdep0 = pte_create(page2ppn(page), PTE_U | PTE_V);
    }
    if (*pdep0 & (PTE_R | PTE_W | PTE_X)) {
        return NULL; // 2MiB leaf, not a table of 4KiB mappings.
    }
    return &((pte_t *)KADDR(PDE_ADDR(*pdep0)))[PTX(la)];
}

// get_page - get related Page struct for linear address la using PDT pgdir
struct Page *get_page(pde_t *pgdir, uintptr_t la, pte_t **ptep_store)
{
    pte_t *ptep = get_pte(pgdir, la, 0);
    if (ptep_store != NULL)
    {
        *ptep_store = ptep;
    }
    if (ptep != NULL && *ptep & PTE_V)
    {
        return pte2page(*ptep);
    }
    return NULL;
}

//LAB4 function1 2411326
static void page_remove_pte(pde_t *pgdir, uintptr_t la, pte_t *ptep)
{
    if ((*ptep & PTE_V) && (*ptep & (PTE_R | PTE_W | PTE_X))) {
        struct Page *page = pte2page(*ptep);
        *ptep = 0;
        // Retire the translation before returning the frame to the allocator.
        tlb_invalidate(pgdir, la);
        if (page_ref_dec(page) == 0) {
            free_page(page);
        }
    }
}

int page_insert(pde_t *pgdir, struct Page *page, uintptr_t la, uint32_t perm)
{
    pte_t *ptep = get_pte(pgdir, la, 1);
    if (ptep == NULL) {
        return -E_NO_MEM;
    }

    // A writable Sv39 leaf must be readable; perm=0 also needs a leaf bit.
    if ((perm & PTE_W) || !(perm & (PTE_R | PTE_X))) {
        perm |= PTE_R;
    }

    if (*ptep & PTE_V) {
        // A valid non-leaf is not a managed 4KiB mapping to replace.
        if (!(*ptep & (PTE_R | PTE_W | PTE_X))) {
            return -E_INVAL;
        }
        if (pte2page(*ptep) != page) {
            page_ref_inc(page);
            page_remove_pte(pgdir, la, ptep);
        }
    } else {
        page_ref_inc(page);
    }

    *ptep = pte_create(page2ppn(page), perm);
    tlb_invalidate(pgdir, la);
    return 0;
}

void page_remove(pde_t *pgdir, uintptr_t la)
{
    pte_t *ptep = get_pte(pgdir, la, 0);
    if (ptep != NULL) {
        page_remove_pte(pgdir, la, ptep);
    }
}

// invalidate a TLB entry, but only if the page tables being
// edited are the ones currently in use by the processor.
void tlb_invalidate(pde_t *pgdir, uintptr_t la)
{
    // flush_tlb();
    // The flush_tlb flush the entire TLB, is there any better way?
    asm volatile("sfence.vma %0" : : "r"(la) : "memory");
}

static void check_pgdir(void)
{
    // assert(npage <= KMEMSIZE / PGSIZE);
    // The memory starts at 2GB in RISC-V
    // so npage is always larger than KMEMSIZE / PGSIZE
    size_t nr_free_store;

    nr_free_store = nr_free_pages();

    assert(npage <= KERNTOP / PGSIZE);
    assert(boot_pgdir_va != NULL && (uint32_t)PGOFF(boot_pgdir_va) == 0);
    assert(get_page(boot_pgdir_va, 0x0, NULL) == NULL);

    struct Page *p1, *p2;
    p1 = alloc_page();
    assert(page_insert(boot_pgdir_va, p1, 0x0, 0) == 0);

    pte_t *ptep;
    assert((ptep = get_pte(boot_pgdir_va, 0x0, 0)) != NULL);
    assert(pte2page(*ptep) == p1);
    assert(page_ref(p1) == 1);

    ptep = (pte_t *)KADDR(PDE_ADDR(boot_pgdir_va[0]));
    ptep = (pte_t *)KADDR(PDE_ADDR(ptep[0])) + 1;
    assert(get_pte(boot_pgdir_va, PGSIZE, 0) == ptep);

    p2 = alloc_page();
    assert(page_insert(boot_pgdir_va, p2, PGSIZE, PTE_U | PTE_W) == 0);
    assert((ptep = get_pte(boot_pgdir_va, PGSIZE, 0)) != NULL);
    assert(*ptep & PTE_U);
    assert(*ptep & PTE_W);
    assert(boot_pgdir_va[0] & PTE_U);
    assert(page_ref(p2) == 1);

    assert(page_insert(boot_pgdir_va, p1, PGSIZE, 0) == 0);
    assert(page_ref(p1) == 2);
    assert(page_ref(p2) == 0);
    assert((ptep = get_pte(boot_pgdir_va, PGSIZE, 0)) != NULL);
    assert(pte2page(*ptep) == p1);
    assert((*ptep & PTE_U) == 0);

    page_remove(boot_pgdir_va, 0x0);
    assert(page_ref(p1) == 1);
    assert(page_ref(p2) == 0);

    page_remove(boot_pgdir_va, PGSIZE);
    assert(page_ref(p1) == 0);
    assert(page_ref(p2) == 0);

    assert(page_ref(pde2page(boot_pgdir_va[0])) == 1);

    pde_t *pd1 = boot_pgdir_va, *pd0 = page2kva(pde2page(boot_pgdir_va[0]));
    free_page(pde2page(pd0[0]));
    free_page(pde2page(pd1[0]));
    boot_pgdir_va[0] = 0;
    flush_tlb();

    assert(nr_free_store == nr_free_pages());

    cprintf("check_pgdir() succeeded!\n");
}

static void check_boot_pgdir(void)
{
    size_t nr_free_store;
    nr_free_store = nr_free_pages();

    // Lab3 maps the high kernel range with one Sv39 1GiB leaf.
    // The archive's int loop truncates KERNBASE and never checks this mapping.
    pte_t boot_leaf = boot_pgdir_va[PDX1(KERNBASE)];
    assert((boot_leaf & (PTE_V | PTE_R | PTE_W | PTE_X)) ==
           (PTE_V | PTE_R | PTE_W | PTE_X));
    assert(PTE_ADDR(boot_leaf) == DRAM_BASE);
    assert(PTE_ADDR(boot_leaf) + (KERNBASE & ((1UL << PDX1SHIFT) - 1)) ==
           PADDR(KERNBASE));
    assert(PDX1(KERNBASE) == PDX1(KERNTOP - 1));

    assert(boot_pgdir_va[0] == 0);

    struct Page *p;
    p = alloc_page();
    assert(page_insert(boot_pgdir_va, p, 0x100, PTE_W | PTE_R) == 0);
    assert(page_ref(p) == 1);
    assert(page_insert(boot_pgdir_va, p, 0x100 + PGSIZE, PTE_W | PTE_R) == 0);
    assert(page_ref(p) == 2);

    const char *str = "ucore: Hello world!!";
    strcpy((void *)0x100, str);
    assert(strcmp((void *)0x100, (void *)(0x100 + PGSIZE)) == 0);

    *(char *)(page2kva(p) + 0x100) = '\0';
    assert(strlen((const char *)0x100) == 0);

    pde_t *pd1 = boot_pgdir_va, *pd0 = page2kva(pde2page(boot_pgdir_va[0]));
    free_page(p);
    free_page(pde2page(pd0[0]));
    free_page(pde2page(pd1[0]));
    boot_pgdir_va[0] = 0;
    flush_tlb();

    assert(nr_free_store == nr_free_pages());

    cprintf("check_boot_pgdir() succeeded!\n");
}

void unmap_range(pde_t *pgdir, uintptr_t start, uintptr_t end)
{
    assert(start % PGSIZE == 0 && end % PGSIZE == 0);
    assert(USER_ACCESS(start, end));

    do
    {
        pte_t *ptep = get_pte(pgdir, start, 0);
        if (ptep == NULL)
        {
            start = ROUNDDOWN(start + PTSIZE, PTSIZE);
            continue;
        }
        if (*ptep != 0)
        {
            page_remove_pte(pgdir, start, ptep);
        }
        start += PGSIZE;
    } while (start != 0 && start < end);
}

void exit_range(pde_t *pgdir, uintptr_t start, uintptr_t end)
{
    assert(start % PGSIZE == 0 && end % PGSIZE == 0);
    assert(USER_ACCESS(start, end));

    uintptr_t d1start, d0start;
    int free_pt, free_pd0;
    pde_t *pd0, *pt, pde1, pde0;
    d1start = ROUNDDOWN(start, PDSIZE);
    d0start = ROUNDDOWN(start, PTSIZE);
    do
    {
        // level 1 page directory entry
        pde1 = pgdir[PDX1(d1start)];
        // if there is a valid entry, get into level 0
        // and try to free all page tables pointed to by
        // all valid entries in level 0 page directory,
        // then try to free this level 0 page directory
        // and update level 1 entry
        if (pde1 & PTE_V)
        {
            assert(!(pde1 & (PTE_R | PTE_W | PTE_X)));
            pd0 = page2kva(pde2page(pde1));
            // try to free all page tables
            free_pd0 = 1;
            do
            {
                pde0 = pd0[PDX0(d0start)];
                if (pde0 & PTE_V)
                {
                    assert(!(pde0 & (PTE_R | PTE_W | PTE_X)));
                    pt = page2kva(pde2page(pde0));
                    // try to free page table
                    free_pt = 1;
                    for (int i = 0; i < NPTEENTRY; i++)
                        if (pt[i] & PTE_V)
                        {
                            free_pt = 0;
                            break;
                        }
                    // free it only when all entry are already invalid
                    if (free_pt)
                    {
                        free_page(pde2page(pde0));
                        pd0[PDX0(d0start)] = 0;
                    }
                }

                d0start += PTSIZE;
            } while (d0start != 0 && d0start < d1start + PDSIZE && d0start < end);
            // free level 0 page directory only when all pde0s in it are already invalid
            for (int i = 0; i < NPDEENTRY; i++)
            {
                if (pd0[i] != 0)
                {
                    free_pd0 = 0;
                    break;
                }
            }
            if (free_pd0)
            {
                free_page(pde2page(pde1));
                pgdir[PDX1(d1start)] = 0;
            }
        }
        d1start += PDSIZE;
        d0start = d1start;
    } while (d1start != 0 && d1start < end);
    flush_tlb();
}


//lab5 function3 2411326
/* Read-only lookup for copy_range: distinguish absent subtrees from the
 * large leaves that get_pte deliberately refuses to descend into. */
static int copy_range_lookup(pde_t *pgdir, uintptr_t addr,
                             pte_t **ptep, uintptr_t *next)
{
    *ptep = NULL;
    *next = ROUNDDOWN(addr + PDSIZE, PDSIZE);
    pde_t entry = pgdir[PDX1(addr)];
    if (!(entry & PTE_V))
        return 0;
    if (entry & (PTE_R | PTE_W | PTE_X))
        return -E_INVAL;

    entry = ((pde_t *)KADDR(PDE_ADDR(entry)))[PDX0(addr)];
    *next = ROUNDDOWN(addr + PTSIZE, PTSIZE);
    if (!(entry & PTE_V))
        return 0;
    if (entry & (PTE_R | PTE_W | PTE_X))
        return -E_INVAL;

    *ptep = get_pte(pgdir, addr, 0);
    *next = addr + PGSIZE;
    return (*ptep != NULL) ? 0 : -E_INVAL;
}

static int copy_range_private(pde_t *to, pde_t *from, uintptr_t start,
                              uintptr_t end, bool share)
{
    if (to == NULL || from == NULL || to == from ||
        start % PGSIZE != 0 || end % PGSIZE != 0 ||
        start > end || start < USERBASE || end > USERTOP)
        return -E_INVAL;
    if (start == end)
        return 0;
    while (start < end)
    {
        pte_t *src, *dst;
        uintptr_t next;
        int ret = copy_range_lookup(from, start, &src, &next);
        if (ret != 0)
            return ret;
        if (src == NULL || !(*src & PTE_V))
        {
            if (src != NULL && (*src & PTE_COW))
                return -E_INVAL;
            start = next;
            continue;
        }

        uint32_t perm = *src & (PTE_U | PTE_R | PTE_W | PTE_X |
                                PTE_A | PTE_D | PTE_COW);
        /* Reject non-user/non-leaf entries and the illegal Sv39 W-without-R
         * encoding; page_insert would otherwise silently add read access. */
        if (!(perm & PTE_U) || !(perm & (PTE_R | PTE_X)) ||
            ((perm & PTE_W) && !(perm & PTE_R)) ||
            ((perm & PTE_COW) && (!(perm & PTE_R) || (perm & PTE_W))))
            return -E_INVAL;

        uintptr_t pa = PTE_ADDR(*src);
        if (PPN(pa) < nbase || PPN(pa) >= npage)
            return -E_INVAL;
        struct Page *source = pte2page(*src);
        if (PageReserved(source) || PageProperty(source) || page_ref(source) <= 0)
            return -E_INVAL;

        ret = copy_range_lookup(to, start, &dst, &next);
        if (ret != 0)
            return ret;
        if (dst != NULL && *dst != 0)
            return -E_EXISTS; // Never replace a mapping or reserved PTE state.

        if (share)
        {
            if (perm & PTE_W)
                perm = (perm & ~PTE_W) | PTE_COW;
            ret = page_insert(to, source, start, perm);
            if (ret != 0)
                return ret;
            // The unpublished child owns its ref before the parent is changed.
            // This non-scheduling single-hart section also retires writable TLBs.
            if (*src & PTE_W)
            {
                *src = (*src & ~PTE_W) | PTE_COW;
                tlb_invalidate(from, start);
            }
            start += PGSIZE;
            continue;
        }

        // An eager copy of an existing COW page regains its private write right.
        if (perm & PTE_COW)
            perm = (perm & ~PTE_COW) | PTE_W;
        struct Page *page = alloc_page();
        if (page == NULL)
            return -E_NO_MEM;
        memcpy(page2kva(page), page2kva(source), PGSIZE);
        ret = page_insert(to, page, start, perm);
        if (ret != 0)
        {
            free_page(page); // No mapping/ref was acquired on insert failure.
            return ret;
        }
        /* The destination now owns this page (ref == 1). Earlier mappings
         * and any attached empty tables are rolled back by the caller's mm
         * teardown if a later page fails; do not free them twice here. */
        start += PGSIZE;
    }
    return 0;
}

int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    int ret = copy_range_private(to, from, start, end, share);
    local_intr_restore(intr_flag);
    return ret;
}

struct Page *pgdir_alloc_page(pde_t *pgdir, uintptr_t la, uint32_t perm)
{
    struct Page *page = alloc_page();
    if (page != NULL)
    {
        if (page_insert(pgdir, page, la, perm) != 0)
        {
            free_page(page);
            return NULL;
        }
        // swap_map_swappable(check_mm_struct, la, page, 0);
        page->pra_vaddr = la;
        assert(page_ref(page) == 1);
        // cprintf("get No. %d  page: pra_vaddr %x, pra_link.prev %x,
        // pra_link_next %x in pgdir_alloc_page\n", (page-pages),
        // page->pra_vaddr,page->pra_page_link.prev,
        // page->pra_page_link.next);
    }

    return page;
}

// Use only with interrupts disabled immediately before returning to userspace.
// Ordinary kernel execution requires sscratch == 0; RESTORE_ALL enforces it.
void load_esp0(uintptr_t esp0)
{
    write_csr(sscratch, esp0);
}
