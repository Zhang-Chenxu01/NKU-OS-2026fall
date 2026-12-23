#include <unistd.h>
#include <proc.h>
#include <syscall.h>
#include <trap.h>
#include <stdio.h>
#include <pmm.h>
#include <assert.h>
#include <error.h>
#include <vmm.h>
#include <clock.h>
#include <sync.h>
#include <sched.h>
#include <challenge_sched.h>
#include <string.h>

//lab5 function1 2411326
static bool syscall_user_access(uintptr_t addr, size_t len, bool write)
{
    /* mm == NULL makes user_mem_check accept kernel addresses; user calls
     * must never use that trusted-kernel fallback. No pointer is dereferenced
     * here: do_wait/do_execve own the actual copy and its lifetime. */
    return current->mm != NULL && len != 0 &&
           user_mem_check(current->mm, addr, len, write);
}

static int sys_exit(uint64_t arg[])
{
    return do_exit((int)arg[0]);
}

static int sys_fork(uint64_t arg[])
{
    struct trapframe *tf = current->tf;
    return do_fork(0, tf->gpr.sp, tf);
}

static int sys_wait(uint64_t arg[])
{
    int *code_store = (int *)(uintptr_t)arg[1];
    if (code_store != NULL &&
        !syscall_user_access((uintptr_t)code_store, sizeof(*code_store), 1))
    {
        return -E_INVAL;
    }
    struct lab6_sample *sample = (struct lab6_sample *)(uintptr_t)arg[2];
    if (sample != NULL && !syscall_user_access((uintptr_t)sample, sizeof(*sample), 1)) {
        return -E_INVAL;
    }
    return do_wait_sample((int)arg[0], code_store, sample);
}

static int sys_exec(uint64_t arg[])
{
    const char *name = (const char *)(uintptr_t)arg[0];
    size_t len = arg[1];
    unsigned char *binary = (unsigned char *)(uintptr_t)arg[2];
    size_t size = arg[3];
    if (!syscall_user_access((uintptr_t)name, len, 0) ||
        !syscall_user_access((uintptr_t)binary, size, 0))
    {
        return -E_INVAL;
    }
    return do_execve(name, len, binary, size);
}

static int sys_yield(uint64_t arg[])
{
    return do_yield();
}

static int sys_kill(uint64_t arg[])
{
    return do_kill((int)arg[0]);
}

static int sys_getpid(uint64_t arg[])
{
    return current->pid;
}

static int sys_putc(uint64_t arg[])
{
    cputchar((int)arg[0]);
    return 0;
}

static int sys_pgdir(uint64_t arg[])
{
    print_pgdir();
    return 0;
}

static int sys_gettime(uint64_t arg[])
{
    return (int)(ticks * 10);
}

static int sys_lab6_set_priority(uint64_t arg[])
{
    lab6_set_priority((uint32_t)arg[0]);
    return 0;
}

static int sys_lab6_set_job(uint64_t arg[])
{
    // The legacy wrapper passes zero in a5. A nonzero value describes only
    // the next child; priorities are normalized before the first enqueue.
    if (arg[4] != 0) {
        current->next_job.units = (uint32_t)arg[0];
        current->next_job.burst = (uint32_t)arg[1];
        current->next_job.arrival = (uint32_t)arg[2];
        current->next_job.deadline = (uint32_t)arg[3];
        current->next_job.priority = (uint32_t)arg[4];
        return 0;
    }
    current->next_job.priority = 0;
    current->lab6_burst_units = (uint32_t)arg[0];
    current->lab6_burst = (uint32_t)arg[1];
    current->lab6_remaining = (uint32_t)arg[1];
    current->lab6_arrival = (uint32_t)arg[2];
    current->lab6_deadline = (uint32_t)arg[3];
    current->lab6_level = 0;
    return 0;
}

static int sys_lab6_sched_id(uint64_t arg[])
{
    (void)arg;
    return lab6_sched_id();
}

static int sys_lab6_finish(uint64_t arg[])
{
    current->sample.start_ms = (uint32_t)arg[0];
    current->sample.finish_ms = (uint32_t)arg[1];
    current->sample.work = (uint32_t)arg[2];
    return do_exit(0);
}

static int sys_lab6_seed(uint64_t arg[])
{
    if (lab6_sched_id() != 12) {
        return -E_INVAL;
    }
    lottery_set_seed(arg[0]);
    return 0;
}

/* Print one complete line with interrupts disabled, so a timer tick (or a
 * concurrently scheduled process) cannot split a measurement row. */
static int sys_lab6_print(uint64_t arg[])
{
    const char *s = (const char *)(uintptr_t)arg[0];
    size_t len = (size_t)arg[1];
    if (len == 0 || len > 255 ||
        !syscall_user_access((uintptr_t)s, len, 0)) {
        return -E_INVAL;
    }
    char buf[256];
    memcpy(buf, s, len);
    buf[len] = '\0';
    bool intr_flag;
    local_intr_save(intr_flag);
    cprintf("%s", buf);
    local_intr_restore(intr_flag);
    return 0;
}

static int sys_sleep(uint64_t arg[])
{
    uint32_t ms = (uint32_t)arg[0];
    if (ms == 0) {
        return 0;
    }
    bool intr_flag;
    local_intr_save(intr_flag);
    if (current->state == PROC_RUNNABLE) {
        current->state = PROC_SLEEPING;
        current->wait_state = WT_SLEEP;
        current->sleep_until = (uint32_t)(ticks * 10) + ms;
        local_intr_restore(intr_flag);
        schedule();
        return 0;
    }
    local_intr_restore(intr_flag);
    return 0;
}

static int (*const syscalls[])(uint64_t arg[]) = {
    [SYS_exit]              sys_exit,
    [SYS_fork]              sys_fork,
    [SYS_wait]              sys_wait,
    [SYS_exec]              sys_exec,
    [SYS_yield]             sys_yield,
    [SYS_kill]              sys_kill,
    [SYS_getpid]            sys_getpid,
    [SYS_putc]              sys_putc,
    [SYS_pgdir]             sys_pgdir,
    [SYS_gettime]           sys_gettime,
    [SYS_lab6_set_priority]  sys_lab6_set_priority,
    [SYS_sleep]             sys_sleep,
    [SYS_lab6_sched_id]     sys_lab6_sched_id,
    [SYS_lab6_set_job]      sys_lab6_set_job,
    [SYS_lab6_finish]       sys_lab6_finish,
    [SYS_lab6_seed]         sys_lab6_seed,
    [SYS_lab6_print]        sys_lab6_print,
};

#define NUM_SYSCALLS        ((sizeof(syscalls)) / (sizeof(syscalls[0])))

//lab5 function1 2411326

void syscall(void)
{
    assert(current != NULL && current->tf != NULL);
    struct trapframe *tf = current->tf;
    uint64_t num = tf->gpr.a0;
    if (num >= NUM_SYSCALLS || syscalls[num] == NULL)
    {
        tf->gpr.a0 = -E_INVAL;
        return;
    }

    uint64_t arg[] = {
        tf->gpr.a1, tf->gpr.a2, tf->gpr.a3, tf->gpr.a4, tf->gpr.a5,
    };
    int ret = syscalls[num](arg);
    /* A successful exit never returns here. exec may replace the active
     * trapframe; write through current->tf after the service has returned. */
    current->tf->gpr.a0 = (intptr_t)ret;
}
