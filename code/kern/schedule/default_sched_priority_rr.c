#include <challenge_sched.h>
#include <challenge_sched_common.h>

static void
priority_rr_proc_tick(struct run_queue *rq, struct proc_struct *proc) {
    c1_slice_tick(rq, proc);
    if (!proc->need_resched) {
        c1_priority_tick(rq, proc);
    }
}

struct sched_class priority_rr_sched_class = {
    .name = "priority_rr_scheduler",
    .init = c1_list_init,
    .enqueue = c1_slice_enqueue,
    .dequeue = c1_list_dequeue,
    .pick_next = c1_priority_pick_next,
    .proc_tick = priority_rr_proc_tick,
};
