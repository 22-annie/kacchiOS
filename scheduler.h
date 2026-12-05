#ifndef SCHEDULER_H
#define SCHEDULER_H

#include "process.h"

#define SCHEDULER_DEFAULT_QUANTUM 5U
#define SCHEDULER_AGING_LIMIT 10U

#define SCHEDULER_OK 0
#define SCHEDULER_ERR -1
#define SCHEDULER_NO_SWITCH -2

void scheduler_init(void);

int scheduler_set_time_quantum(uint32_t quantum);
uint32_t scheduler_get_time_quantum(void);

int scheduler_enqueue(int pid);
int scheduler_dequeue(void);

int scheduler_select_next(void);
int scheduler_tick(void);

uint32_t scheduler_ready_count(void);

#endif
