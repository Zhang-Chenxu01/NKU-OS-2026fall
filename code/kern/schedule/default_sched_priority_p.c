#include <challenge_sched.h>
#include <challenge_sched_common.h>

struct sched_class priority_p_sched_class = {
    .name = "priority_p_scheduler",
    .init = c1_list_init,
    .enqueue = c1_list_enqueue,
    .dequeue = c1_list_dequeue,
    .pick_next = c1_priority_pick_next,
    .proc_tick = c1_priority_tick,
};
