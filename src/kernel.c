/* kernel.c - Main kernel: boot, memory setup, tests, demo and null process */
#include "types.h"
#include "serial.h"
#include "string.h"
#include "memory.h"
#include "memory_test.h"
#include "process.h"
#include "process_test.h"
#include "scheduler.h"
#include "scheduler_test.h"
#include "ipc.h"
#include "ipc_test.h"

extern uint32_t __kernel_end;
extern uint32_t multiboot_magic;
extern uint32_t multiboot_info_ptr;

#define MAX_INPUT 128
#define DEMO_STEPS 4
#define DEMO_MESSAGES 3

typedef struct {
    uint32_t flags;
    uint32_t mem_lower;
    uint32_t mem_upper;
    uint32_t boot_device;
    uint32_t cmdline;
    uint32_t mods_count;
    uint32_t mods_addr;
    uint32_t syms[4];
    uint32_t mmap_length;
    uint32_t mmap_addr;
} multiboot_info_t;

typedef struct {
    uint32_t size;
    uint32_t addr_low;
    uint32_t addr_high;
    uint32_t len_low;
    uint32_t len_high;
    uint32_t type;
} __attribute__((packed)) multiboot_mmap_entry_t;

static void halt_forever(void)
{
    for (;;) {
        __asm__ volatile ("hlt");
    }
}

void print_number(uint32_t num)
{
    if (num >= 10) {
        print_number(num / 10);
    }
    serial_putc('0' + (num % 10));
}

void print_hex(uint32_t num)
{
    const char *digits = "0123456789ABCDEF";

    serial_puts("0x");
    for (int i = 28; i >= 0; i -= 4) {
        serial_putc(digits[(num >> i) & 0xF]);
    }
}

void print_memory_map(multiboot_info_t *mbi)
{
    uint32_t current = mbi->mmap_addr;
    uint32_t end     = mbi->mmap_addr + mbi->mmap_length;
    uint32_t index   = 0;

    while (current < end) {
        if (end - current < 4) {
            serial_puts("Invalid memory map entry!\n");
            return;
        }

        multiboot_mmap_entry_t *entry = (multiboot_mmap_entry_t *)current;

        serial_puts("Entry ");
        print_number(index);
        serial_puts(": type=");
        print_number(entry->type);
        serial_puts(" addr=");
        print_hex(entry->addr_low);
        serial_puts(" len=");
        print_hex(entry->len_low);
        serial_puts(entry->type == 1 ? "  [USABLE]\n" : "  [RESERVED]\n");

        current += entry->size + 4;
        index++;
    }
}

/* ======================= Demo processes ======================= */

/* A worker prints one line per tick; scheduler_run_tick() switches it out
   when its time quantum is used up. Returning ends the process. */
static void run_worker(const char *name)
{
    for (uint32_t step = 1; step <= DEMO_STEPS; step++) {
        serial_puts("  [");
        serial_puts(name);
        serial_puts("] step ");
        print_number(step);
        serial_puts("/");
        print_number(DEMO_STEPS);
        serial_puts("\n");

        scheduler_run_tick();
    }

    serial_puts("  [");
    serial_puts(name);
    serial_puts("] finished -> TERMINATED\n");
}

static void worker_high(void) { run_worker("high prio=3"); }
static void worker_mid(void)  { run_worker("mid  prio=2"); }
static void worker_low(void)  { run_worker("low  prio=1"); }

static int consumer_pid = -1;

/* Consumer blocks in ipc_receive() until the producer sends. */
static void ipc_consumer(void)
{
    for (int i = 0; i < DEMO_MESSAGES; i++) {
        uint32_t msg = 0;
        int from = -1;

        serial_puts("  [consumer] waiting for a message (BLOCKED)\n");

        if (ipc_receive(&msg, &from) != IPC_OK) {
            serial_puts("  [consumer] receive failed\n");
            return;
        }

        serial_puts("  [consumer] got message ");
        print_number(msg);
        serial_puts(" from PID ");
        print_number((uint32_t)from);
        serial_puts("\n");
    }

    serial_puts("  [consumer] finished -> TERMINATED\n");
}

/* Producer sends DEMO_MESSAGES values, yielding after each one. */
static void ipc_producer(void)
{
    for (uint32_t i = 1; i <= DEMO_MESSAGES; i++) {
        uint32_t value = i * 100;

        while (ipc_send(consumer_pid, value) == IPC_ERR_FULL) {
            yield();                    /* mailbox full: let consumer read */
        }

        serial_puts("  [producer] sent ");
        print_number(value);
        serial_puts("\n");
        yield();
    }

    serial_puts("  [producer] finished -> TERMINATED\n");
}

