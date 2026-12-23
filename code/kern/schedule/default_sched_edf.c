#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <sched.h>
#include <challenge_sched.h>
#include <challenge_sched_common.h>

/* Earliest Deadline First, preemptive.  The declared deadline is an absolute
 * time in ms; the scheduler always runs the runnable process with the earliest
 * deadline. */
static void
edf_init(struct run_queue *rq) {
    c1_list_init(rq);
}

static void
edf_enqueue(struct run_queue *rq, struct proc_struct *proc) {
    if (proc->time_slice <= 0) {
        proc->time_slice = rq->max_time_slice;
    }
    c1_list_enqueue(rq, proc);
}

static void
edf_dequeue(struct run_queue *rq, struct proc_struct *proc) {
    c1_list_dequeue(rq, proc);
}

static struct proc_struct *
edf_pick_next(struct run_queue *rq) {
    struct proc_struct *best = NULL;
    list_entry_t *le = list_next(&rq->run_list);
    while (le != &rq->run_list) {
        struct proc_struct *p = le2proc(le, run_link);
        if (best == NULL || p->lab6_deadline < best->lab6_deadline) {
            best = p;
        }
        le = list_next(le);
    }
    return best;
}

static void
edf_proc_tick(struct run_queue *rq, struct proc_struct *proc) {
    list_entry_t *le = list_next(&rq->run_list);
    while (le != &rq->run_list) {
        struct proc_struct *p = le2proc(le, run_link);
        if (p->lab6_deadline < proc->lab6_deadline) {
            proc->need_resched = 1;
            break;
        }
        le = list_next(le);
    }
}

struct sched_class edf_sched_class = {
    .name = "edf_scheduler",
    .init = edf_init,
    .enqueue = edf_enqueue,
    .dequeue = edf_dequeue,
    .pick_next = edf_pick_next,
    .proc_tick = edf_proc_tick,
};
