#include <defs.h>
#include <syscall.h>
#include <stdio.h>
#include <ulib.h>
#include <string.h>

void
exit(int error_code) {
    sys_exit(error_code);
    cprintf("BUG: exit failed.\n");
    while (1);
}

int
fork(void) {
    return sys_fork();
}

int
wait(void) {
    return sys_wait(0, NULL);
}

int
waitpid(int pid, int *store) {
    return sys_wait(pid, store);
}

int
exec(const char *name, size_t len, unsigned char *binary, size_t size) {
    return sys_exec(name, len, binary, size);
}

void
yield(void) {
    sys_yield();
}

int
kill(int pid) {
    return sys_kill(pid);
}

int
getpid(void) {
    return sys_getpid();
}

//print_pgdir - print the PDT&PT
void
print_pgdir(void) {
    sys_pgdir();
}

unsigned int
gettime_msec(void) {
    return (unsigned int)sys_gettime();
}

void
lab6_setpriority(uint32_t priority) {
    sys_lab6_set_priority(priority);
}

void
sleep(unsigned int ms) {
    sys_sleep((int64_t)ms);
}

void
lab6_setjob(uint32_t units, uint32_t burst_ms,
            uint32_t arrival, uint32_t deadline) {
    sys_lab6_set_job(units, burst_ms, arrival, deadline);
}

int
lab6_schedid(void) {
    return sys_lab6_sched_id();
}

void
lab6_printline(const char *s) {
    sys_lab6_print(s, strlen(s));
}
