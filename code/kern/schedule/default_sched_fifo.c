#include <challenge_sched.h>
#include <challenge_sched_common.h>

static struct proc_struct *
fifo_pick_next(struct run_queue *rq) {
    if (list_empty(&rq->run_list)) {
        return NULL;
    }
    return le2proc(list_next(&rq->run_list), run_link);
}

struct sched_class fifo_sched_class = {
    .name = "fifo_scheduler",
    .init = c1_list_init,
    .enqueue = c1_list_enqueue,
    .dequeue = c1_list_dequeue,
    .pick_next = fifo_pick_next,
    .proc_tick = c1_nonpreemptive_tick,
};
