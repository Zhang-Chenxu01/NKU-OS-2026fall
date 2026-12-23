#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <sched.h>
#include <challenge_sched.h>
#include <challenge_sched_common.h>

/* Multi-Level Feedback Queue.
 * Three levels, level 0 is the highest priority.  A new process starts at
 * level 0; when it uses up its quantum at a level it is demoted to the next
 * level.  Processes at the same level are served round-robin. */
static const int mlfq_quantum[LAB6_SCHED_LEVELS] = {2, 5, 10};

static void
mlfq_init(struct run_queue *rq) {
    c1_levels_init(rq);
}

static int
mlfq_clamp_level(int level) {
    if (level < 0) {
        return 0;
    }
    if (level >= LAB6_SCHED_LEVELS) {
        return LAB6_SCHED_LEVELS - 1;
    }
    return level;
}

static void
mlfq_enqueue(struct run_queue *rq, struct proc_struct *proc) {
    int level = mlfq_clamp_level(proc->lab6_level);
    proc->lab6_level = level;
    if (proc->time_slice <= 0 || proc->time_slice > mlfq_quantum[level]) {
        proc->time_slice = mlfq_quantum[level];
    }
    c1_levels_enqueue(rq, proc, level);
}

static void
mlfq_dequeue(struct run_queue *rq, struct proc_struct *proc) {
    c1_levels_dequeue(rq, proc);
}

static struct proc_struct *
mlfq_pick_next(struct run_queue *rq) {
    int i;
    for (i = 0; i < LAB6_SCHED_LEVELS; i ++) {
        if (!list_empty(&rq->lab6_level_list[i])) {
            return le2proc(list_next(&rq->lab6_level_list[i]), run_link);
        }
    }
    return NULL;
}

static void
mlfq_proc_tick(struct run_queue *rq, struct proc_struct *proc) {
    (void)rq;
    if (proc->time_slice > 0) {
        proc->time_slice --;
    }
    if (proc->time_slice == 0) {
        proc->need_resched = 1;
        if (proc->lab6_level < LAB6_SCHED_LEVELS - 1) {
            proc->lab6_level ++;
        }
    }
}

struct sched_class mlfq_sched_class = {
    .name = "mlfq_scheduler",
    .init = mlfq_init,
    .enqueue = mlfq_enqueue,
    .dequeue = mlfq_dequeue,
    .pick_next = mlfq_pick_next,
    .proc_tick = mlfq_proc_tick,
};
