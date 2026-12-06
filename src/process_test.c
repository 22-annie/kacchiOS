/* process_test.c - Unit tests for PCB creation and process management */
#include "process_test.h"
#include "process.h"
#include "memory.h"
#include "serial.h"
#include "string.h"

static int passed = 0;
static int failed = 0;

static void print_uint(uint32_t n)
{
    if (n >= 10) {
        print_uint(n / 10);
    }
    serial_putc('0' + (n % 10));
}

static void check(const char *name, int condition)
{
    serial_puts(condition ? "[PASS] " : "[FAIL] ");
    serial_puts(name);
    serial_puts("\n");
    if (condition) {
        passed++;
    } else {
        failed++;
    }
}

static void dummy_entry_a(void)
{
    for (;;) {
        __asm__ volatile ("hlt");
    }
}

static void dummy_entry_b(void)
{
    for (;;) {
        __asm__ volatile ("hlt");
    }
}

/* Test Null Process (PID 0) reservation, protection, and safe re-init */
static void test_null_process(int null_already_existed)
{
    uint32_t before = memory_free_bytes();
    int pid0;
    pcb_t *pcb0;

    if (!null_already_existed) {
        pid0 = process_create_null("null", dummy_entry_a, DEFAULT_STACK_SIZE);
        pcb0 = process_get(PID_NULL);
        check("null: created with PID 0", pid0 == PID_NULL && pcb0 != NULL);
        check("null: priority is 0 and state is READY",
              pcb0 != NULL && pcb0->priority == 0U && pcb0->state == PROC_READY);
        check("null: process_set_current(0) marks RUNNING",
              process_set_current(PID_NULL) == PROC_OK &&
              process_current() == pcb0 &&
              pcb0->state == PROC_RUNNING);
    }

    check("null: duplicate PID 0 creation rejected",
          process_create_null("null2", dummy_entry_a, DEFAULT_STACK_SIZE) == PROC_ERR_INVALID);
    check("null: process_destroy(0) rejected",
          process_destroy(PID_NULL) == PROC_ERR_PROTECTED &&
          process_get(PID_NULL) != NULL);

    if (!null_already_existed) {
        /* Verify process_init() reclaims active stacks instead of orphaning them */
        process_init();
        check("null: process_init reclaims test stack cleanly",
              process_count() == 0U && memory_free_bytes() == before);
    }
}

/* Test multiple PCB creations, unique PIDs, lookup, and clean destruction */
static void test_create_and_pids(void)
{
    uint32_t before = memory_free_bytes();
    int p1 = process_create("alpha", dummy_entry_a, DEFAULT_STACK_SIZE, 1);
    int p2 = process_create("beta",  dummy_entry_b, DEFAULT_STACK_SIZE, 2);
    int p3 = process_create("gamma", dummy_entry_a, DEFAULT_STACK_SIZE, 3);

    pcb_t *pcb1 = process_get(p1);
    pcb_t *pcb2 = process_get(p2);
    pcb_t *pcb3 = process_get(p3);

    check("create: three processes created with valid PIDs >= 1",
          p1 >= 1 && p2 >= 1 && p3 >= 1);
    check("create: assigned PIDs are unique",
          p1 != p2 && p2 != p3 && p1 != p3);
    check("create: PCBs retrieved with matching names and READY state",
          pcb1 != NULL && strcmp(pcb1->name, "alpha") == 0 && pcb1->state == PROC_READY &&
          pcb2 != NULL && strcmp(pcb2->name, "beta")  == 0 && pcb2->state == PROC_READY &&
          pcb3 != NULL && strcmp(pcb3->name, "gamma") == 0 && pcb3->state == PROC_READY);

    check("create: destroy all test processes succeeds",
          process_destroy(p1) == PROC_OK &&
          process_destroy(p2) == PROC_OK &&
          process_destroy(p3) == PROC_OK);
    check("create: heap restored after destroying test processes",
          memory_free_bytes() == before);
}