static int start_process(const char *name, void (*entry)(void),
                         uint32_t priority)
{
    int pid = process_create(name, entry, DEFAULT_STACK_SIZE, priority);

    if (pid < 0) {
        serial_puts("Failed to create process: ");
        serial_puts(name);
        serial_puts("\n");
        return pid;
    }

    if (scheduler_enqueue(pid) != SCHEDULER_OK) {
        process_destroy(pid);
        serial_puts("Failed to queue process: ");
        serial_puts(name);
        serial_puts("\n");
        return -1;
    }

    return pid;
}

/* Create the demo processes; they run when the null process yields. */
static void start_demo(void)
{
    serial_puts("\n--- Demo: priority scheduling, aging, quantum = ");
    print_number(scheduler_get_time_quantum());
    serial_puts(" ---\n");

    start_process("worker-low",  worker_low,  1);
    start_process("worker-mid",  worker_mid,  2);
    start_process("worker-high", worker_high, 3);

    consumer_pid = start_process("ipc-consumer", ipc_consumer, 2);
    start_process("ipc-producer", ipc_producer, 2);

    process_dump();
    serial_puts("--- Running demo processes ---\n");
}

/* ======================= Null process shell ======================= */

static int starts_with(const char *s, const char *prefix)
{
    while (*prefix != '\0') {
        if (*s++ != *prefix++) {
            return 0;
        }
    }
    return 1;
}

static int parse_uint(const char *s, uint32_t *out)
{
    uint32_t value = 0;

    if (*s < '0' || *s > '9') {
        return 0;
    }

    while (*s >= '0' && *s <= '9') {
        value = value * 10 + (uint32_t)(*s - '0');
        s++;
    }

    *out = value;
    return *s == '\0';
}

static void run_command(const char *cmd)
{
    if (strcmp(cmd, "help") == 0) {
        serial_puts("Commands:\n");
        serial_puts("  ps         - show the process table\n");
        serial_puts("  mem        - show free heap memory\n");
        serial_puts("  sched      - show quantum and ready queue\n");
        serial_puts("  quantum N  - set the time quantum to N ticks\n");
        serial_puts("  demo       - run the scheduling + IPC demo again\n");
    } else if (strcmp(cmd, "ps") == 0) {
        process_dump();
    } else if (strcmp(cmd, "mem") == 0) {
        serial_puts("Free heap: ");
        print_number(memory_free_bytes());
        serial_puts(" bytes\n");
    } else if (strcmp(cmd, "sched") == 0) {
        scheduler_dump();
    } else if (starts_with(cmd, "quantum ")) {
        uint32_t q = 0;

        if (parse_uint(cmd + 8, &q) &&
            scheduler_set_time_quantum(q) == SCHEDULER_OK) {
            serial_puts("Time quantum set to ");
            print_number(q);
            serial_puts(" ticks\n");
        } else {
            serial_puts("Usage: quantum N   (N >= 1)\n");
        }
    } else if (strcmp(cmd, "demo") == 0) {
        start_demo();
    } else {
        serial_puts("You typed: ");
        serial_puts(cmd);
        serial_puts("\n");
    }
}

/* Null process (PID 0): runs whenever no other process is READY. */
static void null_process(void)
{
    char input[MAX_INPUT];
    int pos;

    for (;;) {
        /* Let every READY process run; we come back when the queue is empty. */
        if (yield() != SCHEDULER_OK) {
            serial_puts("Null process yield failed.\n");
            halt_forever();
        }

        serial_puts("kacchiOS> ");
        pos = 0;

        for (;;) {
            char c = serial_getc();

            if (c == '\r' || c == '\n') {
                input[pos] = '\0';
                serial_puts("\n");
                break;
            } else if ((c == '\b' || c == 0x7F) && pos > 0) {
                pos--;
                serial_puts("\b \b");
            } else if (c >= 32 && c < 127 && pos < MAX_INPUT - 1) {
                input[pos++] = c;
                serial_putc(c);
            }
        }

        if (pos > 0) {
            run_command(input);
        }
    }
}

/* ======================= Kernel setup ======================= */

