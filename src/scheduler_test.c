#include "scheduler_test.h"
#include "scheduler.h"
#include "process.h"
#include "memory.h"
#include "serial.h"

static int passed = 0;
static int failed = 0;
static volatile uint32_t yield_worker_a_runs = 0;
static volatile uint32_t yield_worker_b_runs = 0;
static volatile uint32_t yield_worker_errors = 0;

/* Print an unsigned integer. */
static void print_uint(uint32_t value)
{
    char buffer[12];
    int i = 0;

    if (value == 0) {
        serial_puts("0");
        return;
    }

    while (value > 0) {
        buffer[i++] = '0' + (value % 10);
        value /= 10;
    }

    while (i > 0) {
        i--;
        serial_putc(buffer[i]);
    }
}

/* Record a test result. */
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

/* Dummy process entry point. */
static void dummy_process(void)
{
    while (1) {
        __asm__ volatile ("hlt");
    }
}

static void yield_worker_a(void)
{
    serial_puts("[switch test] process A\n");
    yield_worker_a_runs++;
    if (yield() != SCHEDULER_OK) {
        yield_worker_errors++;
    }
    serial_puts("[switch test] process A resumed\n");
    yield_worker_a_runs++;
}

static void yield_worker_b(void)
{
    serial_puts("[switch test] process B\n");
    yield_worker_b_runs++;
    if (yield() != SCHEDULER_OK) {
        yield_worker_errors++;
    }
    serial_puts("[switch test] process B resumed\n");
    yield_worker_b_runs++;
}

/* Test initialization and time quantum. */
static void test_initialization(void)
{
    scheduler_init();

    check("Scheduler queue initializes empty",
          scheduler_ready_count() == 0);

    check("Default time quantum is correct",
          scheduler_get_time_quantum() == SCHEDULER_DEFAULT_QUANTUM);

    check("Custom time quantum can be set",
          scheduler_set_time_quantum(3) == SCHEDULER_OK &&
          scheduler_get_time_quantum() == 3);

    check("Zero time quantum is rejected",
          scheduler_set_time_quantum(0) == SCHEDULER_ERR &&
          scheduler_get_time_quantum() == 3);

    scheduler_init();
}

/* Test enqueue and dequeue operations. */
static void test_ready_queue(void)
{
    scheduler_init();

    int p1 = process_create("Queue_P1", dummy_process,
                            DEFAULT_STACK_SIZE, 1);

    int p2 = process_create("Queue_P2", dummy_process,
                            DEFAULT_STACK_SIZE, 1);

    check("Two test processes are created",
          p1 > 0 && p2 > 0);

    if (p1 > 0 && p2 > 0) {

        check("READY process can be enqueued",
              scheduler_enqueue(p1) == SCHEDULER_OK);

        check("Duplicate process cannot be enqueued",
              scheduler_enqueue(p1) == SCHEDULER_ERR);

        check("Second READY process can be enqueued",
              scheduler_enqueue(p2) == SCHEDULER_OK);

        check("Null process cannot be enqueued",
              scheduler_enqueue(PID_NULL) == SCHEDULER_ERR);

        check("Invalid PID cannot be enqueued",
              scheduler_enqueue(-1) == SCHEDULER_ERR);

        check("Ready queue count is correct",
              scheduler_ready_count() == 2);

        check("Queue follows FIFO order",
              scheduler_dequeue() == p1 &&
              scheduler_dequeue() == p2);

        check("Empty queue returns -1",
              scheduler_dequeue() == -1);
    }

    scheduler_init();

    if (p1 > 0) {
        process_destroy(p1);
    }

    if (p2 > 0) {
        process_destroy(p2);
    }
}

/* Test Round Robin process selection. */
static void test_round_robin(void)
{
    scheduler_init();

    int p1 = process_create("RR_P1", dummy_process,
                            DEFAULT_STACK_SIZE, 1);

    int p2 = process_create("RR_P2", dummy_process,
                            DEFAULT_STACK_SIZE, 1);

    check("Round Robin test processes are created",
          p1 > 0 && p2 > 0);

    if (p1 > 0 && p2 > 0) {

        process_set_current(p1);

        scheduler_enqueue(p2);

        int selected = scheduler_select_next();

        check("Scheduler selects the next READY process",
              selected == p2 &&
              process_get_current_pid() == p2);

        selected = scheduler_select_next();

        check("Round Robin returns to the previous process",
              selected == p1 &&
              process_get_current_pid() == p1);

    } else {
        check("Round Robin selection test skipped", 0);
    }

    process_set_current(PID_NULL);
    scheduler_init();

    if (p1 > 0) {
        process_destroy(p1);
    }

    if (p2 > 0) {
        process_destroy(p2);
    }
}