/* Test downward stack bounds, alignment, CPU context, and initial stack frame */
static void test_stack_and_context(void)
{
    uint32_t before = memory_free_bytes();
    int pid = process_create("ctx_proc", dummy_entry_b, DEFAULT_STACK_SIZE, 5);
    pcb_t *pcb = process_get(pid);
    uint32_t base;
    uint32_t top;
    uint32_t *frame;

    check("context: PCB created", pid >= 1 && pcb != NULL);
    if (pcb != NULL) {
        base = (uint32_t)pcb->stack_base;
        top  = base + (uint32_t)pcb->stack_size;
        frame = (uint32_t *)pcb->esp;

        check("context: stack_base non-NULL and size matches",
              pcb->stack_base != NULL && pcb->stack_size == DEFAULT_STACK_SIZE);
        check("context: esp strictly inside stack and 4-byte aligned",
              pcb->esp >= base && pcb->esp < top && (pcb->esp & 3U) == 0U);
        check("context: eip/esp/eflags initialized correctly (IF=0)",
              pcb->context.eip == (uint32_t)dummy_entry_b &&
              pcb->context.esp == pcb->esp &&
              pcb->context.eflags == INIT_EFLAGS);
        check("context: general-purpose registers zeroed",
              pcb->context.eax == 0U && pcb->context.ebx == 0U &&
              pcb->context.ecx == 0U && pcb->context.edx == 0U &&
              pcb->context.esi == 0U && pcb->context.edi == 0U &&
              pcb->context.ebp == 0U);
        check("context: initial stack frame holds saved regs, EFLAGS, EIP, guard",
              frame[0] == 0U && frame[1] == 0U && frame[2] == 0U && frame[3] == 0U &&
              frame[4] == INIT_EFLAGS &&
              frame[5] == (uint32_t)dummy_entry_b &&
              frame[6] != 0U);
    }

    process_destroy(pid);
    check("context: heap restored", memory_free_bytes() == before);
}

/* Test invalid inputs, name truncation safety, and bad lookups */
static void test_invalid_inputs(void)
{
    uint32_t before = memory_free_bytes();
    int pid_unnamed;
    int pid_long;
    pcb_t *pcb_long;

    check("invalid: NULL entry_point rejected",
          process_create("bad", NULL, DEFAULT_STACK_SIZE, 1) == PROC_ERR_INVALID);
    check("invalid: zero stack_size rejected",
          process_create("bad", dummy_entry_a, 0, 1) == PROC_ERR_INVALID);
    check("invalid: undersized stack rejected",
          process_create("bad", dummy_entry_a, MIN_STACK_SIZE - 1, 1) == PROC_ERR_INVALID);
    check("invalid: nonexistent PID lookups return NULL",
          process_get(-1) == NULL && process_get(9999) == NULL);
    check("invalid: destroy nonexistent/negative PID fails",
          process_destroy(-1) == PROC_ERR_INVALID &&
          process_destroy(9999) == PROC_ERR_NOT_FOUND);

    pid_unnamed = process_create(NULL, dummy_entry_a, DEFAULT_STACK_SIZE, 1);
    check("invalid: NULL name falls back safely",
          pid_unnamed >= 1 &&
          process_get(pid_unnamed) != NULL &&
          strcmp(process_get(pid_unnamed)->name, "unnamed") == 0);

    pid_long = process_create("process_name_exceeding_thirty_two_characters_limit",
                              dummy_entry_a, DEFAULT_STACK_SIZE, 1);
    pcb_long = process_get(pid_long);
    check("invalid: overlong name truncated cleanly",
          pid_long >= 1 && pcb_long != NULL &&
          strlen(pcb_long->name) == PROCESS_NAME_MAX - 1);

    process_destroy(pid_unnamed);
    process_destroy(pid_long);
    check("invalid: heap unchanged after invalid/edge tests",
          memory_free_bytes() == before);
}

