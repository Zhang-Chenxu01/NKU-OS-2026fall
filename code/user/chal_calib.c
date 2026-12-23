#include <ulib.h>
#include <stdio.h>
#include <chal_work.h>

int
main(void) {
#ifdef UNITS_PER_MS
    const uint32_t lengths[] = {100, 150, 200, 250, 300, 400, 500, 600, 800, 1000};
#else
    const uint32_t lengths[] = {200000000, 200000000};
#endif
    spin_work(10000000);  // Warm up translated code before reading the clock.
    for (int i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i ++) {
        uint32_t units = lengths[i];
#ifdef UNITS_PER_MS
        units *= UNITS_PER_MS;
#endif
        uint32_t start = gettime_msec();
        spin_work(units);
        uint32_t elapsed = gettime_msec() - start;
        cprintf("CALIB units=%u ms=%u\n", units, elapsed);
    }
    cprintf("CALIB DONE\n");
    return 0;
}
