#include <assert.h>
#include <error.h>
#include <pmm.h>
#include <vmm.h>
#include <proc.h>
#include <stdio.h>
#include <string.h>

// Only the temporary build's allocator reads this fault-injection counter.
int cow_fail_after = -1;
#define VA 0x3ff000UL

static struct mm_struct *new_mm(void) {
    struct mm_struct *mm = mm_create(); assert(mm != NULL);
    struct Page *root = alloc_page(); assert(root != NULL);
    mm->pgdir = page2kva(root); memcpy(mm->pgdir, boot_pgdir_va, PGSIZE);
    assert(mm_map(mm, VA, 3 * PGSIZE, VM_READ | VM_WRITE, NULL) == 0);
    return mm;
}
static void drop_mm(struct mm_struct *mm) {
    exit_mmap(mm); free_page(kva2page(mm->pgdir)); mm_destroy(mm);
}
static pte_t entry(struct mm_struct *mm, uintptr_t va) {
    pte_t *p = get_pte(mm->pgdir, va, 0); return p == NULL ? 0 : *p;
}
static unsigned char *data(struct mm_struct *mm, uintptr_t va) {
    return (unsigned char *)page2kva(pte2page(entry(mm, va))) + PGOFF(va);
}

void cow_kernel_checks(void) {
    // Warm up SLOB once; subsequent free-page comparisons exclude arena growth.
    struct mm_struct *a = new_mm(); drop_mm(a);
    size_t baseline = nr_free_pages();
    a = new_mm(); struct mm_struct *b = new_mm();
    struct Page *p = pgdir_alloc_page(a->pgdir, VA, PTE_U | PTE_R | PTE_W);
    struct Page *q = pgdir_alloc_page(a->pgdir, VA + PGSIZE, PTE_U | PTE_R | PTE_W);
    assert(p && q); memset(page2kva(p), 7, PGSIZE); memset(page2kva(q), 7, PGSIZE);

    // The second destination table allocation fails after one shared mapping.
    cow_fail_after = 2;
    assert(copy_range(b->pgdir, a->pgdir, VA, VA + 2 * PGSIZE, 1) == -E_NO_MEM);
    cow_fail_after = -1;
    assert(page_ref(p) == 2 && page_ref(q) == 1);
    assert((entry(a, VA) & (PTE_COW | PTE_W)) == PTE_COW);
    assert(entry(a, VA + PGSIZE) & PTE_W);
    drop_mm(b); assert(page_ref(p) == 1 && page_ref(q) == 1);
    cprintf("COW partial fork rollback PASS\n");

    pte_t old = entry(a, VA); size_t before = nr_free_pages();
    cow_fail_after = 0;
    assert(cow_resolve_write(a, VA) == -E_NO_MEM);
    cow_fail_after = -1;
    assert(entry(a, VA) == old && page_ref(p) == 1 && nr_free_pages() == before);
    assert(cow_resolve_write(a, VA) == 0);
    assert(PTE_ADDR(entry(a, VA)) != PTE_ADDR(old) && page_ref(p) == 0);
    assert(*data(a, VA) == 7);
    cprintf("COW fault OOM and single-ref copy PASS\n");

    // Copyout validates the whole range and separates every page before writing.
    b = new_mm(); assert(copy_range(b->pgdir, a->pgdir, VA, VA + 3 * PGSIZE, 1) == 0);
    assert(entry(b, VA + 2 * PGSIZE) == 0); // hole remains a hole
    old = entry(a, VA); p = pte2page(old);
    pte_t old2 = entry(a, VA + PGSIZE);
    cow_fail_after = 1; unsigned char bytes[4] = {1,2,3,4};
    assert(!copy_to_user(a, (void *)(VA + PGSIZE - 2), bytes, sizeof(bytes)));
    cow_fail_after = -1;
    assert(*data(a, VA + PGSIZE - 2) == 7 && *data(a, VA + PGSIZE) == 7);
    assert(entry(a, VA + PGSIZE) == old2 && page_ref(p) == 1);
    assert(copy_to_user(a, (void *)(VA + PGSIZE - 2), bytes, sizeof(bytes)));
    assert(*data(a, VA + PGSIZE - 2) == 1 && *data(a, VA + PGSIZE) == 3);
    assert(*data(b, VA + PGSIZE - 2) == 7 && *data(b, VA + PGSIZE) == 7);
    assert(!copy_to_user(a, (void *)(VA + 2 * PGSIZE - 2), bytes, 4));
    cprintf("COW copyout cross-page OOM/hole PASS\n");

    pte_t *pte = get_pte(a->pgdir, VA, 0); old = *pte;
    *pte = old | PTE_COW; assert(cow_resolve_write(a, VA) == -E_FAULT); // W+COW
    *pte = (old & ~PTE_W); assert(cow_resolve_write(a, VA) == -E_FAULT); // true RO
    *pte = (old & ~PTE_W) | PTE_COW;
    struct vma_struct *vma = find_vma(a, VA); vma->vm_flags &= ~VM_WRITE;
    assert(cow_resolve_write(a, VA) == -E_FAULT);
    vma->vm_flags |= VM_WRITE; *pte = old;
    assert(cow_resolve_write(a, 0) == -E_FAULT);
    assert(cow_resolve_write(a, KERNBASE) == -E_FAULT);
    cprintf("COW invalid PTE and permissions PASS\n");

    // Read-only/X-only sharing and eager copying of an already COW source.
    struct mm_struct *c = new_mm();
    assert(copy_range(c->pgdir, b->pgdir, VA, VA + PGSIZE, 0) == 0);
    assert((entry(c, VA) & (PTE_COW | PTE_W)) == PTE_W);
    assert(PTE_ADDR(entry(c, VA)) != PTE_ADDR(entry(b, VA)));
    drop_mm(c);
    page_remove(a->pgdir, VA);
    p = pgdir_alloc_page(a->pgdir, VA, PTE_U | PTE_X); assert(p);
    c = new_mm(); assert(copy_range(c->pgdir, a->pgdir, VA, VA + PGSIZE, 1) == 0);
    assert((entry(c, VA) & (PTE_R | PTE_W | PTE_COW)) == 0 && page_ref(p) == 2);
    drop_mm(c); assert(page_ref(p) == 1);
    cprintf("COW readonly/eager-copy PASS\n");

    // Two aliases count as two mappings, never infer exclusivity from mm_count.
    assert(page_insert(a->pgdir, p, VA + 2 * PGSIZE, PTE_U | PTE_X) == 0);
    assert(page_ref(p) == 2); page_remove(a->pgdir, VA + 2 * PGSIZE);
    assert(page_ref(p) == 1);
    drop_mm(a); drop_mm(b);
    assert(nr_free_pages() == baseline);
    cprintf("COW references/final release PASS free=%lu\n", baseline);

    // Controlled page-identity model: stale direct-map pointers corrupt snapshots.
    a = new_mm(); b = new_mm();
    p = pgdir_alloc_page(a->pgdir, VA, PTE_U | PTE_R | PTE_W); assert(p);
    *data(a, VA) = 7;
    assert(copy_range(b->pgdir, a->pgdir, VA, VA + PGSIZE, 1) == 0);
    unsigned char *stale = data(a, VA);
    assert(cow_resolve_write(a, VA) == 0);
    *stale = 66; assert(*data(b, VA) == 66 && *data(a, VA) == 7);
    unsigned char value = 88;
    assert(copy_to_user(a, (void *)VA, &value, 1));
    assert(*data(b, VA) == 66 && *data(a, VA) == 88);
    drop_mm(a); drop_mm(b); assert(nr_free_pages() == baseline);
    cprintf("COW controlled stale-identity model PASS (not Linux CVE reproduction)\n");
    cprintf("COW kernel checks PASS\n");
}

/* USER_HOOK */