/* Test process state transitions and current process tracking */
static void test_state_transitions(void)
{
    uint32_t before = memory_free_bytes();
    int pid = process_create("state_test", dummy_entry_a, DEFAULT_STACK_SIZE, 2);
    pcb_t *pcb = process_get(pid);

    check("state: initial state is READY", pcb != NULL && pcb->state == PROC_READY);
    check("state: set_current switches state to RUNNING",
          process_set_current(pid) == PROC_OK &&
          process_current() == pcb &&
          pcb != NULL && pcb->state == PROC_RUNNING);
    check("state: transition to BLOCKED and back to READY",
          process_set_state(pid, PROC_BLOCKED) == PROC_OK &&
          pcb != NULL && pcb->state == PROC_BLOCKED &&
          process_set_state(pid, PROC_READY) == PROC_OK &&
          pcb->state == PROC_READY);
    check("state: transition to TERMINATED succeeds",
          process_set_state(pid, PROC_TERMINATED) == PROC_OK &&
          pcb != NULL && pcb->state == PROC_TERMINATED);
    check("state: invalid state PROC_UNUSED rejected",
          process_set_state(pid, PROC_UNUSED) == PROC_ERR_INVALID);

    process_destroy(pid);
    check("state: heap restored", memory_free_bytes() == before);
}

/* Test MAX_PROCESSES table capacity and slot reuse after destruction */
static void test_capacity_and_reuse(void)
{
    uint32_t before = memory_free_bytes();
    int pids[MAX_PROCESSES];
    int existing = (int)process_count();
    int to_create = MAX_PROCESSES - existing;
    int all_ok = 1;
    int extra_pid;
    int reuse_pid;

    for (int i = 0; i < to_create; i++) {
        pids[i] = process_create("fill", dummy_entry_a, MIN_STACK_SIZE, 1);
        if (pids[i] < 1) {
            all_ok = 0;
        }
    }

    check("capacity: table fills up to MAX_PROCESSES",
          all_ok && process_count() == MAX_PROCESSES);

    extra_pid = process_create("overflow", dummy_entry_a, MIN_STACK_SIZE, 1);
    check("capacity: creation beyond MAX_PROCESSES returns PROC_ERR_FULL",
          extra_pid == PROC_ERR_FULL);

    if (to_create > 0 && pids[0] >= 1) {
        process_destroy(pids[0]);
        pids[0] = -1;
        reuse_pid = process_create("reused", dummy_entry_b, MIN_STACK_SIZE, 1);
        check("capacity: freed PCB slot can be reused", reuse_pid >= 1);
        if (reuse_pid >= 1) {
            process_destroy(reuse_pid);
        }
    }

    for (int i = 0; i < to_create; i++) {
        if (pids[i] >= 1) {
            process_destroy(pids[i]);
        }
    }

    check("capacity: all slots and heap restored",
          (int)process_count() == existing && memory_free_bytes() == before);
}

/* Test kmalloc_owned stack + extra owned heap reclamation on process_destroy */
static void test_memory_reclaim(void)
{
    uint32_t before = memory_free_bytes();
    int pid = process_create("owned_mem", dummy_entry_a, DEFAULT_STACK_SIZE, 1);
    void *extra_buf = (pid >= 1) ? kmalloc_owned(512, pid) : NULL;

    check("reclaim: stack and owned heap block allocated",
          pid >= 1 && extra_buf != NULL && memory_free_bytes() < before);

    check("reclaim: process_destroy frees stack and owned blocks",
          process_destroy(pid) == PROC_OK && memory_free_bytes() == before);
}

/* Test out-of-memory rollback leaves no orphaned PCB or leaked heap */
static void test_oom_rollback(void)
{
    uint32_t before_bytes = memory_free_bytes();
    uint32_t before_count = process_count();
    int pid = process_create("too_big", dummy_entry_a, before_bytes + PAGE_SIZE, 1);

    check("oom: oversized stack allocation returns PROC_ERR_NOMEM",
          pid == PROC_ERR_NOMEM);
    check("oom: process count and free heap unchanged on failure",
          process_count() == before_count && memory_free_bytes() == before_bytes);
}