/* Exercise initial and saved-stack context switches cooperatively. */
static void test_cooperative_yield(void)
{
    scheduler_init();
    process_set_current(PID_NULL);
    uint32_t free_before = memory_free_bytes();

    int p1 = process_create("Yield_P1", yield_worker_a,
                            DEFAULT_STACK_SIZE, 1);
    int p2 = process_create("Yield_P2", yield_worker_b,
                            DEFAULT_STACK_SIZE, 1);

    check("Yield test processes are created",
          p1 > 0 && p2 > 0);

    if (p1 > 0 && p2 > 0) {
        yield_worker_a_runs = 0;
        yield_worker_b_runs = 0;
        yield_worker_errors = 0;
        int setup_ok = scheduler_enqueue(p1) == SCHEDULER_OK &&
                       scheduler_enqueue(p2) == SCHEDULER_OK;

        check("Yield test process setup succeeds", setup_ok);

        if (setup_ok) {
            int rc = yield();

            check("Cooperative processes yield and resume in turn",
                  rc == SCHEDULER_OK &&
                  process_get_current_pid() == PID_NULL &&
                  yield_worker_a_runs == 2 &&
                  yield_worker_b_runs == 2 &&
                  yield_worker_errors == 0);

            check("Finished processes are reaped after switching stacks",
                  process_get(p1) == NULL && process_get(p2) == NULL);

            check("Finished processes return their memory",
                  memory_free_bytes() == free_before);
        }
    }

    scheduler_init();
    process_set_current(PID_NULL);

    if (p1 > 0 && process_get(p1) != NULL) {
        process_destroy(p1);
    }

    if (p2 > 0 && process_get(p2) != NULL) {
        process_destroy(p2);
    }

    check("Yield test cleanup restores the heap",
          memory_free_bytes() == free_before);
}

/* Test timer tick and time quantum. */
static void test_timer_tick(void)
{
    scheduler_init();

    scheduler_set_time_quantum(2);

    int p1 = process_create("Tick_P1", dummy_process,
                            DEFAULT_STACK_SIZE, 1);

    check("Timer test process is created", p1 > 0);

    if (p1 > 0) {

        scheduler_enqueue(p1);

        check("First tick does not switch process",
              scheduler_tick() == SCHEDULER_NO_SWITCH);

        check("Second tick triggers process selection",
              scheduler_tick() == p1 &&
              process_get_current_pid() == p1);

    }

    process_set_current(PID_NULL);
    scheduler_init();

    if (p1 > 0) {
        process_destroy(p1);
    }
}

/* Test priority selection: higher priority first, FIFO among equals. */
static void test_priority(void)
{
    scheduler_init();

    int low  = process_create("Prio_Low",  dummy_process, DEFAULT_STACK_SIZE, 1);
    int high = process_create("Prio_High", dummy_process, DEFAULT_STACK_SIZE, 5);
    int mid1 = process_create("Prio_Mid1", dummy_process, DEFAULT_STACK_SIZE, 3);
    int mid2 = process_create("Prio_Mid2", dummy_process, DEFAULT_STACK_SIZE, 3);

    check("Priority test processes are created",
          low > 0 && high > 0 && mid1 > 0 && mid2 > 0);

    if (low > 0 && high > 0 && mid1 > 0 && mid2 > 0) {
        scheduler_enqueue(low);
        scheduler_enqueue(high);
        scheduler_enqueue(mid1);
        scheduler_enqueue(mid2);

        check("Highest priority process is dequeued first",
              scheduler_dequeue() == high);

        check("Equal priorities are dequeued in FIFO order",
              scheduler_dequeue() == mid1 &&
              scheduler_dequeue() == mid2);

        check("Lowest priority process is dequeued last",
              scheduler_dequeue() == low &&
              scheduler_dequeue() == -1);
    }

    scheduler_init();

    if (low > 0)  process_destroy(low);
    if (high > 0) process_destroy(high);
    if (mid1 > 0) process_destroy(mid1);
    if (mid2 > 0) process_destroy(mid2);
}

