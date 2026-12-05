#include "scheduler_test.h"
#include "scheduler.h"
#include "process.h"
#include "serial.h"

static int passed = 0;
static int failed = 0;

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

/* Test Aging mechanism. */
static void test_aging(void)
{
    scheduler_init();

    scheduler_set_time_quantum(100);

    int p1 = process_create("Aging_P1", dummy_process,
                            DEFAULT_STACK_SIZE, 1);

    int p2 = process_create("Aging_P2", dummy_process,
                            DEFAULT_STACK_SIZE, 1);

    check("Aging test processes are created",
          p1 > 0 && p2 > 0);

    if (p1 > 0 && p2 > 0) {

        scheduler_enqueue(p1);
        scheduler_enqueue(p2);

        int ticks_correct = 1;

        for (uint32_t i = 0; i < SCHEDULER_AGING_LIMIT; i++) {
            if (scheduler_tick() != SCHEDULER_NO_SWITCH) {
                ticks_correct = 0;
            }
        }

        check("Aging ticks do not trigger premature switching",
              ticks_correct);

        check("Aging promotes a long-waiting process",
              scheduler_dequeue() == p2);
    }

    scheduler_init();

    if (p1 > 0) {
        process_destroy(p1);
    }

    if (p2 > 0) {
        process_destroy(p2);
    }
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
    test_timer_tick();
    test_aging();

    scheduler_init();
    process_set_current(PID_NULL);

    serial_puts("\n========== SCHEDULER TEST SUMMARY ==========\n");

    serial_puts("Passed: ");
    print_uint(passed);

    serial_puts("\nFailed: ");
    print_uint(failed);


}