/* Test process_set_current() transitions previous RUNNING process to READY */
static void test_current_switching_transitions(void)
{
    uint32_t before = memory_free_bytes();
    int p1 = process_create("cur_one", dummy_entry_a, DEFAULT_STACK_SIZE, 1);
    int p2 = process_create("cur_two", dummy_entry_b, DEFAULT_STACK_SIZE, 1);
    pcb_t *pcb1 = process_get(p1);
    pcb_t *pcb2 = process_get(p2);

    check("current: set_current(p1) sets p1 RUNNING",
          process_set_current(p1) == PROC_OK &&
          pcb1 != NULL && pcb1->state == PROC_RUNNING &&
          process_current() == pcb1);

    check("current: set_current(p2) transitions p1 to READY and p2 to RUNNING",
          process_set_current(p2) == PROC_OK &&
          pcb1 != NULL && pcb1->state == PROC_READY &&
          pcb2 != NULL && pcb2->state == PROC_RUNNING &&
          process_current() == pcb2);

    process_set_state(p2, PROC_BLOCKED);
    check("current: switching from BLOCKED p2 preserves BLOCKED state",
          process_set_current(p1) == PROC_OK &&
          pcb2 != NULL && pcb2->state == PROC_BLOCKED &&
          pcb1 != NULL && pcb1->state == PROC_RUNNING);

    process_destroy(p1);
    process_destroy(p2);
    check("current: heap restored", memory_free_bytes() == before);
}

/* Test process_destroy() restores Null Process as current RUNNING when current dies */
static void test_destroy_current_restores_null(int null_already_existed)
{
    uint32_t before = memory_free_bytes();
    pcb_t *pcb0;
    int p1;
    int p2;
    pcb_t *pcb1;

    if (!null_already_existed) {
        process_create_null("null", dummy_entry_a, DEFAULT_STACK_SIZE);
        process_set_current(PID_NULL);
    }

    pcb0 = process_get(PID_NULL);
    p1 = process_create("fg_proc", dummy_entry_a, DEFAULT_STACK_SIZE, 1);
    p2 = process_create("bg_proc", dummy_entry_b, DEFAULT_STACK_SIZE, 1);
    pcb1 = process_get(p1);

    check("destroy_cur: switching to p1 moves PID 0 from RUNNING to READY",
          process_set_current(p1) == PROC_OK &&
          pcb0 != NULL && pcb0->state == PROC_READY &&
          pcb1 != NULL && pcb1->state == PROC_RUNNING);

    process_destroy(p2);
    check("destroy_cur: destroying non-current p2 leaves p1 RUNNING",
          process_current() == pcb1 && pcb1 != NULL && pcb1->state == PROC_RUNNING);

    check("destroy_cur: destroying current p1 restores PID 0 as current RUNNING",
          process_destroy(p1) == PROC_OK &&
          process_current() == pcb0 &&
          pcb0 != NULL && pcb0->state == PROC_RUNNING);

    if (!null_already_existed) {
        process_init();
        p1 = process_create("no_null_cur", dummy_entry_a, DEFAULT_STACK_SIZE, 1);
        process_set_current(p1);
        check("destroy_cur: without PID 0, destroying current clears current_pid",
              process_destroy(p1) == PROC_OK &&
              process_current() == NULL &&
              memory_free_bytes() == before);
    } else {
        check("destroy_cur: heap restored with live PID 0 preserved",
              memory_free_bytes() == before);
    }
}