/* Test Aging: a waiting low-priority process is not starved. */
static void test_aging(void)
{
    scheduler_init();

    int low  = process_create("Aging_Low",  dummy_process, DEFAULT_STACK_SIZE, 1);
    int high = process_create("Aging_High", dummy_process, DEFAULT_STACK_SIZE, 3);

    check("Aging test processes are created", low > 0 && high > 0);

    if (low > 0 && high > 0) {
        process_set_current(high);
        scheduler_enqueue(low);

        check("Waiting process starts with its base priority",
              scheduler_effective_priority(low) == 1);

        /* Round 1: without aging the high-priority process keeps the CPU. */
        int first = scheduler_select_next();

        check("High priority process wins before aging",
              first == high);

        int rounds = 1;
        int low_ran = 0;
        int boost_seen = 0;

        while (rounds < 20) {
            rounds++;
            if (scheduler_select_next() == low) {
                low_ran = 1;
                break;
            }
            if (rounds == (int)SCHEDULER_AGING_LIMIT &&
                scheduler_effective_priority(low) == 2) {
                boost_seen = 1;
            }
        }

        check("Effective priority grows by 1 every AGING_LIMIT rounds",
              boost_seen);

        check("Aging lets the low priority process run",
              low_ran && rounds == (int)(2 * SCHEDULER_AGING_LIMIT));

        check("High priority process waits in the queue meanwhile",
              process_get_state(high) == PROC_READY &&
              scheduler_ready_count() == 1);
    }

    process_set_current(PID_NULL);
    scheduler_init();

    if (low > 0)  process_destroy(low);
    if (high > 0) process_destroy(high);
}

/* Test that scheduler_run_tick() switches only after the quantum. */
static volatile uint32_t quantum_trace[16];
static volatile uint32_t quantum_trace_len = 0;

static void quantum_worker(uint32_t id)
{
    for (int i = 0; i < 4; i++) {
        if (quantum_trace_len < 16) {
            quantum_trace[quantum_trace_len++] = id;
        }
        scheduler_run_tick();
    }
}

static void quantum_worker_a(void) { quantum_worker(1); }
static void quantum_worker_b(void) { quantum_worker(2); }

static void test_time_quantum_switch(void)
{
    scheduler_init();
    process_set_current(PID_NULL);
    uint32_t free_before = memory_free_bytes();

    quantum_trace_len = 0;
    scheduler_set_time_quantum(2);

    int a = process_create("Quantum_A", quantum_worker_a, DEFAULT_STACK_SIZE, 1);
    int b = process_create("Quantum_B", quantum_worker_b, DEFAULT_STACK_SIZE, 1);

    check("Quantum test processes are created", a > 0 && b > 0);

    if (a > 0 && b > 0) {
        scheduler_enqueue(a);
        scheduler_enqueue(b);
        yield();

        /* quantum 2 -> A A B B A A B B */
        int pattern_ok = (quantum_trace_len == 8);
        const uint32_t expected[8] = { 1, 1, 2, 2, 1, 1, 2, 2 };

        for (uint32_t i = 0; pattern_ok && i < 8; i++) {
            if (quantum_trace[i] != expected[i]) {
                pattern_ok = 0;
            }
        }

        check("Configurable quantum: each process runs 2 ticks per turn",
              pattern_ok);

        check("Quantum test processes finish and free memory",
              process_get(a) == NULL && process_get(b) == NULL &&
              memory_free_bytes() == free_before);
    }

    scheduler_init();
    process_set_current(PID_NULL);

    if (a > 0 && process_get(a) != NULL) process_destroy(a);
    if (b > 0 && process_get(b) != NULL) process_destroy(b);
}

/* Run all scheduler tests. */
void scheduler_run_tests(void)
{
    passed = 0;
    failed = 0;

    serial_puts("\n========== CPU SCHEDULER TESTS ==========\n");

    test_initialization();
    test_ready_queue();
    test_round_robin();
    test_cooperative_yield();
    test_timer_tick();
    test_priority();
    test_aging();
    test_time_quantum_switch();

    scheduler_init();
    process_set_current(PID_NULL);

    serial_puts("\n========== SCHEDULER TEST SUMMARY ==========\n");

    serial_puts("Passed: ");
    print_uint(passed);

    serial_puts("\nFailed: ");
    print_uint(failed);
    serial_puts("\n");
}