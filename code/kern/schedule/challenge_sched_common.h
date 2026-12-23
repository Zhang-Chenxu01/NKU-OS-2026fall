#ifndef __KERN_SCHEDULE_CHALLENGE_COMMON_H__
#define __KERN_SCHEDULE_CHALLENGE_COMMON_H__

#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <sched.h>

/* Shared FIFO list operations. MLFQ / MLQ use the per-level helpers below. */

static inline void
c1_list_init(struct run_queue *rq) {
    list_init(&rq->run_list);
    rq->proc_num = 0;
}

static inline void
c1_list_enqueue(struct run_queue *rq, struct proc_struct *proc) {
    assert(proc->rq == NULL);
    assert(list_empty(&proc->run_link));
    list_add_before(&rq->run_list, &proc->run_link);
    proc->rq = rq;
    rq->proc_num ++;
}

static inline void
c1_list_dequeue(struct run_queue *rq, struct proc_struct *proc) {
    assert(proc->rq == rq);
    assert(!list_empty(&proc->run_link));
    assert(rq->proc_num > 0);
    list_del_init(&proc->run_link);
    proc->rq = NULL;
    rq->proc_num --;
}

static inline void
c1_nonpreemptive_tick(struct run_queue *rq, struct proc_struct *proc) {
    (void)rq;
    (void)proc;
}

static inline uint32_t
c1_priority(const struct proc_struct *proc) {
    return proc->lab6_priority == 0 ? 1 : proc->lab6_priority;
}

static inline struct proc_struct *
c1_priority_pick_next(struct run_queue *rq) {
    struct proc_struct *best = NULL;
    for (list_entry_t *le = list_next(&rq->run_list); le != &rq->run_list; le = list_next(le)) {
        struct proc_struct *p = le2proc(le, run_link);
        // Keep the earliest arrival on ties.
        if (best == NULL || c1_priority(p) > c1_priority(best)) {
            best = p;
        }
    }
    return best;
}

static inline void
c1_priority_tick(struct run_queue *rq, struct proc_struct *proc) {
    struct proc_struct *best = c1_priority_pick_next(rq);
    if (best != NULL && c1_priority(best) > c1_priority(proc)) {
        proc->need_resched = 1;
    }
}

static inline void
c1_slice_enqueue(struct run_queue *rq, struct proc_struct *proc) {
    c1_list_enqueue(rq, proc);
    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice) {
        proc->time_slice = rq->max_time_slice;
    }
}

static inline void
c1_slice_tick(struct run_queue *rq, struct proc_struct *proc) {
    (void)rq;
    if (proc->time_slice > 0) {
        proc->time_slice --;
    }
    if (proc->time_slice == 0) {
        proc->need_resched = 1;
    }
}

static inline void
c1_levels_init(struct run_queue *rq) {
    int i;
    for (i = 0; i < LAB6_SCHED_LEVELS; i ++) {
        list_init(&rq->lab6_level_list[i]);
    }
    rq->proc_num = 0;
}

static inline void
c1_levels_enqueue(struct run_queue *rq, struct proc_struct *proc, int level) {
    assert(level >= 0 && level < LAB6_SCHED_LEVELS);
    assert(proc->rq == NULL);
    assert(list_empty(&proc->run_link));
    list_add_before(&rq->lab6_level_list[level], &proc->run_link);
    proc->lab6_level = level;
    proc->rq = rq;
    rq->proc_num ++;
}

static inline void
c1_levels_dequeue(struct run_queue *rq, struct proc_struct *proc) {
    assert(proc->rq == rq);
    assert(!list_empty(&proc->run_link));
    assert(rq->proc_num > 0);
    list_del_init(&proc->run_link);
    proc->rq = NULL;
    rq->proc_num --;
}

#endif /* !__KERN_SCHEDULE_CHALLENGE_COMMON_H__ */