/* Test process_init() safe reset from boot stack with active READY/RUNNING processes */
static void test_safe_reset(int null_already_existed)
{
    uint32_t before = memory_free_bytes();
    int p1;
    int p2;

    if (null_already_existed) {
        return;
    }

    p1 = process_create("reset_ready", dummy_entry_a, DEFAULT_STACK_SIZE, 1);
    p2 = process_create("reset_run",   dummy_entry_b, DEFAULT_STACK_SIZE, 1);
    process_set_current(p2);

    check("reset: active READY and RUNNING processes exist before process_init",
          p1 >= 1 && p2 >= 1 && process_count() == 2U && process_current() != NULL);

    process_init();
    check("reset: process_init reclaims non-executing stacks and resets current",
          process_count() == 0U && process_current() == NULL &&
          memory_free_bytes() == before);
}

/* Test invalid state transitions, bad enum/PID handling, and current_pid sync */
static void test_invalid_state_transitions(int null_already_existed)
{
    uint32_t before = memory_free_bytes();
    int pid = process_create("inv_state", dummy_entry_a, DEFAULT_STACK_SIZE, 1);
    pcb_t *pcb = process_get(pid);

    check("inv_state: set_state on invalid PID returns PROC_ERR_NOT_FOUND",
          process_set_state(-1, PROC_READY) == PROC_ERR_NOT_FOUND &&
          process_set_state(9999, PROC_READY) == PROC_ERR_NOT_FOUND);
    check("inv_state: out-of-range enum values rejected",
          process_set_state(pid, (process_state_t)-1) == PROC_ERR_INVALID &&
          process_set_state(pid, (process_state_t)99) == PROC_ERR_INVALID);
    check("inv_state: READY -> RUNNING and READY -> BLOCKED rejected",
          process_set_state(pid, PROC_RUNNING) == PROC_ERR_INVALID &&
          process_set_state(pid, PROC_BLOCKED) == PROC_ERR_INVALID &&
          pcb != NULL && pcb->state == PROC_READY);

    /* Move RUNNING -> BLOCKED via set_current then set_state; verify current sync */
    process_set_current(pid);
    check("inv_state: deactivating RUNNING clears or restores current_pid",
          process_set_state(pid, PROC_BLOCKED) == PROC_OK &&
          pcb != NULL && pcb->state == PROC_BLOCKED &&
          process_current() != pcb);
    check("inv_state: BLOCKED -> RUNNING via set_state rejected",
          process_set_state(pid, PROC_RUNNING) == PROC_ERR_INVALID &&
          pcb != NULL && pcb->state == PROC_BLOCKED);

    /* Move BLOCKED -> READY -> TERMINATED, then verify TERMINATED is terminal */
    check("inv_state: BLOCKED -> READY -> TERMINATED succeeds",
          process_set_state(pid, PROC_READY) == PROC_OK &&
          process_set_state(pid, PROC_TERMINATED) == PROC_OK);
    check("inv_state: transitions out of TERMINATED rejected",
          process_set_state(pid, PROC_READY) == PROC_ERR_INVALID &&
          process_set_state(pid, PROC_RUNNING) == PROC_ERR_INVALID &&
          process_set_state(pid, PROC_BLOCKED) == PROC_ERR_INVALID &&
          pcb != NULL && pcb->state == PROC_TERMINATED);

    if (null_already_existed) {
        check("inv_state: Null Process cannot transition to TERMINATED",
              process_set_state(PID_NULL, PROC_TERMINATED) == PROC_ERR_INVALID);
    } else {
        process_create_null("null", dummy_entry_a, DEFAULT_STACK_SIZE);
        check("inv_state: Null Process cannot transition to TERMINATED",
              process_set_state(PID_NULL, PROC_TERMINATED) == PROC_ERR_INVALID);
        process_init();
    }

    if (process_get(pid) != NULL) {
        process_destroy(pid);
    }
    check("inv_state: heap restored", memory_free_bytes() == before);
}

