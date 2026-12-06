#include "scheduler.h"
#include "serial.h"

typedef struct {
    int      pid;
    uint32_t waiting_rounds;   /* scheduling rounds spent waiting (aging) */
} ready_entry_t;

static ready_entry_t ready_queue[MAX_PROCESSES];

static uint32_t queue_count   = 0;
static uint32_t time_quantum  = SCHEDULER_DEFAULT_QUANTUM;
static uint32_t elapsed_ticks = 0;


/* Initialize the scheduler and ready queue. */
void scheduler_init(void)
{
    queue_count   = 0;
    elapsed_ticks = 0;
    time_quantum  = SCHEDULER_DEFAULT_QUANTUM;

    for (uint32_t i = 0; i < MAX_PROCESSES; i++) {
        ready_queue[i].pid = -1;
        ready_queue[i].waiting_rounds = 0;
    }
}


/* Set the time quantum (number of ticks a process may run). */
int scheduler_set_time_quantum(uint32_t quantum)
{
    if (quantum == 0) {
        return SCHEDULER_ERR;
    }

    time_quantum  = quantum;
    elapsed_ticks = 0;

    return SCHEDULER_OK;
}


/* Return the current time quantum. */
uint32_t scheduler_get_time_quantum(void)
{
    return time_quantum;
}


/* Return the queue index of pid, or -1 if it is not queued. */
static int find_in_queue(int pid)
{
    for (uint32_t i = 0; i < queue_count; i++) {
        if (ready_queue[i].pid == pid) {
            return (int)i;
        }
    }

    return -1;
}


/* Remove ready_queue[index], keeping the FIFO order of the others. */
static void remove_at(uint32_t index)
{
    for (uint32_t i = index; i + 1 < queue_count; i++) {
        ready_queue[i] = ready_queue[i + 1];
    }

    queue_count--;
}


/* Base priority + aging boost of one queue entry. */
static uint32_t entry_effective_priority(const ready_entry_t *entry)
{
    pcb_t *pcb = process_get(entry->pid);
    uint32_t base = (pcb != NULL) ? pcb->priority : 0U;

    return base + (entry->waiting_rounds / SCHEDULER_AGING_LIMIT);
}


/* Add a READY process to the end of the queue. */
int scheduler_enqueue(int pid)
{
    pcb_t *pcb = process_get(pid);

    if (pcb == NULL || pid == PID_NULL) {
        return SCHEDULER_ERR;
    }

    if (pcb->state != PROC_READY) {
        return SCHEDULER_ERR;
    }

    if (find_in_queue(pid) >= 0) {
        return SCHEDULER_ERR;
    }

    if (queue_count >= MAX_PROCESSES) {
        return SCHEDULER_ERR;
    }

    ready_queue[queue_count].pid = pid;
    ready_queue[queue_count].waiting_rounds = 0;
    queue_count++;

    return SCHEDULER_OK;
}


/*
 * Remove and return the READY process with the highest effective priority.
 * Ties go to the entry closest to the front (FIFO / Round Robin).
 * Stale entries (destroyed or no longer READY) are dropped.
 */
int scheduler_dequeue(void)
{
    while (queue_count > 0) {
        uint32_t best = 0;
        uint32_t best_prio = entry_effective_priority(&ready_queue[0]);

        for (uint32_t i = 1; i < queue_count; i++) {
            uint32_t prio = entry_effective_priority(&ready_queue[i]);

            if (prio > best_prio) {      /* strictly greater keeps FIFO ties */
                best = i;
                best_prio = prio;
            }
        }

        int pid = ready_queue[best].pid;
        pcb_t *pcb = process_get(pid);

        remove_at(best);

        if (pcb != NULL && pcb->state == PROC_READY) {
            return pid;
        }
    }

    return -1;
}


/* Aging: every process still waiting gets one more waiting round. */
static void scheduler_apply_aging(void)
{
    for (uint32_t i = 0; i < queue_count; i++) {
        ready_queue[i].waiting_rounds++;
    }
}


/* Pick the next process and update process states (no stack switch). */
int scheduler_select_next(void)
{
    int current_pid = process_get_current_pid();

    /* Everyone who waited through this round ages. */
    scheduler_apply_aging();

    /* Put the previous running process back at the end of the queue. */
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

    /* The chosen process starts a fresh time quantum. */
    elapsed_ticks = 0;

    int next_pid = scheduler_dequeue();

    /* Fall back to the null process if nothing else is READY. */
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

    if (process_set_current(next_pid) != PROC_OK) {
        return SCHEDULER_ERR;
    }

    return next_pid;
}


/* One timer tick: selects a new process when the quantum expires. */
int scheduler_tick(void)
{
    elapsed_ticks++;

    if (elapsed_ticks < time_quantum) {
        return SCHEDULER_NO_SWITCH;
    }

    return scheduler_select_next();
}


/*
 * Give the CPU to the next READY process (cooperative context switch).
 * The current process may be RUNNING (goes back to the queue),
 * BLOCKED (waiting for IPC) or TERMINATED (exiting).
 */
int yield(void)
{
    pcb_t *old_pcb = process_current();
    pcb_t *new_pcb;
    int next_pid;

    if (old_pcb == NULL ||
        (old_pcb->state != PROC_RUNNING &&
         old_pcb->state != PROC_BLOCKED &&
         old_pcb->state != PROC_TERMINATED)) {
        return SCHEDULER_ERR;
    }

    next_pid = scheduler_select_next();
    if (next_pid < 0) {
        return next_pid;
    }

    new_pcb = process_get(next_pid);
    if (new_pcb == NULL) {
        return SCHEDULER_ERR;
    }

    if (old_pcb != new_pcb) {
        ctxsw(old_pcb, new_pcb);
    }

    /* Back on our own stack: free processes that exited meanwhile. */
    process_reap_terminated();
    return SCHEDULER_OK;
}


/*
 * Simulated timer tick for the running process. Processes call this once
 * per unit of work; after time_quantum ticks the CPU is switched away.
 * Returns SCHEDULER_NO_SWITCH while the quantum is not used up.
 */
int scheduler_run_tick(void)
{
    elapsed_ticks++;

    if (elapsed_ticks < time_quantum) {
        return SCHEDULER_NO_SWITCH;
    }

    return yield();
}


/* Number of processes waiting in the ready queue. */
uint32_t scheduler_ready_count(void)
{
    return queue_count;
}


/* Effective priority of a queued process, or -1 if it is not queued. */
int scheduler_effective_priority(int pid)
{
    int index = find_in_queue(pid);

    if (index < 0) {
        return -1;
    }

    return (int)entry_effective_priority(&ready_queue[index]);
}


static void print_uint(uint32_t n)
{
    if (n >= 10) {
        print_uint(n / 10);
    }
    serial_putc('0' + (n % 10));
}


/* Print the ready queue with base and effective (aged) priorities. */
void scheduler_dump(void)
{
    serial_puts("Time quantum: ");
    print_uint(time_quantum);
    serial_puts(" ticks, ready queue (");
    print_uint(queue_count);
    serial_puts("):\n");

    for (uint32_t i = 0; i < queue_count; i++) {
        pcb_t *pcb = process_get(ready_queue[i].pid);

        serial_puts("  PID ");
        print_uint((uint32_t)ready_queue[i].pid);
        serial_puts("  base=");
        print_uint(pcb != NULL ? pcb->priority : 0U);
        serial_puts("  effective=");
        print_uint(entry_effective_priority(&ready_queue[i]));
        serial_puts("  waited=");
        print_uint(ready_queue[i].waiting_rounds);
        serial_puts("\n");
    }
}
