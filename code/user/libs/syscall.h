#ifndef __USER_LIBS_SYSCALL_H__
#define __USER_LIBS_SYSCALL_H__

#include <lab6.h>

int sys_exit(int64_t error_code);
int sys_fork(void);
int sys_wait(int64_t pid, int *store);
int sys_exec(const char *name, size_t len, unsigned char *binary, size_t size);
int sys_yield(void);
int sys_kill(int64_t pid);
int sys_getpid(void);
int sys_putc(int64_t c);
int sys_pgdir(void);
int sys_gettime(void);
void sys_lab6_set_priority(uint64_t priority);
int sys_sleep(int64_t ms);
void sys_lab6_set_job(uint64_t units, uint64_t burst_ms,
                      uint64_t arrival, uint64_t deadline);
int sys_lab6_sched_id(void);
void sys_lab6_prepare(uint32_t units, uint32_t burst, uint32_t arrival,
                      uint32_t deadline, uint32_t priority);
int sys_lab6_collect(int pid, int *status, struct lab6_sample *sample);
void sys_lab6_finish(uint32_t start, uint32_t finish, uint32_t work);
int sys_lab6_seed(uint64_t seed);
void sys_lab6_print(const char *s, size_t len);

#endif /* !__USER_LIBS_SYSCALL_H__ */
