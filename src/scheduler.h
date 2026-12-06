#ifndef SCHEDULER_H
#define SCHEDULER_H

#include "process.h"

/*
 * Scheduling policy: Priority scheduling with Round Robin and Aging.
 *
 *  - A larger priority number means a more important process.
 *  - The READY process with the highest EFFECTIVE priority runs next.
 *  - Processes with equal effective priority run in FIFO order, so a set of
 *    equal-priority processes is scheduled Round Robin.
 *  - Aging: every scheduling round a process spends waiting in the ready
 *    queue counts towards a boost. Each SCHEDULER_AGING_LIMIT rounds add +1
 *    to its effective priority, so a low-priority process cannot starve.
 *    The boost resets to 0 once the process is picked to run.
 *  - Time quantum: scheduler_run_tick() counts CPU ticks for the running
 *    process and forces a context switch when the quantum is used up.
 */

#define SCHEDULER_DEFAULT_QUANTUM 5U
#define SCHEDULER_AGING_LIMIT     3U   /* waiting rounds per +1 priority */

#define SCHEDULER_OK         0
#define SCHEDULER_ERR       -1
#define SCHEDULER_NO_SWITCH -2

void scheduler_init(void);

int      scheduler_set_time_quantum(uint32_t quantum);
uint32_t scheduler_get_time_quantum(void);

int scheduler_enqueue(int pid);
int scheduler_dequeue(void);

int scheduler_select_next(void);
int scheduler_tick(void);

/* Cooperative context switch to the next process. */
int yield(void);

/* Simulated timer tick: switches when the time quantum expires. */
int scheduler_run_tick(void);

uint32_t scheduler_ready_count(void);
int      scheduler_effective_priority(int pid);
void     scheduler_dump(void);

#endif
