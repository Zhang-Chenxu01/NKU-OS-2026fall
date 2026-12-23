#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <sched.h>
#include <challenge_sched.h>
#include <challenge_sched_common.h>

/* Multi-Level Queue with fixed classes.
 * Processes are assigned once to a queue according to their declared burst:
 *   burst <= 200 ms -> level 0, <= 400 ms -> level 1, otherwise level 2.
 * Between queues there is strict priority; inside a queue it is round-robin.
 * The assignment is static (no feedback / demotion). */
static const int mlq_quantum[LAB6_SCHED_LEVELS] = {5, 5, 5};

static int
mlq_level_of(struct proc_struct *proc) {
    if (proc->lab6_burst <= 200) {
        return 0;
    }
    if (proc->lab6_burst <= 400) {
        return 1;
    }
    return 2;
}

static void
mlq_init(struct run_queue *rq) {
    c1_levels_init(rq);
}

static void
mlq_enqueue(struct run_queue *rq, struct proc_struct *proc) {
    int level = mlq_level_of(proc);
    proc->lab6_level = level;
    if (proc->time_slice <= 0 || proc->time_slice > mlq_quantum[level]) {
        proc->time_slice = mlq_quantum[level];
    }
    c1_levels_enqueue(rq, proc, level);
}

static void
mlq_dequeue(struct run_queue *rq, struct proc_struct *proc) {
    c1_levels_dequeue(rq, proc);
}

static struct proc_struct *
mlq_pick_next(struct run_queue *rq) {
    int i;
    for (i = 0; i < LAB6_SCHED_LEVELS; i ++) {
        if (!list_empty(&rq->lab6_level_list[i])) {
            return le2proc(list_next(&rq->lab6_level_list[i]), run_link);
        }
    }
    return NULL;
}

static void
mlq_proc_tick(struct run_queue *rq, struct proc_struct *proc) {
    (void)rq;
    if (proc->time_slice > 0) {
        proc->time_slice --;
    }
    if (proc->time_slice == 0) {
        proc->need_resched = 1;
    }
}

struct sched_class mlq_sched_class = {
    .name = "mlq_scheduler",
    .init = mlq_init,
    .enqueue = mlq_enqueue,
    .dequeue = mlq_dequeue,
    .pick_next = mlq_pick_next,
    .proc_tick = mlq_proc_tick,
};
