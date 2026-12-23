#include <list.h>
#include <sync.h>
#include <proc.h>
#include <sched.h>
#include <assert.h>
#include <stdio.h>
#include <default_sched.h>
#include <challenge_sched.h>
#include <clock.h>

#ifndef LAB6_SCHED
#define LAB6_SCHED 0
#endif

static struct sched_class *sched_class;
static struct run_queue __rq;
static struct run_queue *rq = &__rq;

int
lab6_sched_id(void) {
    return LAB6_SCHED;
}

static inline void
sched_class_enqueue(struct proc_struct *proc) {
    if (proc != idleproc) {
        assert(proc->state == PROC_RUNNABLE && proc->rq == NULL);
        if (proc->runs == 0) {
            proc->sample.released_ms = ticks * 10;
            proc->sample.priority = proc->lab6_priority;
        }
        sched_class->enqueue(rq, proc);
    }
}

static inline void
sched_class_dequeue(struct proc_struct *proc) {
    assert(proc->rq == rq);
    sched_class->dequeue(rq, proc);
}

static inline struct proc_struct *
sched_class_pick_next(void) {
    return sched_class->pick_next(rq);
}

void
sched_class_proc_tick(struct proc_struct *proc) {
    /* Challenge 1: wake processes whose sleep() deadline has passed. */
    // set_links inserts at the head. Release simultaneous arrivals oldest first.
    list_entry_t *le = list_prev(&proc_list);
    while (le != &proc_list) {
        struct proc_struct *p = le2proc(le, list_link);
        le = list_prev(le);
        if (p->state == PROC_SLEEPING && p->wait_state == WT_SLEEP &&
            (int64_t)ticks * 10 >= (int64_t)p->sleep_until) {
            wakeup_proc(p);
        }
    }

    if (proc != idleproc) {
        proc->sample.cpu_ticks ++;
        sched_class->proc_tick(rq, proc);
#if LAB6_SCHED == 6
        int level = proc->lab6_level;
        if (level > 0 && level <= 2 && !proc->sample.demotion_ticks[level - 1]) {
            proc->sample.demotion_ticks[level - 1] = proc->sample.cpu_ticks;
        }
#endif
    } else {
        proc->need_resched = 1;
    }
}

void
sched_init(void) {
#if LAB6_SCHED == 1
    sched_class = &stride_sched_class;
#elif LAB6_SCHED == 2
    sched_class = &sjf_sched_class;
#elif LAB6_SCHED == 3
    sched_class = &srtf_sched_class;
#elif LAB6_SCHED == 4
    sched_class = &hrrn_sched_class;
#elif LAB6_SCHED == 5
    sched_class = &edf_sched_class;
#elif LAB6_SCHED == 6
    sched_class = &mlfq_sched_class;
#elif LAB6_SCHED == 7
    sched_class = &mlq_sched_class;
#elif LAB6_SCHED == 8
    sched_class = &fifo_sched_class;
#elif LAB6_SCHED == 9
    sched_class = &priority_np_sched_class;
#elif LAB6_SCHED == 10
    sched_class = &priority_p_sched_class;
#elif LAB6_SCHED == 11
    sched_class = &priority_rr_sched_class;
#elif LAB6_SCHED == 12
    sched_class = &lottery_sched_class;
#else
    sched_class = &default_sched_class;
#endif
    rq->max_time_slice = MAX_TIME_SLICE;
    sched_class->init(rq);
    cprintf("sched class: %s\n", sched_class->name);
}

void
wakeup_proc(struct proc_struct *proc) {
    assert(proc->state != PROC_ZOMBIE);
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        if (proc->state != PROC_RUNNABLE) {
            proc->state = PROC_RUNNABLE;
            proc->wait_state = 0;
            if (proc != current) {
                sched_class_enqueue(proc);
            }
        } else {
            warn("wakeup runnable process.\n");
        }
    }
    local_intr_restore(intr_flag);
}

//LAB4 function3 2413042
void schedule(void)
{
    bool intr_flag;
    struct proc_struct *next = NULL;

    // The whole selection plus the switch must be atomic w.r.t. interrupts.
    local_intr_save(intr_flag);
    {
        current->need_resched = 0;

        // The running process is outside the queue until it yields the CPU.
        if (current->state == PROC_RUNNABLE) {
            sched_class_enqueue(current);
        }
        next = sched_class_pick_next();
        if (next != NULL) {
            assert(next->state == PROC_RUNNABLE);
            sched_class_dequeue(next);
        }

        // No runnable thread: fall back to idleproc.
        if (next == NULL)
        {
            next = idleproc;
        }

        next->runs++;
        if (next != current)
        {
            proc_run(next);
        }
    }
    local_intr_restore(intr_flag);
}

