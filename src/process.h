#ifndef PROCESS_H
#define PROCESS_H

#include "types.h"

#define MAX_PROCESSES 16
#define PROCESS_NAME_MAX 32
#define DEFAULT_STACK_SIZE 4096
#define MIN_STACK_SIZE 256

#define PID_NULL 0
#define INIT_EFLAGS 0x00000002U

#define PROC_OK 0
#define PROC_ERR_INVALID -1
#define PROC_ERR_FULL -2
#define PROC_ERR_NOMEM -3
#define PROC_ERR_NOT_FOUND -4
#define PROC_ERR_PROTECTED -5
#define PROC_CURRENT PROC_RUNNING

typedef enum {
    PROC_UNUSED = 0,
    PROC_READY,
    PROC_RUNNING,
    PROC_BLOCKED,
    PROC_TERMINATED
} process_state_t;

typedef struct {
    uint32_t eax;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;
    uint32_t esi;
    uint32_t edi;
    uint32_t ebp;
    uint32_t esp;
    uint32_t eip;
    uint32_t eflags;
} cpu_context_t;

typedef struct {
    int pid;
    char name[PROCESS_NAME_MAX];
    process_state_t state;
    uint32_t priority;
    void *stack_base;
    size_t stack_size;
    uint32_t esp;
    void (*entry_point)(void);
    cpu_context_t context;

    /* IPC mailbox (one message slot per process).
       Keep these AFTER esp so ctxsw.S's PCB_ESP_OFFSET stays valid. */
    uint32_t msg;          /* message value waiting to be received */
    int      has_msg;      /* 1 = msg holds an unread message */
    int      msg_sender;   /* PID of the process that sent msg */
    int      waiting_msg;  /* 1 = BLOCKED inside ipc_receive() */
} pcb_t;

/* ctxsw.S reads/writes pcb->esp at this byte offset. */
#define PCB_ESP_OFFSET 52

/* Compile-time check: build fails if pcb_t layout and ctxsw.S disagree. */
typedef char pcb_esp_offset_check[
    (__builtin_offsetof(pcb_t, esp) == PCB_ESP_OFFSET) ? 1 : -1];

void ctxsw(pcb_t *old_pcb, pcb_t *new_pcb);

void process_init(void);

int process_create_null(const char *name, void (*entry_point)(void), size_t stack_size);

int process_create(const char *name, void (*entry_point)(void), size_t stack_size, uint32_t priority);

int process_destroy(int pid);

pcb_t* process_get(int pid);
pcb_t* process_current(void);
int process_set_current(int pid);
int process_set_state(int pid, process_state_t new_state);
uint32_t process_count(void);
const char* process_state_name(process_state_t state);
int         process_terminate(int pid);
int         process_reap_terminated(void);
int         process_block(int pid);
int         process_unblock(int pid);
int         process_block_current(void);

int         process_get_current_pid(void);
int         process_get_state(int pid);
const char* process_get_name(int pid);
int         process_get_priority(int pid, uint32_t *out);
uint32_t    process_count_by_state(process_state_t state);
void        process_dump(void);

#endif