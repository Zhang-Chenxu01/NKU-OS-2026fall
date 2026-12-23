#ifndef __USER_LIBS_CHAL_WORK_H__
#define __USER_LIBS_CHAL_WORK_H__

#include <defs.h>

/* Keep the same inner loop in the calibration and workload binaries. */
static __noinline void
spin_work(uint32_t units) {
    volatile uint32_t x = 1;
    for (uint32_t i = 0; i < units; i ++) {
        x = x * 1103515245u + 12345u;
    }
    (void)x;
}

#endif
