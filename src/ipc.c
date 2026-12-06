#include "ipc.h"
#include "process.h"
#include "scheduler.h"

/* Move the message out of pcb's mailbox into the caller's variables. */
static void take_message(pcb_t *pcb, uint32_t *msg_out, int *sender_out)
{
    if (msg_out != NULL) {
        *msg_out = pcb->msg;
    }

    if (sender_out != NULL) {
        *sender_out = pcb->msg_sender;
    }

    pcb->msg = 0;
    pcb->msg_sender = -1;
    pcb->has_msg = 0;
}


/* Send msg to dest_pid. Wakes the receiver if it is blocked in receive. */
int ipc_send(int dest_pid, uint32_t msg)
{
    pcb_t *dest = process_get(dest_pid);

    if (dest == NULL) {
        return IPC_ERR_NOT_FOUND;
    }

    if (dest->state == PROC_TERMINATED) {
        return IPC_ERR_DEAD;
    }

    if (dest->has_msg) {
        return IPC_ERR_FULL;
    }

    dest->msg = msg;
    dest->msg_sender = process_get_current_pid();
    dest->has_msg = 1;

    /* Receiver was waiting for this message: BLOCKED -> READY. */
    if (dest->state == PROC_BLOCKED && dest->waiting_msg) {
        dest->waiting_msg = 0;

        if (process_unblock(dest_pid) != PROC_OK) {
            return IPC_ERR_INVALID;
        }

        if (scheduler_enqueue(dest_pid) != SCHEDULER_OK) {
            return IPC_ERR_SCHED;
        }
    }

    return IPC_OK;
}


/* Non-blocking receive for the current process. */
int ipc_try_receive(uint32_t *msg_out, int *sender_out)
{
    pcb_t *self = process_current();

    if (self == NULL) {
        return IPC_ERR_INVALID;
    }

    if (!self->has_msg) {
        return IPC_ERR_EMPTY;
    }

    take_message(self, msg_out, sender_out);
    return IPC_OK;
}


/*
 * Blocking receive for the current process.
 * If the mailbox is empty the process becomes BLOCKED and gives up the CPU;
 * ipc_send() makes it READY again. The null process never blocks: it gets
 * IPC_ERR_EMPTY instead.
 */
int ipc_receive(uint32_t *msg_out, int *sender_out)
{
    pcb_t *self = process_current();

    if (self == NULL) {
        return IPC_ERR_INVALID;
    }

    while (!self->has_msg) {
        if (self->pid == PID_NULL) {
            return IPC_ERR_EMPTY;
        }

        self->waiting_msg = 1;

        if (process_block_current() != PROC_OK) {
            self->waiting_msg = 0;
            return IPC_ERR_INVALID;
        }

        if (yield() != SCHEDULER_OK) {
            return IPC_ERR_SCHED;
        }
    }

    take_message(self, msg_out, sender_out);
    return IPC_OK;
}


/* 1 if pid has an unread message, 0 if not, error code if no such pid. */
int ipc_has_message(int pid)
{
    pcb_t *pcb = process_get(pid);

    if (pcb == NULL) {
        return IPC_ERR_NOT_FOUND;
    }

    return pcb->has_msg ? 1 : 0;
}
