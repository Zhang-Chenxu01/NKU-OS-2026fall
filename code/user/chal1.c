#include <ulib.h>
#include <stdio.h>
#include <string.h>

/*
 * Challenge 1 workload (member A's measurement program).
 *
 * Workloads and the CSV columns follow lab6_doc/挑战1分工.md.  One work unit is
 * one iteration of spin_work(); the calibration coefficient was measured on
 * this machine with user/chal_calib.c (200,000,000 units in 640-660 ms), hence
 * approx. 300000 units per millisecond.
 */
#define UNITS_PER_MS   300000u
#define MAX_PROCS      8
#define RUNS           5

typedef struct workload {
    const char *name;
    int n;
    int stagger;                 /* 1: wait 100 ms between forks */
    unsigned int burst[MAX_PROCS];
    unsigned int prio[MAX_PROCS];
} workload_t;

static const workload_t workloads[] = {
    { "W1", 7, 0,
      { 100, 100, 200, 200, 400, 400, 800 },
      { 1, 1, 1, 1, 1, 1, 1 } },
    { "W2", 5, 1,
      { 200, 300, 400, 500, 600 },
      { 1, 1, 1, 1, 1 } },
    { "W3", 8, 0,
      { 100, 100, 100, 100, 100, 100, 100, 1000 },
      { 1, 1, 1, 1, 1, 1, 1, 1 } },
    { "W4", 8, 0,
      { 100, 150, 200, 250, 300, 400, 500, 600 },
      { 1, 2, 3, 4, 5, 1, 2, 3 } },
};

#define NWORKLOADS    (sizeof(workloads) / sizeof(workloads[0]))

static const char *sched_names[] = {
    "rr", "stride", "sjf", "srtf", "hrrn", "edf", "mlfq", "mlq"
};

/* Per-child globals: the parent sets them before fork(), so the child sees a
 * private copy of its own job description. */
static unsigned int g_units;
static unsigned int g_burst_ms;
static unsigned int g_arrival;
static unsigned int g_prio;
static const char *g_workload;
static const char *g_algo;
static unsigned int g_run;

/* Keep this loop identical to the one in chal_calib.c. */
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

/* Parent's own job while it waits: a tiny burst and the earliest deadline so
 * it can be scheduled promptly to reap children (or to fork the next job in
 * W2).  It is never part of the measured set. */
static void
parent_idle_job(void)
{
    lab6_setjob(1, 1, gettime_msec(), 0);
}

static void
run_workload(const workload_t *w, unsigned int run, const char *algo)
{
    int i;
    unsigned int base = gettime_msec();
    for (i = 0; i < w->n; i ++) {
        unsigned int arrival;
        if (w->stagger) {
            /* W2: fork everything now, but release child i at base + 100*(i+1)
             * ms (do_fork keeps it asleep until then). */
            arrival = base + (unsigned int)(i + 1) * 100u;
        } else {
            arrival = gettime_msec();
        }
        unsigned int burst_ms = w->burst[i];
        unsigned int units = burst_ms * UNITS_PER_MS;

        /* Prepare the job description that the child inherits at fork. */
        lab6_setjob(units, burst_ms, arrival, arrival + 3 * burst_ms);

        g_units = units;
        g_burst_ms = burst_ms;
        g_arrival = arrival;
        g_prio = w->prio[i];
        g_workload = w->name;
        g_algo = algo;
        g_run = run;

        int pid = fork();
        if (pid == 0) {
            unsigned int start = gettime_msec();
            if (g_prio != 1) {
                lab6_setpriority(g_prio);
            }
            spin_work(g_units);
            unsigned int finish = gettime_msec();
            char line[192];
            snprintf(line, sizeof(line), "ROW,%s,%s,%u,%d,%u,%u,%u,%u,%u\n",
                     g_algo, g_workload, g_run, getpid(),
                     g_units, g_burst_ms, g_arrival, start, finish);
            lab6_printline(line);
            exit(0);
        }
    }

    parent_idle_job();
    for (i = 0; i < w->n; i ++) {
        wait();
    }
}

int
main(void)
{
    int id = lab6_schedid();
    const char *algo = "unknown";
    if (id >= 0 && id < (int)(sizeof(sched_names) / sizeof(sched_names[0]))) {
        algo = sched_names[id];
    }

    unsigned int run;
    unsigned int k;
    for (run = 1; run <= RUNS; run ++) {
        for (k = 0; k < NWORKLOADS; k ++) {
            run_workload(&workloads[k], run, algo);
        }
    }
    return 0;
}
