#include <defs.h>
#include <unistd.h>
#include <syscall.h>

static inline int
syscall(int64_t num, uint64_t arg0, uint64_t arg1, uint64_t arg2,
        uint64_t arg3, uint64_t arg4) {
    register uint64_t a0 asm("a0") = (uint64_t)num;
    register uint64_t a1 asm("a1") = arg0;
    register uint64_t a2 asm("a2") = arg1;
    register uint64_t a3 asm("a3") = arg2;
    register uint64_t a4 asm("a4") = arg3;
    register uint64_t a5 asm("a5") = arg4;

    /* Describe the actual ABI to the compiler; keep the result XLEN-wide
     * until C converts it to the public int return type. */
    asm volatile ("ecall"
        : "+r" (a0), "+r" (a1), "+r" (a2),
          "+r" (a3), "+r" (a4), "+r" (a5)
        :
        : "memory");
    return (int)a0;
}

int
sys_exit(int64_t error_code) {
    return syscall(SYS_exit, (uint64_t)error_code, 0, 0, 0, 0);
}

int
sys_fork(void) {
    return syscall(SYS_fork, 0, 0, 0, 0, 0);
}

int
sys_wait(int64_t pid, int *store) {
    return syscall(SYS_wait, (uint64_t)pid, (uintptr_t)store, 0, 0, 0);
}

int
sys_exec(const char *name, size_t len, unsigned char *binary, size_t size) {
    return syscall(SYS_exec, (uintptr_t)name, len, (uintptr_t)binary, size, 0);
}

int
sys_yield(void) {
    return syscall(SYS_yield, 0, 0, 0, 0, 0);
}

int
sys_kill(int64_t pid) {
    return syscall(SYS_kill, (uint64_t)pid, 0, 0, 0, 0);
}

int
sys_getpid(void) {
    return syscall(SYS_getpid, 0, 0, 0, 0, 0);
}

int
sys_putc(int64_t c) {
    return syscall(SYS_putc, (uint64_t)c, 0, 0, 0, 0);
}

int
sys_pgdir(void) {
    return syscall(SYS_pgdir, 0, 0, 0, 0, 0);
}

int
sys_gettime(void) {
    return syscall(SYS_gettime, 0, 0, 0, 0, 0);
}

void
sys_lab6_set_priority(uint64_t priority) {
    syscall(SYS_lab6_set_priority, priority, 0, 0, 0, 0);
}

int
sys_sleep(int64_t ms) {
    return syscall(SYS_sleep, (uint64_t)ms, 0, 0, 0, 0);
}

void
sys_lab6_set_job(uint64_t units, uint64_t burst_ms,
                 uint64_t arrival, uint64_t deadline) {
    syscall(SYS_lab6_set_job, units, burst_ms, arrival, deadline, 0);
}

int
sys_lab6_sched_id(void) {
    return syscall(SYS_lab6_sched_id, 0, 0, 0, 0, 0);
}

void
sys_lab6_prepare(uint32_t units, uint32_t burst, uint32_t arrival,
                 uint32_t deadline, uint32_t priority) {
    syscall(SYS_lab6_set_job, units, burst, arrival, deadline, priority ? priority : 1);
}

int
sys_lab6_collect(int pid, int *status, struct lab6_sample *sample) {
    return syscall(SYS_wait, pid, (uintptr_t)status, (uintptr_t)sample, 0, 0);
}

void
sys_lab6_finish(uint32_t start, uint32_t finish, uint32_t work) {
    syscall(SYS_lab6_finish, start, finish, work, 0, 0);
}

int
sys_lab6_seed(uint64_t seed) {
    return syscall(SYS_lab6_seed, seed, 0, 0, 0, 0);
}

void
sys_lab6_print(const char *s, size_t len) {
    syscall(SYS_lab6_print, (uintptr_t)s, len, 0, 0, 0);
}
