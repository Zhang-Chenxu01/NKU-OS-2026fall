#ifndef __KERN_SCHEDULE_CHALLENGE_SCHED_H__
#define __KERN_SCHEDULE_CHALLENGE_SCHED_H__

#include <sched.h>

/* Challenge 1 scheduler classes (member A's algorithms). */
extern struct sched_class sjf_sched_class;
extern struct sched_class srtf_sched_class;
extern struct sched_class hrrn_sched_class;
extern struct sched_class edf_sched_class;
extern struct sched_class mlfq_sched_class;
extern struct sched_class mlq_sched_class;

/* The id of the scheduler selected at build time (SYS_lab6_sched_id). */
int lab6_sched_id(void);

#endif /* !__KERN_SCHEDULE_CHALLENGE_SCHED_H__ */
