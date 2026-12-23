#include <ulib.h>
#include <stdio.h>

/* One "work unit" is one iteration of this loop; the same loop body is used by
 * the challenge 1 workload program so the conversion stays consistent. */
static void
spin_work(unsigned int units)
{
    volatile unsigned int x = 1;
    unsigned int i;
    for (i = 0; i < units; i ++) {
        x = x * 1103515245u + 12345u;
    }
    (void)x;
}

int
main(void)
{
    unsigned int t0 = gettime_msec();
    spin_work(200000000u);
    unsigned int t1 = gettime_msec();
    cprintf("CALIB units=200000000 ms=%u\n", t1 - t0);
    return 0;
}
