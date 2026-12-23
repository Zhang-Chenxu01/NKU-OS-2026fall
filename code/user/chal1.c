#include <ulib.h>
#include <stdio.h>
#include <chal_work.h>

#ifndef UNITS_PER_MS
#define UNITS_PER_MS 83333u
#endif
#ifndef CHAL_CASE
#define CHAL_CASE 0  // All rounds; a positive case number replays one round.
#endif
#define MAX_PROCS 8
#define RUNS 5
#define LEAD_MS 100u
#define WINDOW_MS 3000u

typedef struct workload {
    const char *name;
    int n;
    int stagger;                 /* 1: release children at 100 ms intervals */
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
    "rr", "stride", "sjf", "srtf", "hrrn", "edf", "mlfq", "mlq",
    "fifo", "priority_np", "priority_p", "priority_rr", "lottery"
};

/* Probe offsets are relative to a common release barrier. */
typedef struct {
    workload_t jobs;
    uint32_t offsets[MAX_PROCS];
    uint32_t schedulers;
} probe_t;

#define USE(id) (1u << (id))
static const probe_t probes[] = {
    { {"P1", 3, 0, {600, 220, 80}, {1, 1, 1}}, {0, 100, 100}, USE(8) | USE(2) | USE(3) },
    { {"P2", 3, 0, {600, 150, 150}, {1, 5, 5}}, {0, 100, 100}, USE(9) | USE(10) | USE(11) },
    { {"P3", 3, 0, {200, 300, 400}, {1, 1, 1}}, {0}, USE(0) | USE(11) },
    { {"P4", 5, 0, {WINDOW_MS, WINDOW_MS, WINDOW_MS, WINDOW_MS, WINDOW_MS},
                   {1, 2, 3, 4, 5}}, {0}, USE(0) | USE(1) | USE(12) },
    { {"P5", 1, 0, {300}, {1}}, {0}, USE(6) },
};

static const char *protocols[] = {"original", "controlled", "special"};

static void
worker(uint32_t start, uint32_t units, uint32_t stop_ms) {
    uint32_t work = 0;
    if (stop_ms) {
        // Count completed chunks inside the common window, including a zero
        // for a worker that never ran before the window closed.
        const uint32_t chunk = 10000;
        while (gettime_msec() < stop_ms) {
            spin_work(chunk);
            if (gettime_msec() <= stop_ms) {
                work += chunk;
            }
        }
    } else {
        spin_work(units);
        work = units;
    }
    lab6_finish(start, gettime_msec(), work);
}

static void
run_round(int id, int protocol, int index, uint32_t run) {
    uint32_t number = (protocol + 1) * 1000 + (index + 1) * 10 + run;
    if (CHAL_CASE && number != CHAL_CASE) {
        return;
    }
    const workload_t *w = protocol == 2 ? &probes[index].jobs : &workloads[index];
    const char *algo = sched_names[id];
    uint32_t seed = id == 12 ? 241156600u + number : 0;
    if (seed) {
        assert(lab6_seed(seed) == 0);
    }

    int pids[MAX_PROCS];
    uint32_t arrival[MAX_PROCS];
    struct lab6_sample samples[MAX_PROCS];
    uint32_t base = gettime_msec();
    for (int i = 0; i < w->n; i ++) {
        uint32_t burst = w->burst[i];
        uint32_t units = burst * UNITS_PER_MS;
        if (w->stagger) {
            arrival[i] = base + 100 * (i + 1);
        } else if (protocol == 0) {
            arrival[i] = gettime_msec();
        } else {
            arrival[i] = base + LEAD_MS;
            if (protocol == 2) {
                arrival[i] += probes[index].offsets[i];
            }
        }
        lab6_prepare(units, burst, arrival[i], arrival[i] + 3 * burst, w->prio[i]);
        int pid = fork();
        if (pid == 0) {
            uint32_t start = gettime_msec();
            uint32_t stop = protocol == 2 && index == 3 ? base + LEAD_MS + WINDOW_MS : 0;
            worker(start, units, stop);
        }
        assert(pid > 0);
        pids[i] = pid;
    }

    // Capture every exit before printing any rows for this round.
    for (int i = 0; i < w->n; i ++) {
        int status;
        assert(lab6_collect(pids[i], &status, &samples[i]) == 0 && status == 0);
    }
    char line[224];
    snprintf(line, sizeof(line), "BEGIN,%s,%s,%s,%u,%u,%u\n",
             protocols[protocol], algo, w->name, run, seed, base);
    lab6_printline(line);
    for (int i = 0; i < w->n; i ++) {
        struct lab6_sample *m = &samples[i];
        snprintf(line, sizeof(line), "ROW,%s,%s,%u,%d,%u,%u,%u,%u,%u\n",
                 algo, w->name, run, pids[i], w->burst[i] * UNITS_PER_MS,
                 w->burst[i], arrival[i], m->start_ms, m->finish_ms);
        lab6_printline(line);
        snprintf(line, sizeof(line), "META,%d,%d,%u,%u,%u,%u,%u,%u\n",
                 pids[i], i + 1, m->released_ms, m->priority, m->work, m->cpu_ticks,
                 m->demotion_ticks[0], m->demotion_ticks[1]);
        lab6_printline(line);
    }
    lab6_printline("END\n");
}

int
main(void) {
    int id = lab6_schedid();
    assert(id >= 0 && id < sizeof(sched_names) / sizeof(sched_names[0]));
    cprintf("CHAL1 id=%d units_per_ms=%u\n", id, UNITS_PER_MS);
    for (uint32_t run = 1; run <= RUNS; run ++) {
        for (int i = 0; i < NWORKLOADS; i ++) {
            run_round(id, 0, i, run);
            run_round(id, 1, i, run);
        }
        for (int i = 0; i < sizeof(probes) / sizeof(probes[0]); i ++) {
            if (probes[i].schedulers & USE(id)) {
                run_round(id, 2, i, run);
            }
        }
    }
    lab6_printline("CHAL1 DONE\n");
    return 0;
}
