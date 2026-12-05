#include "scheduler.h"

typedef struct {
    int pid;
    uint32_t waiting_ticks;
} ready_entry_t;

static ready_entry_t ready_queue[MAX_PROCESSES];

static uint32_t queue_count = 0;
static uint32_t time_quantum = SCHEDULER_DEFAULT_QUANTUM;
static uint32_t elapsed_ticks = 0;


/* Initialize the scheduler and ready queue. */
void scheduler_init(void)
{
    queue_count = 0;
    elapsed_ticks = 0;
    time_quantum = SCHEDULER_DEFAULT_QUANTUM;

    for (uint32_t i = 0; i < MAX_PROCESSES; i++) {
        ready_queue[i].pid = -1;
        ready_queue[i].waiting_ticks = 0;
    }
}


/* Set the time quantum. */
int scheduler_set_time_quantum(uint32_t quantum)
{
    if (quantum == 0) {
        return SCHEDULER_ERR;
    }

    time_quantum = quantum;
    elapsed_ticks = 0;

    return SCHEDULER_OK;
}


/* Return the current time quantum. */
uint32_t scheduler_get_time_quantum(void)
{
    return time_quantum;
}


/* Check whether a process is already in the queue. */
static int is_already_queued(int pid)
{
    for (uint32_t i = 0; i < queue_count; i++) {
        if (ready_queue[i].pid == pid) {
            return 1;
        }
    }

    return 0;
}


/* Add a READY process to the queue. */
int scheduler_enqueue(int pid)
{
    pcb_t *pcb = process_get(pid);

    if (pcb == NULL || pid == PID_NULL) {
        return SCHEDULER_ERR;
    }

    if (pcb->state != PROC_READY) {
        return SCHEDULER_ERR;
    }

    if (is_already_queued(pid)) {
        return SCHEDULER_ERR;
    }

    if (queue_count >= MAX_PROCESSES) {
        return SCHEDULER_ERR;
    }

    ready_queue[queue_count].pid = pid;
    ready_queue[queue_count].waiting_ticks = 0;

    queue_count++;

    return SCHEDULER_OK;
}


/* Remove and return the first valid READY process. */
int scheduler_dequeue(void)
{
    while (queue_count > 0) {
        int pid = ready_queue[0].pid;
        pcb_t *pcb = process_get(pid);

        for (uint32_t i = 0; i + 1 < queue_count; i++) {
            ready_queue[i] = ready_queue[i + 1];
        }

        queue_count--;

        if (pcb != NULL && pcb->state == PROC_READY) {
            return pid;
        }
    }

    return -1;
}


/* Aging: promote processes that have waited too long. */
static void scheduler_apply_aging(void)
{
    for (uint32_t i = 0; i < queue_count; i++) {
        ready_queue[i].waiting_ticks++;
    }

    /* The first process is already at the front. */
    if (queue_count > 0 &&
        ready_queue[0].waiting_ticks >= SCHEDULER_AGING_LIMIT) {
        ready_queue[0].waiting_ticks = 0;
    }

    /* Promote the first waiting process that reaches the aging limit. */
    for (uint32_t i = 1; i < queue_count; i++) {

        if (ready_queue[i].waiting_ticks >= SCHEDULER_AGING_LIMIT) {

            ready_entry_t aged = ready_queue[i];

            for (uint32_t j = i; j > 0; j--) {
                ready_queue[j] = ready_queue[j - 1];
            }

            aged.waiting_ticks = 0;
            ready_queue[0] = aged;

            break;
        }
    }
}

/* Select the next process using Round Robin. */
int scheduler_select_next(void)
{
    int current_pid = process_get_current_pid();

    /* Put the previous running process at the end. */
    if (current_pid > PID_NULL) {

        pcb_t *current = process_get(current_pid);

        if (current != NULL && current->state == PROC_RUNNING) {

            if (process_set_state(current_pid, PROC_READY) != PROC_OK) {
                return SCHEDULER_ERR;
            }

            if (scheduler_enqueue(current_pid) != SCHEDULER_OK) {
                return SCHEDULER_ERR;
            }
        }
    }

    /* Select the next READY process. */
    int next_pid = scheduler_dequeue();

    /* Fall back to the null process if the queue is empty. */
    if (next_pid < 0) {

        pcb_t *null_process = process_get(PID_NULL);

        if (null_process != NULL &&
            (null_process->state == PROC_READY ||
             null_process->state == PROC_RUNNING)) {

            if (process_set_current(PID_NULL) == PROC_OK) {
                return PID_NULL;
            }
        }

        return SCHEDULER_ERR;
    }

    /* Update the process manager's current process. */
    if (process_set_current(next_pid) != PROC_OK) {
        return SCHEDULER_ERR;
    }

    return next_pid;
}


/* Called once per timer tick. */
int scheduler_tick(void)
{
    scheduler_apply_aging();

    elapsed_ticks++;

    if (elapsed_ticks < time_quantum) {
    return SCHEDULER_NO_SWITCH;
}

    elapsed_ticks = 0;

    return scheduler_select_next();
}


/* Return the number of waiting processes. */
uint32_t scheduler_ready_count(void)
{
    return queue_count;
}