/* Test process_set_current() rejection of BLOCKED, TERMINATED, and invalid PIDs */
static void test_set_current_validation(void)
{
    uint32_t before = memory_free_bytes();
    int p_cur = process_create("cur_keep", dummy_entry_a, DEFAULT_STACK_SIZE, 1);
    int p_blk = process_create("cur_blk",  dummy_entry_b, DEFAULT_STACK_SIZE, 1);
    int p_trm = process_create("cur_trm",  dummy_entry_a, DEFAULT_STACK_SIZE, 1);
    pcb_t *pcb_cur = process_get(p_cur);

    check("set_cur: invalid PIDs return PROC_ERR_NOT_FOUND",
          process_set_current(-1) == PROC_ERR_NOT_FOUND &&
          process_set_current(9999) == PROC_ERR_NOT_FOUND);

    /* Put p_blk into BLOCKED (via RUNNING), p_trm into TERMINATED, p_cur into RUNNING */
    process_set_current(p_blk);
    process_set_state(p_blk, PROC_BLOCKED);
    process_set_state(p_trm, PROC_TERMINATED);
    process_set_current(p_cur);

    check("set_cur: idempotent call on already RUNNING process succeeds",
          process_set_current(p_cur) == PROC_OK &&
          process_current() == pcb_cur &&
          pcb_cur != NULL && pcb_cur->state == PROC_RUNNING);

    check("set_cur: BLOCKED process rejected without disturbing current",
          process_set_current(p_blk) == PROC_ERR_INVALID &&
          process_current() == pcb_cur &&
          pcb_cur != NULL && pcb_cur->state == PROC_RUNNING);

    check("set_cur: TERMINATED process rejected without disturbing current",
          process_set_current(p_trm) == PROC_ERR_INVALID &&
          process_current() == pcb_cur &&
          pcb_cur != NULL && pcb_cur->state == PROC_RUNNING);

    /* Verify destroy of current_pid succeeds while CPU executes on boot stack */
    check("set_cur: destroy(current_pid) succeeds on boot stack",
          process_destroy(p_cur) == PROC_OK && process_get(p_cur) == NULL);

    process_destroy(p_blk);
    process_destroy(p_trm);
    check("set_cur: heap restored", memory_free_bytes() == before);
}

/* Test process_terminate(): frees PCB + owned memory, rejects bad PIDs */
static void test_terminate(void)
{
    uint32_t before = memory_free_bytes();
    uint32_t count_before = process_count();
    int p1 = process_create("term_ready", dummy_entry_a, DEFAULT_STACK_SIZE, 1);
    int p2 = process_create("term_blk", dummy_entry_b, DEFAULT_STACK_SIZE, 1);
    void *extra = (p1 >= 1) ? kmalloc_owned(512, p1) : NULL;

    check("terminate: READY process with extra owned block allocated",
          p1 >= 1 && p2 >= 1 && extra != NULL && memory_free_bytes() < before);

    check("terminate: READY process terminated, PCB gone",
          process_terminate(p1) == PROC_OK && process_get(p1) == NULL);

    process_set_current(p2);
    process_block(p2);
    check("terminate: BLOCKED process terminated, PCB gone",
          process_get_state(p2) == PROC_BLOCKED &&
          process_terminate(p2) == PROC_OK && process_get(p2) == NULL);

    check("terminate: heap and process count restored",
          memory_free_bytes() == before && process_count() == count_before);

    check("terminate: PID 0 protected",
          process_terminate(PID_NULL) == PROC_ERR_PROTECTED);
    check("terminate: negative PID invalid",
          process_terminate(-1) == PROC_ERR_INVALID);
    check("terminate: unknown PID not found",
          process_terminate(9999) == PROC_ERR_NOT_FOUND);
    check("terminate: second terminate returns NOT_FOUND",
          process_terminate(p1) == PROC_ERR_NOT_FOUND);
}

