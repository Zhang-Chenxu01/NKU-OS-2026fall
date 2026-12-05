#include <stdio.h>
#include <ulib.h>
#include <error.h>

volatile unsigned char cow_page[8192] __attribute__((aligned(4096)));
volatile int cow_phase __attribute__((aligned(4096)));
static unsigned char badelf[128];

static void observe(int phase) { cow_phase = phase; print_pgdir(); }
static void reap(int pid, int expected) {
    int code = 0;
    assert(waitpid(pid, &code) == 0 && code == expected);
}

int main(void) {
    int pid;
    cow_page[0] = 7;
    pid = fork(); assert(pid >= 0);
    if (pid == 0) {
        observe(1); // actual shared PA, write protection and refcount
        cow_page[0] = 99;
        observe(2); // new private PA, parent still holds original snapshot
        exit(42);
    }
    reap(pid, 42); assert(cow_page[0] == 7);
    observe(3); // single-ref COW also uses the full-copy strategy
    cow_page[0] = 8; observe(4);

    // Parent writes immediately after fork: exercise a previously writable TLB.
    pid = fork(); assert(pid >= 0);
    if (pid == 0) {
        for (int i = 0; i < 4; ++i) yield();
        assert(cow_page[0] == 8); observe(5);
        cow_page[0] = 22; observe(6); exit(43);
    }
    cow_page[0] = 11;
    reap(pid, 43); assert(cow_page[0] == 11);

    // Three processes hold the same page before the grandchild writes it.
    pid = fork(); assert(pid >= 0);
    if (pid == 0) {
        int grand = fork(); assert(grand >= 0);
        if (grand == 0) { observe(7); cow_page[0] = 33; exit(44); }
        reap(grand, 44); assert(cow_page[0] == 11); exit(45);
    }
    reap(pid, 45); assert(cow_page[0] == 11);

    *(volatile unsigned *)(cow_page + 16) = 5;
    pid = fork(); assert(pid >= 0);
    if (pid == 0) {
        unsigned old;
        asm volatile("amoadd.w %0, %2, (%1)" : "=r"(old) :
                     "r"(cow_page + 16), "r"(3) : "memory");
        assert(old == 5 && *(volatile unsigned *)(cow_page + 16) == 8);
        exit(47);
    }
    reap(pid, 47); assert(*(volatile unsigned *)(cow_page + 16) == 5);

    // wait writes a four-byte exit code across two still-COW pages.
    pid = fork(); assert(pid >= 0);
    if (pid == 0) exit(0x12345678);
    assert(waitpid(pid, (int *)(cow_page + 4094)) == 0);
    assert(cow_page[4094] == 0x78 && cow_page[4095] == 0x56 &&
           cow_page[4096] == 0x34 && cow_page[4097] == 0x12);

    for (int i = 0; i < 4; ++i) {
        pid = fork(); assert(pid >= 0);
        if (pid == 0) {
            if (i == 0) *(volatile unsigned char *)(uintptr_t)main = 0;
            if (i == 1) *(volatile unsigned *)0 = 1;
            if (i == 2) *(volatile unsigned *)0xffffffffc0200000UL = 1;
            if (i == 3) *(volatile unsigned *)(0x80000000UL - 256 * 4096) = 1;
            panic("illegal write returned");
        }
        reap(pid, -E_FAULT);
    }
    pid = fork(); assert(pid >= 0);
    if (pid == 0) { for (;;) yield(); }
    assert(kill(pid) == 0); reap(pid, -E_KILLED);
    assert(kill(1) == -E_INVAL); // preserve the I03 protection
    assert(exec("bad", 3, badelf, sizeof(badelf)) == -E_INVAL_ELF);
    for (int i = 0; i < 16; ++i) {
        pid = fork(); assert(pid >= 0);
        if (pid == 0) { cow_page[0] = (unsigned char)i; yield(); exit(46); }
        reap(pid, 46); assert(cow_page[0] == 11);
    }
    observe(8); // isolated kernel CLONE_VM worker, independent kernel stack
    assert(wait() == 0 && cow_page[0] == 88);
    observe(9);
    pid = fork(); assert(pid >= 0);
    if (pid == 0) exit(55);
    for (int i = 0; i < 4; ++i) yield();
    observe(10); // wait OOM retains the zombie; successful retry writes 55
    assert(*(volatile int *)cow_page == 55);
    observe(11); // fail the real do_fork path before publishing any child
    pid = fork(); assert(pid >= 0);
    if (pid == 0) { observe(12); cow_page[0] = 77; panic("OOM store returned"); }
    reap(pid, -E_FAULT); assert(*(volatile int *)cow_page == 55);
    cprintf("COW user lifecycle PASS\n");
    return 0;
}
