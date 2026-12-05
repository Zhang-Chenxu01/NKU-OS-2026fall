#include "cow_addresses.h"

static uintptr_t single_old;
static int physical_seen;
static uintptr_t oom_epc;
static pte_t oom_pte;
static int oom_pid;
static int clone_worker(void *arg) {
    unsigned char value = 88;
    assert(copy_to_user(current->mm, (void *)COW_TARGET, &value, 1));
    return 0;
}
void cow_physical_check(void) {
    int phase;
    memcpy(&phase, data(current->mm, COW_PHASE), sizeof(phase));
    pte_t own = entry(current->mm, COW_TARGET);
    struct Page *page = pte2page(own);
    pte_t parent = current->parent->mm ? entry(current->parent->mm, COW_TARGET) : 0;
    if (phase == 1) {
        assert(current->mm != current->parent->mm);
        assert(current->mm->pgdir != current->parent->mm->pgdir);
        assert(PTE_ADDR(own) == PTE_ADDR(parent) && page_ref(page) == 2);
        assert((own & (PTE_COW | PTE_W)) == PTE_COW);
        assert((parent & (PTE_COW | PTE_W)) == PTE_COW);
    } else if (phase == 2) {
        assert(PTE_ADDR(own) != PTE_ADDR(parent) && page_ref(page) == 1);
        assert((own & (PTE_COW | PTE_W)) == PTE_W);
        assert(*data(current->parent->mm, COW_TARGET) == 7);
    } else if (phase == 3) {
        assert(page_ref(page) == 1 && (own & PTE_COW)); single_old = PTE_ADDR(own);
    } else if (phase == 4) {
        assert(PTE_ADDR(own) != single_old && (own & PTE_W) && !(own & PTE_COW));
    } else if (phase == 5 || phase == 6) {
        assert(PTE_ADDR(own) != PTE_ADDR(parent));
        assert(*data(current->parent->mm, COW_TARGET) == 11);
        assert((own & (PTE_COW | PTE_W)) == (phase == 5 ? PTE_COW : PTE_W));
    } else if (phase == 7) {
        assert(PTE_ADDR(own) == PTE_ADDR(parent) && page_ref(page) == 3);
        assert((own & (PTE_COW | PTE_W)) == PTE_COW);
    } else if (phase == 8) {
        int refs = page_ref(page), count = mm_count(current->mm);
        int pid = kernel_thread(clone_worker, NULL, CLONE_VM); assert(pid > 0);
        assert(find_proc(pid)->mm == current->mm);
        assert(mm_count(current->mm) == count + 1 && page_ref(page) == refs);
    } else if (phase == 9) {
        assert(mm_count(current->mm) == 1 && page_ref(page) == 1);
        assert(physical_seen == 8);
        cprintf("COW physical checks PASS\n");
    } else if (phase == 10) {
        struct proc_struct *child = current->cptr;
        assert(child != NULL && child->state == PROC_ZOMBIE);
        int pid = child->pid;
        cow_fail_after = 0;
        assert(do_wait(pid, (int *)COW_TARGET) == -E_INVAL);
        cow_fail_after = -1;
        assert(find_proc(pid) == child && child->state == PROC_ZOMBIE);
        assert(entry(current->mm, COW_TARGET) == own);
        assert(do_wait(pid, (int *)COW_TARGET) == 0 && find_proc(pid) == NULL);
        assert(*(int *)data(current->mm, COW_TARGET) == 55);
        cprintf("COW wait OOM retains zombie/retry PASS\n");
    } else if (phase == 11) {
        assert(current->cptr == NULL);
        int refs = page_ref(page), count = mm_count(current->mm);
        size_t free_before = nr_free_pages();
        for (int n = 0; n < 4; ++n) {
            cow_fail_after = n;
            int ret = do_fork(0, current->tf->gpr.sp, current->tf);
            cow_fail_after = -1;
            assert(ret == -E_NO_MEM && current->cptr == NULL);
            assert(page_ref(page) == refs && mm_count(current->mm) == count);
        }
        assert(nr_free_pages() == free_before);
        cprintf("COW do_fork allocation failures PASS stages=4\n");
    } else if (phase == 12) {
        assert(own & PTE_COW);
        oom_pid = current->pid; oom_pte = own; oom_epc = 0;
        cow_fail_after = 0;
    } else panic("unexpected COW phase");
    physical_seen++;
    // The old single-ref frame may have been freed by a successful copyout.
    own = entry(current->mm, COW_TARGET); page = pte2page(own);
    cprintf("COW physical phase=%d pid=%d pa=%lx pte=%lx ref=%d\n",
            phase, current->pid, PTE_ADDR(own), own, page_ref(page));
}

// Invoked only by the temporary trap hook, before the normal fatal exit.
void cow_fault_failure_check(struct trapframe *tf) {
    if (current == NULL || current->pid != oom_pid || cow_fail_after != 0) return;
    assert(tf->cause == CAUSE_STORE_PAGE_FAULT && tf->badvaddr == COW_TARGET);
    assert(entry(current->mm, COW_TARGET) == oom_pte);
    assert(*data(current->mm, COW_TARGET) == 55);
    oom_epc = tf->epc; assert(oom_epc != 0);
    cow_fail_after = -1;
    cprintf("COW user fault OOM preserves mapping PASS epc=%lx\n", oom_epc);
}
