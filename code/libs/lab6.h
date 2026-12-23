#ifndef __LIBS_LAB6_H__
#define __LIBS_LAB6_H__

#include <defs.h>

/* Copied out to the parent at wait time, after the worker has stopped. */
struct lab6_sample {
    uint32_t released_ms;
    uint32_t priority;
    uint32_t start_ms;
    uint32_t finish_ms;
    uint32_t work;
    uint32_t cpu_ticks;
    uint32_t demotion_ticks[2];
};

#endif