static void run_memory_smoke_tests(uint32_t heap_end)
{
    void *test_block;
    void *test_block2;
    uint32_t count = 0;

    test_block = kmalloc(100);
    serial_puts(test_block != NULL ? "kmalloc test: SUCCESS\n"
                                   : "kmalloc test: FAILED\n");

    serial_puts(allocate_stack(4096) != NULL ? "Stack allocation test: SUCCESS\n"
                                             : "Stack allocation test: FAILED\n");

    serial_puts(kmalloc(0) == NULL ? "Zero-size allocation test: SUCCESS\n"
                                   : "Zero-size allocation test: FAILED\n");

    test_block2 = kmalloc(200);
    serial_puts(test_block2 != NULL && test_block2 != test_block
                    ? "Repeated allocation test: SUCCESS\n"
                    : "Repeated allocation test: FAILED\n");

    while (kmalloc(1024 * 1024) != NULL) {
        count++;
    }

    serial_puts("Large allocations completed: ");
    print_number(count);
    serial_puts("\nMemory exhaustion test: SUCCESS\n");

    /* Restore a clean heap after the smoke/exhaustion tests. */
    memory_init((uint32_t)&__kernel_end, heap_end);
    serial_puts("Heap restored after memory smoke tests.\n");
}

/* Find the usable RAM region that contains the kernel and build the heap
   there. Returns 1 on success. */
static int setup_heap(multiboot_info_t *mbi)
{
    uint32_t current = mbi->mmap_addr;
    uint32_t map_end = mbi->mmap_addr + mbi->mmap_length;
    uint32_t kernel_end = (uint32_t)&__kernel_end;

    while (current < map_end) {
        multiboot_mmap_entry_t *entry = (multiboot_mmap_entry_t *)current;

        if (entry->size < 20 || entry->size > map_end - current - 4) {
            serial_puts("Invalid memory map entry!\n");
            return 0;
        }

        if (entry->type == 1 && entry->addr_high == 0 && entry->len_high == 0) {
            uint32_t region_start = entry->addr_low;
            uint32_t region_end   = region_start + entry->len_low;

            if (region_start <= kernel_end && kernel_end < region_end) {
                serial_puts("Suitable memory region found!\n");
                print_hex(region_start);
                serial_puts(" to ");
                print_hex(region_end);
                serial_puts("\n");

                memory_init(kernel_end, region_end);
                serial_puts("Memory allocator initialized!\n");

                memory_run_tests(kernel_end, region_end);
                run_memory_smoke_tests(region_end);
                return 1;
            }
        }

        current += entry->size + 4;
    }

    serial_puts("No usable memory region contains the kernel!\n");
    return 0;
}

void kmain(void)
{
    multiboot_info_t *mbi;

    serial_init();

    if (multiboot_magic != 0x2BADB002) {
        serial_puts("Invalid Multiboot magic!\n");
        halt_forever();
    }

    mbi = (multiboot_info_t *)multiboot_info_ptr;

    serial_puts("Multiboot information received!\n");
    serial_puts("Multiboot flags: ");
    print_number(mbi->flags);
    serial_puts("\n");

    if (mbi->flags & 1) {
        serial_puts("Total RAM: ");
        print_number((mbi->mem_upper / 1024) + 1);
        serial_puts(" MB\n");
    }

    if (!(mbi->flags & (1 << 6))) {
        serial_puts("Memory map is unavailable!\n");
        halt_forever();
    }

    serial_puts("Memory map is available!\n");
    print_memory_map(mbi);

    if (!setup_heap(mbi)) {
        halt_forever();
    }

    /* Process manager */
    process_init();
    process_run_tests();

    /* Scheduler */
    scheduler_init();
    serial_puts("CPU Scheduler initialized.\n");

    /* Null process (PID 0). It runs on the boot stack and never exits. */
    if (process_create_null("null", null_process, DEFAULT_STACK_SIZE) != PID_NULL ||
        process_set_current(PID_NULL) != PROC_OK) {
        serial_puts("Null process registration: FAILED\n");
        halt_forever();
    }
    serial_puts("Null process registered (PID 0, state=RUNNING).\n");

    scheduler_run_tests();
    ipc_run_tests();

    serial_puts("\n");
    serial_puts("========================================\n");
    serial_puts("    kacchiOS - Minimal Baremetal OS\n");
    serial_puts("========================================\n");
    serial_puts("Hello from kacchiOS!\n");
    serial_puts("Type 'help' for commands.\n");

    scheduler_set_time_quantum(2);
    start_demo();

    null_process();

    /* Should never reach here */
    halt_forever();
}
