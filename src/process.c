#include "process.h"
#include "memory.h"
#include "scheduler.h"
#include "serial.h"

#define MAX_PID_VALUE 0x7FFFFFFF

static pcb_t pcb_table[MAX_PROCESSES];
static int process_mgr_initialized = 0;
static int next_pid = 1;
static int current_pid = -1;

static uint32_t read_esp(void)
{
    uint32_t esp_val;
    __asm__ volatile ("mov %%esp, %0" : "=r"(esp_val));
    return esp_val;
}

static int is_executing_on_stack(const pcb_t *pcb)
{
    uint32_t esp_val;
    uint32_t base;
    uint32_t top;

    if (pcb == NULL || pcb->stack_base == NULL || pcb->stack_size == 0) {
        return 0;
    }

    esp_val = read_esp();
    base = (uint32_t)pcb->stack_base;
    top = base + (uint32_t)pcb->stack_size;

    return (esp_val >= base && esp_val < top);
}

static void zero_bytes(void *dst, size_t len)
{
    uint8_t *p = (uint8_t *)dst;

    for (size_t i = 0; i < len; i++) {
        p[i] = 0;
    }
}

static void copy_name(char *dst, const char *src, size_t max_len)
{
    const char *fallback = "unnamed";
    const char *in = (src != NULL && src[0] != '\0') ? src : fallback;
    size_t i = 0;

    if (max_len == 0) {
        return;
    }

    while (i + 1 < max_len && in[i] != '\0') {
        dst[i] = in[i];
        i++;
    }

    dst[i] = '\0';
}

static void process_exit_trampoline(void)
{
    if (current_pid > PID_NULL) {
        int rc = process_terminate(current_pid);

        if (rc != PROC_OK) {
            serial_puts("Failed to terminate the exiting process.\n");
        } else if (yield() != SCHEDULER_OK) {
            serial_puts("Failed to schedule after process exit.\n");
        }
    }

    for (;;) {
        __asm__ volatile ("hlt");
    }
}

static int find_slot_by_pid(int pid)
{
    if (pid < 0) {
        return -1;
    }

    for (int i = 0; i < MAX_PROCESSES; i++) {
        if (pcb_table[i].state != PROC_UNUSED && pcb_table[i].pid == pid) {
            return i;
        }
    }

    return -1;
}

static int find_free_slot(void)
{
    for (int i = 0; i < MAX_PROCESSES; i++) {
        if (pcb_table[i].state == PROC_UNUSED) {
            return i;
        }
    }

    return -1;
}

static int allocate_pid(void)
{
    int candidate = (next_pid >= 1) ? next_pid : 1;

    for (int attempts = 0; attempts < MAX_PROCESSES + 1; attempts++) {
        if (find_slot_by_pid(candidate) < 0) {
            next_pid = (candidate >= MAX_PID_VALUE) ? 1 : (candidate + 1);
            return candidate;
        }

        candidate = (candidate >= MAX_PID_VALUE) ? 1 : (candidate + 1);
    }

    return PROC_ERR_FULL;
}

/* Creates the initial stack frame and CPU context for a new process. */
static int init_stack_and_context(pcb_t *pcb, void (*entry_point)(void))
{
    uint32_t base = (uint32_t)pcb->stack_base;
    uint32_t top = (base + (uint32_t)pcb->stack_size) & ~0xFU;
    uint32_t frame_bytes = 7U * (uint32_t)sizeof(uint32_t);
    uint32_t *sp;

    if (top <= base + frame_bytes) {
        return PROC_ERR_INVALID;
    }

    sp = (uint32_t *)top;
    *(--sp) = (uint32_t)process_exit_trampoline;
    *(--sp) = (uint32_t)entry_point;
    *(--sp) = INIT_EFLAGS;
    *(--sp) = 0U;
    *(--sp) = 0U;
    *(--sp) = 0U;
    *(--sp) = 0U;

    pcb->esp = (uint32_t)sp;

    zero_bytes(&pcb->context, sizeof(cpu_context_t));
    pcb->context.esp = pcb->esp;
    pcb->context.eip = (uint32_t)entry_point;
    pcb->context.eflags = INIT_EFLAGS;

    return PROC_OK;
}