/* Terminating the current process must hand the CPU back to PID 0 */
static void test_terminate_current(int null_already_existed)
{
    uint32_t before = memory_free_bytes();
    pcb_t *pcb0;
    int p;

    if (!null_already_existed) {
        process_create_null("null", dummy_entry_a, DEFAULT_STACK_SIZE);
        process_set_current(PID_NULL);
    }

    pcb0 = process_get(PID_NULL);
    p = process_create("term_cur", dummy_entry_a, DEFAULT_STACK_SIZE, 1);
    process_set_current(p);

    check("terminate_cur: current terminated, PID 0 becomes RUNNING",
          process_terminate(p) == PROC_OK &&
          process_get(p) == NULL &&
          process_current() == pcb0 &&
          pcb0 != NULL && pcb0->state == PROC_RUNNING);

    if (!null_already_existed) {
        process_init();
    }

    check("terminate_cur: heap restored", memory_free_bytes() == before);
}

static void test_reap_and_getters(void)
{
    uint32_t before = memory_free_bytes();
    uint32_t ready_before = process_count_by_state(PROC_READY);
    uint32_t term_before = process_count_by_state(PROC_TERMINATED);
    uint32_t prio = 0;
    int p1 = process_create("get_one", dummy_entry_a, DEFAULT_STACK_SIZE, 7);
    int p2 = process_create("get_two", dummy_entry_b, DEFAULT_STACK_SIZE, 3);
    int p3 = process_create("get_three", dummy_entry_a, DEFAULT_STACK_SIZE, 1);

    check("getters: state, name and priority returned correctly",
          process_get_state(p1) == PROC_READY &&
          strcmp(process_get_name(p1), "get_one") == 0 &&
          process_get_priority(p1, &prio) == PROC_OK && prio == 7U);
    check("getters: invalid PID handled",
          process_get_state(9999) == PROC_ERR_NOT_FOUND &&
          process_get_name(9999) == NULL &&
          process_get_priority(9999, &prio) == PROC_ERR_NOT_FOUND &&
          process_get_priority(p1, NULL) == PROC_ERR_INVALID);
    check("getters: count_by_state counts the new READY processes",
          process_count_by_state(PROC_READY) == ready_before + 3U);

    process_set_current(p3);
    check("getters: current PID reported",
          process_get_current_pid() == p3);
    process_block(p3);
    check("block: RUNNING -> BLOCKED and current cleared",
          process_get_state(p3) == PROC_BLOCKED &&
          process_get_current_pid() != p3);
    check("unblock: BLOCKED -> READY, READY cannot be unblocked",
          process_unblock(p3) == PROC_OK &&
          process_get_state(p3) == PROC_READY &&
          process_unblock(p3) == PROC_ERR_INVALID);

    process_set_state(p1, PROC_TERMINATED);
    process_set_state(p2, PROC_TERMINATED);
    check("reap: two TERMINATED zombies counted",
          process_count_by_state(PROC_TERMINATED) == term_before + 2U);
    check("reap: reap_terminated frees them",
          process_reap_terminated() == (int)(term_before + 2U) &&
          process_get(p1) == NULL && process_get(p2) == NULL);

    process_destroy(p3);
    check("reap: heap restored", memory_free_bytes() == before);
}

void process_run_tests(void)
{
    int null_existed = (process_get(PID_NULL) != NULL);
    uint32_t before_bytes = memory_free_bytes();
    uint32_t before_count = process_count();

    passed = 0;
    failed = 0;

    serial_puts("\n--- PCB & Process Management tests ---\n");

    test_null_process(null_existed);
    test_create_and_pids();
    test_stack_and_context();
    test_invalid_inputs();
    test_state_transitions();
    test_invalid_state_transitions(null_existed);
    test_set_current_validation();
    test_current_switching_transitions();
    test_destroy_current_restores_null(null_existed);
    test_safe_reset(null_existed);
    test_capacity_and_reuse();
    test_memory_reclaim();
    test_oom_rollback();
    test_terminate();
    test_terminate_current(null_existed);
    test_reap_and_getters();

    check("cleanup: process count and heap restored",
          process_count() == before_count && memory_free_bytes() == before_bytes);

    serial_puts("Passed: ");
    print_uint((uint32_t)passed);
    serial_puts("  Failed: ");
    print_uint((uint32_t)failed);
    serial_puts("\n--------------------------------------\n\n");
}
