#ifndef IPC_H
#define IPC_H

#include "types.h"

/*
 * Inter-Process Communication: message passing with a one-slot mailbox
 * per process (similar to XINU's send/receive).
 *
 *  - ipc_send() never blocks. It fails with IPC_ERR_FULL if the receiver
 *    still has an unread message.
 *  - ipc_receive() blocks (state BLOCKED) until a message arrives.
 *    The sender wakes the receiver up (BLOCKED -> READY).
 *  - ipc_try_receive() is the non-blocking version.
 */

#define IPC_OK              0
#define IPC_ERR_INVALID    -1   /* bad argument or no current process */
#define IPC_ERR_NOT_FOUND  -2   /* receiver PID does not exist */
#define IPC_ERR_FULL       -3   /* receiver's mailbox already holds a message */
#define IPC_ERR_EMPTY      -4   /* no message (non-blocking receive) */
#define IPC_ERR_DEAD       -5   /* receiver has terminated */
#define IPC_ERR_SCHED      -6   /* could not switch to another process */

int ipc_send(int dest_pid, uint32_t msg);
int ipc_receive(uint32_t *msg_out, int *sender_out);
int ipc_try_receive(uint32_t *msg_out, int *sender_out);
int ipc_has_message(int pid);

#endif
