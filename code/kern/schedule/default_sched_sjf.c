#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <sched.h>
#include <challenge_sched.h>
#include <challenge_sched_common.h>

/* Shortest Job First, non-preemptive.  Among the runnable processes pick the
 * one with the smallest declared burst; once it runs it keeps the CPU until
 * it exits or blocks. */
static void
sjf_init(struct run_queue *rq) {
    c1_list_init(rq);
}

static void
sjf_enqueue(struct run_queue *rq, struct proc_struct *proc) {
    if (proc->time_slice <= 0) {
        proc->time_slice = rq->max_time_slice;
    }
    c1_list_enqueue(rq, proc);
}

static void
sjf_dequeue(struct run_queue *rq, struct proc_struct *proc) {
    c1_list_dequeue(rq, proc);
}

static struct proc_struct *
sjf_pick_next(struct run_queue *rq) {
    struct proc_struct *best = NULL;
    list_entry_t *le = list_next(&rq->run_list);
    while (le != &rq->run_list) {
        struct proc_struct *p = le2proc(le, run_link);
        if (best == NULL || p->lab6_burst < best->lab6_burst) {
            best = p;
        }
        le = list_next(le);
    }
    return best;
}

static void
sjf_proc_tick(struct run_queue *rq, struct proc_struct *proc) {
    /* Non-preemptive: no tick-driven rescheduling. */
    (void)rq;
    (void)proc;
}

struct sched_class sjf_sched_class = {
    .name = "sjf_scheduler",
    .init = sjf_init,
    .enqueue = sjf_enqueue,
    .dequeue = sjf_dequeue,
    .pick_next = sjf_pick_next,
    .proc_tick = sjf_proc_tick,
};