static int process_create_internal(int pid,
                                   const char *name,
                                   void (*entry_point)(void),
                                   size_t stack_size,
                                   uint32_t priority)
{
    int slot;
    void *stack_base;
    pcb_t *pcb;

    if (pid < 0 || entry_point == NULL || stack_size < MIN_STACK_SIZE) {
        return PROC_ERR_INVALID;
    }

    if (find_slot_by_pid(pid) >= 0) {
        return PROC_ERR_INVALID;
    }

    slot = find_free_slot();
    if (slot < 0) {
        return PROC_ERR_FULL;
    }

    stack_base = kmalloc_owned(stack_size, pid);
    if (stack_base == NULL) {
        return PROC_ERR_NOMEM;
    }

    pcb = &pcb_table[slot];
    zero_bytes(pcb, sizeof(pcb_t));

    pcb->pid = pid;
    pcb->state = PROC_READY;
    pcb->priority = priority;
    pcb->stack_base = stack_base;
    pcb->stack_size = stack_size;
    pcb->entry_point = entry_point;
    copy_name(pcb->name, name, PROCESS_NAME_MAX);

    if (init_stack_and_context(pcb, entry_point) != PROC_OK) {
        memory_free_process(pid);
        zero_bytes(pcb, sizeof(pcb_t));
        return PROC_ERR_INVALID;
    }

    return pid;
}

void process_init(void)
{
    int preserved_current_pid = -1;

    if (process_mgr_initialized) {
        for (int i = 0; i < MAX_PROCESSES; i++) {
            if (pcb_table[i].state != PROC_UNUSED) {
                if (is_executing_on_stack(&pcb_table[i])) {
                    if (pcb_table[i].pid == current_pid) {
                        preserved_current_pid = current_pid;
                    }
                    continue;
                }

                memory_free_process(pcb_table[i].pid);
                zero_bytes(&pcb_table[i], sizeof(pcb_t));
            }
        }
    } else {
        for (int i = 0; i < MAX_PROCESSES; i++) {
            zero_bytes(&pcb_table[i], sizeof(pcb_t));
        }

        process_mgr_initialized = 1;
    }

    next_pid = 1;

    if (preserved_current_pid >= 0) {
        current_pid = preserved_current_pid;

        while (find_slot_by_pid(next_pid) >= 0) {
            next_pid = (next_pid >= MAX_PID_VALUE) ? 1 : (next_pid + 1);
        }
    } else {
        current_pid = -1;
    }
}

int process_create_null(const char *name, void (*entry_point)(void), size_t stack_size)
{
    if (!process_mgr_initialized) {
        return PROC_ERR_INVALID;
    }

    if (find_slot_by_pid(PID_NULL) >= 0) {
        return PROC_ERR_INVALID;
    }

    return process_create_internal(
        PID_NULL,
        (name != NULL && name[0] != '\0') ? name : "null",
        entry_point,
        stack_size,
        0U
    );
}

int process_create(const char *name,
                   void (*entry_point)(void),
                   size_t stack_size,
                   uint32_t priority)
{
    int pid;

    if (!process_mgr_initialized) {
        return PROC_ERR_INVALID;
    }

    if (entry_point == NULL || stack_size < MIN_STACK_SIZE) {
        return PROC_ERR_INVALID;
    }

    if (find_free_slot() < 0) {
        return PROC_ERR_FULL;
    }

    pid = allocate_pid();

    if (pid < 0) {
        return pid;
    }

    return process_create_internal(pid, name, entry_point, stack_size, priority);
}

static void restore_current_after_deactivate(int pid)
{
    pcb_t *null_pcb;

    if (current_pid != pid) {
        return;
    }

    null_pcb = (pid != PID_NULL) ? process_get(PID_NULL) : NULL;

    if (null_pcb != NULL) {
        current_pid = PID_NULL;
        null_pcb->state = PROC_RUNNING;
    } else {
        current_pid = -1;
    }
}

static int is_valid_state_transition(int pid,
                                     process_state_t from,
                                     process_state_t to)
{
    if (to < PROC_READY || to > PROC_TERMINATED) {
        return 0;
    }

    if (pid == PID_NULL && to == PROC_TERMINATED) {
        return 0;
    }

    if (from == to) {
        return 1;
    }

    switch (from) {
        case PROC_READY:
            return (to == PROC_TERMINATED);

        case PROC_RUNNING:
            return (to == PROC_READY || to == PROC_BLOCKED || to == PROC_TERMINATED);

        case PROC_BLOCKED:
            return (to == PROC_READY || to == PROC_TERMINATED);

        case PROC_TERMINATED:
            return 0;

        default:
            return 0;
    }
}

