#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <sched.h>
#include <challenge_sched.h>
#include <challenge_sched_common.h>

/* Shortest Remaining Time First.  Every tick subtracts 10 ms from the running
 * process's remaining work and preempts it if another runnable process has a
 * smaller remaining time. */
static void
srtf_init(struct run_queue *rq) {
    c1_list_init(rq);
}

static void
srtf_enqueue(struct run_queue *rq, struct proc_struct *proc) {
    c1_list_enqueue(rq, proc);
}

static void
srtf_dequeue(struct run_queue *rq, struct proc_struct *proc) {
    c1_list_dequeue(rq, proc);
}

static struct proc_struct *
srtf_pick_next(struct run_queue *rq) {
    struct proc_struct *best = NULL;
    list_entry_t *le = list_next(&rq->run_list);
    while (le != &rq->run_list) {
        struct proc_struct *p = le2proc(le, run_link);
        if (best == NULL || p->lab6_remaining < best->lab6_remaining) {
            best = p;
        }
        le = list_next(le);
    }
    return best;
}

static void
srtf_proc_tick(struct run_queue *rq, struct proc_struct *proc) {
    if (proc->lab6_remaining > 0) {
        if (proc->lab6_remaining >= 10) {
            proc->lab6_remaining -= 10;
        } else {
            proc->lab6_remaining = 0;
        }
    }

    list_entry_t *le = list_next(&rq->run_list);
    while (le != &rq->run_list) {
        struct proc_struct *p = le2proc(le, run_link);
        if (p->lab6_remaining < proc->lab6_remaining) {
            proc->need_resched = 1;
            break;
        }
        le = list_next(le);
    }
}

struct sched_class srtf_sched_class = {
    .name = "srtf_scheduler",
    .init = srtf_init,
    .enqueue = srtf_enqueue,
    .dequeue = srtf_dequeue,
    .pick_next = srtf_pick_next,
    .proc_tick = srtf_proc_tick,
};
