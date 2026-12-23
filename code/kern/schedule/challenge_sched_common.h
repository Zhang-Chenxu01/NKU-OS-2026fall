#ifndef __KERN_SCHEDULE_CHALLENGE_COMMON_H__
#define __KERN_SCHEDULE_CHALLENGE_COMMON_H__

#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <sched.h>

/* Challenge 1: shared helpers for the plain-list schedulers (SJF, SRTF,
 * HRRN, EDF). MLFQ / MLQ use the per-level helpers below. */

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