int process_destroy(int pid)
{
    int slot;

    if (!process_mgr_initialized || pid < 0) {
        return PROC_ERR_INVALID;
    }

    if (pid == PID_NULL) {
        return PROC_ERR_PROTECTED;
    }

    slot = find_slot_by_pid(pid);

    if (slot < 0) {
        return PROC_ERR_NOT_FOUND;
    }

    if (is_executing_on_stack(&pcb_table[slot])) {
        return PROC_ERR_PROTECTED;
    }

    memory_free_process(pid);
    zero_bytes(&pcb_table[slot], sizeof(pcb_t));
    restore_current_after_deactivate(pid);

    return PROC_OK;
}

pcb_t* process_get(int pid)
{
    int slot;

    if (!process_mgr_initialized) {
        return NULL;
    }

    slot = find_slot_by_pid(pid);

    if (slot < 0) {
        return NULL;
    }

    return &pcb_table[slot];
}

pcb_t* process_current(void)
{
    if (!process_mgr_initialized || current_pid < 0) {
        return NULL;
    }

    return process_get(current_pid);
}

int process_set_current(int pid)
{
    pcb_t *pcb = process_get(pid);
    pcb_t *prev;

    if (pcb == NULL) {
        return PROC_ERR_NOT_FOUND;
    }

    if (pcb->state != PROC_READY && pcb->state != PROC_RUNNING) {
        return PROC_ERR_INVALID;
    }

    if (current_pid >= 0 && current_pid != pid) {
        prev = process_get(current_pid);

        if (prev != NULL && prev->state == PROC_RUNNING) {
            prev->state = PROC_READY;
        }
    }

    current_pid = pid;
    pcb->state = PROC_RUNNING;

    return PROC_OK;
}

int process_set_state(int pid, process_state_t new_state)
{
    pcb_t *pcb = process_get(pid);

    if (pcb == NULL) {
        return PROC_ERR_NOT_FOUND;
    }

    if (!is_valid_state_transition(pid, pcb->state, new_state)) {
        return PROC_ERR_INVALID;
    }

    pcb->state = new_state;

    if (new_state != PROC_RUNNING) {
        restore_current_after_deactivate(pid);
    }

    return PROC_OK;
}

uint32_t process_count(void)
{
    uint32_t count = 0;

    if (!process_mgr_initialized) {
        return 0;
    }

    for (int i = 0; i < MAX_PROCESSES; i++) {
        if (pcb_table[i].state != PROC_UNUSED) {
            count++;
        }
    }

    return count;
}

const char* process_state_name(process_state_t state)
{
    switch (state) {
        case PROC_UNUSED:     return "UNUSED";
        case PROC_READY:      return "READY";
        case PROC_RUNNING:    return "RUNNING";
        case PROC_BLOCKED:    return "BLOCKED";
        case PROC_TERMINATED: return "TERMINATED";
        default:              return "UNKNOWN";
    }
}


int process_terminate(int pid)
{
    pcb_t *pcb;
    int rc;

    if (!process_mgr_initialized || pid < 0) {
        return PROC_ERR_INVALID;
    }

    if (pid == PID_NULL) {
        return PROC_ERR_PROTECTED;
    }

    pcb = process_get(pid);
    if (pcb == NULL) {
        return PROC_ERR_NOT_FOUND;
    }

    if (is_executing_on_stack(pcb)) {
        if (pcb->state != PROC_TERMINATED &&
            !is_valid_state_transition(pid, pcb->state, PROC_TERMINATED)) {
            return PROC_ERR_INVALID;
        }

        pcb->state = PROC_TERMINATED;
        return PROC_OK;
    }

    if (pcb->state != PROC_TERMINATED) {
        rc = process_set_state(pid, PROC_TERMINATED);
        if (rc != PROC_OK) {
            return rc;
        }
    }

    rc = process_destroy(pid);
    if (rc == PROC_ERR_PROTECTED) {
        return PROC_OK;   
    }

    return rc;
}


