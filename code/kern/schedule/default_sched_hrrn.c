#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <sched.h>
#include <clock.h>
#include <challenge_sched.h>
#include <challenge_sched_common.h>

/* Highest Response Ratio Next, non-preemptive.
 * response ratio = (waiting + service) / service. */
static void
hrrn_init(struct run_queue *rq) {
    c1_list_init(rq);
}

static void
hrrn_enqueue(struct run_queue *rq, struct proc_struct *proc) {
    if (proc->time_slice <= 0) {
        proc->time_slice = rq->max_time_slice;
    }
    c1_list_enqueue(rq, proc);
}

static void
hrrn_dequeue(struct run_queue *rq, struct proc_struct *proc) {
    c1_list_dequeue(rq, proc);
}

static struct proc_struct *
hrrn_pick_next(struct run_queue *rq) {
    uint64_t now = (uint64_t)ticks * 10;
    struct proc_struct *best = NULL;
    uint64_t best_wait = 0, best_service = 1;

    list_entry_t *le = list_next(&rq->run_list);
    while (le != &rq->run_list) {
        struct proc_struct *p = le2proc(le, run_link);
        uint64_t wait = now > p->lab6_arrival ? now - p->lab6_arrival : 0;
        uint64_t service = p->lab6_burst ? p->lab6_burst : 1;

        if (best == NULL ||
            (wait + service) * best_service > (best_wait + best_service) * service) {
            best = p;
            best_wait = wait;
            best_service = service;
        }
        le = list_next(le);
    }
    return best;
}

static void
hrrn_proc_tick(struct run_queue *rq, struct proc_struct *proc) {
    (void)rq;
    (void)proc;
}

struct sched_class hrrn_sched_class = {
    .name = "hrrn_scheduler",
    .init = hrrn_init,
    .enqueue = hrrn_enqueue,
    .dequeue = hrrn_dequeue,
    .pick_next = hrrn_pick_next,
    .proc_tick = hrrn_proc_tick,
};
