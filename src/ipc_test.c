#include "ipc_test.h"
#include "ipc.h"
#include "process.h"
#include "scheduler.h"
#include "memory.h"
#include "serial.h"

static int passed = 0;
static int failed = 0;

/* Results recorded by the test processes. */
static volatile int      consumer_pid = -1;
static volatile int      producer_pid = -1;
static volatile uint32_t received_msg = 0;
static volatile int      received_from = -1;
static volatile int      receive_rc = -99;
static volatile int      consumer_was_blocked = 0;
static volatile int      send_rc = -99;

static void print_uint(uint32_t value)
{
    if (value >= 10) {
        print_uint(value / 10);
    }
    serial_putc('0' + (value % 10));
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

static void dummy_process(void)
{
    for (;;) {
        __asm__ volatile ("hlt");
    }
}

/* Consumer: runs first, finds no message, blocks until producer sends. */
static void consumer_process(void)
{
    uint32_t msg = 0;
    int from = -1;

    receive_rc = ipc_receive(&msg, &from);
    received_msg = msg;
    received_from = from;
}

/* Producer: sees the consumer BLOCKED, then sends it a message. */
static void producer_process(void)
{
    consumer_was_blocked =
        (process_get_state(consumer_pid) == PROC_BLOCKED);

    send_rc = ipc_send(consumer_pid, 42U);
}

/* Basic checks that need no context switch. */
static void test_ipc_basic(void)
{
    uint32_t msg = 0;
    int from = -1;

    check("Send to a missing PID fails",
          ipc_send(9999, 1U) == IPC_ERR_NOT_FOUND);

    check("Null process non-blocking receive on empty mailbox",
          ipc_try_receive(&msg, &from) == IPC_ERR_EMPTY);

    check("Null process is never blocked by receive",
          ipc_receive(&msg, &from) == IPC_ERR_EMPTY &&
          process_get_current_pid() == PID_NULL);

    int p = process_create("IPC_Box", dummy_process, DEFAULT_STACK_SIZE, 1);
    check("Mailbox test process is created", p > 0);

    if (p > 0) {
        check("New process has an empty mailbox",
              ipc_has_message(p) == 0);

        check("Send to a READY process succeeds",
              ipc_send(p, 7U) == IPC_OK &&
              ipc_has_message(p) == 1);

        check("Second send to a full mailbox fails",
              ipc_send(p, 8U) == IPC_ERR_FULL);

        pcb_t *pcb = process_get(p);
        check("Message value and sender are stored",
              pcb != NULL && pcb->msg == 7U &&
              pcb->msg_sender == PID_NULL);

        process_destroy(p);
    }

    /* Null process receiving a message sent to itself. */
    check("Process can receive a message sent to itself",
          ipc_send(PID_NULL, 99U) == IPC_OK &&
          ipc_try_receive(&msg, &from) == IPC_OK &&
          msg == 99U && from == PID_NULL &&
          ipc_has_message(PID_NULL) == 0);
}

/* Blocking receive: consumer blocks, producer wakes it up. */
static void test_ipc_blocking(void)
{
    scheduler_init();
    process_set_current(PID_NULL);
    uint32_t free_before = memory_free_bytes();

    received_msg = 0;
    received_from = -1;
    receive_rc = -99;
    consumer_was_blocked = 0;
    send_rc = -99;

    consumer_pid = process_create("IPC_Consumer", consumer_process,
                                  DEFAULT_STACK_SIZE, 1);
    producer_pid = process_create("IPC_Producer", producer_process,
                                  DEFAULT_STACK_SIZE, 1);

    check("Producer and consumer are created",
          consumer_pid > 0 && producer_pid > 0);

    if (consumer_pid > 0 && producer_pid > 0) {
        scheduler_enqueue(consumer_pid);
        scheduler_enqueue(producer_pid);

        /* Run both processes until they finish. */
        yield();

        check("Receiver is BLOCKED while its mailbox is empty",
              consumer_was_blocked);

        check("Send wakes the blocked receiver",
              send_rc == IPC_OK);

        check("Receiver gets the correct message and sender",
              receive_rc == IPC_OK &&
              received_msg == 42U &&
              received_from == producer_pid);

        check("IPC processes finish and free their memory",
              process_get(consumer_pid) == NULL &&
              process_get(producer_pid) == NULL &&
              memory_free_bytes() == free_before);
    }

    scheduler_init();
    process_set_current(PID_NULL);

    if (consumer_pid > 0 && process_get(consumer_pid) != NULL) {
        process_destroy(consumer_pid);
    }

    if (producer_pid > 0 && process_get(producer_pid) != NULL) {
        process_destroy(producer_pid);
    }
}

void ipc_run_tests(void)
{
    passed = 0;
    failed = 0;

    serial_puts("\n========== IPC TESTS ==========\n");

    test_ipc_basic();
    test_ipc_blocking();

    serial_puts("\n========== IPC TEST SUMMARY ==========\n");
    serial_puts("Passed: ");
    print_uint((uint32_t)passed);
    serial_puts("\nFailed: ");
    print_uint((uint32_t)failed);
    serial_puts("\n");
}
