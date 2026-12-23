#ifndef __KERN_SCHEDULE_CHALLENGE_SCHED_H__
#define __KERN_SCHEDULE_CHALLENGE_SCHED_H__

#include <sched.h>

/* Challenge 1 scheduler classes, in LAB6_SCHED order. */
extern struct sched_class sjf_sched_class;
extern struct sched_class srtf_sched_class;
extern struct sched_class hrrn_sched_class;
extern struct sched_class edf_sched_class;
extern struct sched_class mlfq_sched_class;
extern struct sched_class mlq_sched_class;
extern struct sched_class fifo_sched_class;
extern struct sched_class priority_np_sched_class;
extern struct sched_class priority_p_sched_class;
extern struct sched_class priority_rr_sched_class;
extern struct sched_class lottery_sched_class;

/* Reseed between runs, before the next lottery draw. */
void lottery_set_seed(uint64_t seed);

/* The id of the scheduler selected at build time (SYS_lab6_sched_id). */
int lab6_sched_id(void);

#endif /* !__KERN_SCHEDULE_CHALLENGE_SCHED_H__ */
