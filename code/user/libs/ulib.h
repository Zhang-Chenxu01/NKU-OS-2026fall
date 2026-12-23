#ifndef __USER_LIBS_ULIB_H__
#define __USER_LIBS_ULIB_H__

#include <defs.h>
#include <lab6.h>

void __warn(const char *file, int line, const char *fmt, ...);
void __noreturn __panic(const char *file, int line, const char *fmt, ...);

#define warn(...)                                       \
    __warn(__FILE__, __LINE__, __VA_ARGS__)

#define panic(...)                                      \
    __panic(__FILE__, __LINE__, __VA_ARGS__)

#define assert(x)                                       \
    do {                                                \
        if (!(x)) {                                     \
            panic("assertion failed: %s", #x);          \
        }                                               \
    } while (0)

// static_assert(x) will generate a compile-time error if 'x' is false.
#define static_assert(x)                                \
    switch (x) { case 0: case (x): ; }

void __noreturn exit(int error_code);
int fork(void);
int wait(void);
int waitpid(int pid, int *store);
// Replace this process with an in-memory ELF image; only errors return.
int exec(const char *name, size_t len, unsigned char *binary, size_t size);
void yield(void);
int kill(int pid);
int getpid(void);
void print_pgdir(void);
unsigned int gettime_msec(void);
void lab6_setpriority(uint32_t priority);
void sleep(unsigned int ms);
void lab6_setjob(uint32_t units, uint32_t burst_ms,
                 uint32_t arrival, uint32_t deadline);
int lab6_schedid(void);
void lab6_prepare(uint32_t units, uint32_t burst, uint32_t arrival,
                  uint32_t deadline, uint32_t priority);
int lab6_collect(int pid, int *status, struct lab6_sample *sample);
void __noreturn lab6_finish(uint32_t start, uint32_t finish, uint32_t work);
int lab6_seed(uint64_t seed);
void lab6_printline(const char *s);

#endif /* !__USER_LIBS_ULIB_H__ */