int process_reap_terminated(void)
{
    int reaped = 0;

    if (!process_mgr_initialized) {
        return 0;
    }

    for (int i = 0; i < MAX_PROCESSES; i++) {
        if (pcb_table[i].state == PROC_TERMINATED) {
            if (process_destroy(pcb_table[i].pid) == PROC_OK) {
                reaped++;
            }
        }
    }

    return reaped;
}

int process_block(int pid)
{
    return process_set_state(pid, PROC_BLOCKED);
}


int process_unblock(int pid)
{
    pcb_t *pcb = process_get(pid);

    if (pcb == NULL) {
        return PROC_ERR_NOT_FOUND;
    }

    if (pcb->state != PROC_BLOCKED) {
        return PROC_ERR_INVALID;
    }

    return process_set_state(pid, PROC_READY);
}

/*
 * Block the CURRENT process on itself (used by ipc_receive).
 * Unlike process_block(), this does NOT hand "current" to the null process:
 * the caller must call yield() right after, and yield() needs current to
 * still point at this PCB so ctxsw() saves the stack into the right PCB.
 */
int process_block_current(void)
{
    pcb_t *pcb = process_current();

    if (pcb == NULL) {
        return PROC_ERR_NOT_FOUND;
    }

    if (pcb->pid == PID_NULL) {
        return PROC_ERR_PROTECTED;     /* the null process must never block */
    }

    if (pcb->state != PROC_RUNNING) {
        return PROC_ERR_INVALID;
    }

    pcb->state = PROC_BLOCKED;
    return PROC_OK;
}

int process_get_current_pid(void)
{
    pcb_t *pcb = process_current();

    return (pcb != NULL) ? pcb->pid : -1;
}

int process_get_state(int pid)
{
    pcb_t *pcb = process_get(pid);

    if (pcb == NULL) {
        return PROC_ERR_NOT_FOUND;
    }

    return (int)pcb->state;
}

const char* process_get_name(int pid)
{
    pcb_t *pcb = process_get(pid);

    return (pcb != NULL) ? pcb->name : NULL;
}

int process_get_priority(int pid, uint32_t *out)
{
    pcb_t *pcb;

    if (out == NULL) {
        return PROC_ERR_INVALID;
    }

    pcb = process_get(pid);
    if (pcb == NULL) {
        return PROC_ERR_NOT_FOUND;
    }

    *out = pcb->priority;
    return PROC_OK;
}

uint32_t process_count_by_state(process_state_t state)
{
    uint32_t count = 0;

    if (!process_mgr_initialized) {
        return 0;
    }

    for (int i = 0; i < MAX_PROCESSES; i++) {
        if (pcb_table[i].state != PROC_UNUSED && pcb_table[i].state == state) {
            count++;
        }
    }

    return count;
}

static void dump_uint(uint32_t n)
{
    if (n >= 10) {
        dump_uint(n / 10);
    }
    serial_putc('0' + (n % 10));
}

/* Print s, then spaces up to width columns. */
static void dump_padded(const char *s, uint32_t width)
{
    uint32_t len = 0;

    while (s[len] != '\0') {
        serial_putc(s[len]);
        len++;
    }

    while (len < width) {
        serial_putc(' ');
        len++;
    }
}

static uint32_t digit_count(uint32_t n)
{
    uint32_t digits = 1;

    while (n >= 10) {
        n /= 10;
        digits++;
    }

    return digits;
}

void process_dump(void)
{
    serial_puts("PID   NAME                STATE       PRIO  STACK\n");

    for (int i = 0; i < MAX_PROCESSES; i++) {
        if (pcb_table[i].state == PROC_UNUSED) {
            continue;
        }

        dump_uint((uint32_t)pcb_table[i].pid);
        for (uint32_t pad = digit_count((uint32_t)pcb_table[i].pid); pad < 6; pad++) {
            serial_putc(' ');
        }

        dump_padded(pcb_table[i].name, 20);
        dump_padded(process_state_name(pcb_table[i].state), 12);

        dump_uint(pcb_table[i].priority);
        for (uint32_t pad = digit_count(pcb_table[i].priority); pad < 6; pad++) {
            serial_putc(' ');
        }

        dump_uint((uint32_t)pcb_table[i].stack_size);
        serial_puts("\n");
    }
}
