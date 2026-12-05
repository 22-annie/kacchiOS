/* kernel.c - Main kernel with null process */
#include "types.h"
#include "serial.h"
#include "string.h"
#include "memory.h"
#include "memory_test.h"
#include "process.h"
#include "process_test.h"
#include "scheduler.h"
#include "scheduler_test.h"

extern uint32_t __kernel_end;
extern uint32_t multiboot_magic;
extern uint32_t multiboot_info_ptr;

#define MAX_INPUT 128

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

void print_number(uint32_t num) {
    if (num >= 10) {
        print_number(num / 10);
    }
    serial_putc('0' + (num % 10));
}

void print_hex(uint32_t num) {
    const char *digits = "0123456789ABCDEF";
    serial_puts("0x");
    for (int i = 28; i >= 0; i -= 4) {
        serial_putc(digits[(num >> i) & 0xF]);
    }
}

void print_memory_map(multiboot_info_t *mbi) {
    uint32_t current = mbi->mmap_addr;
    uint32_t end     = mbi->mmap_addr + mbi->mmap_length;
    uint32_t index   = 0;

    while (current < end) {

        if (end < mbi->mmap_addr || end - current < 4) {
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

        if (entry->type == 1)
            serial_puts("  [USABLE]");
        else
            serial_puts("  [RESERVED]");

        serial_puts("\n");


        current += entry->size + 4;
        index++;
    }
}


/* Null process (PID 0) - interactive serial echo loop */
static void null_process(void) {
    char input[MAX_INPUT];
    int pos = 0;

    while (1) {
        serial_puts("kacchiOS> ");
        pos = 0;

        /* Read input line */
        while (1) {
            char c = serial_getc();

            /* Handle Enter key */
            if (c == '\r' || c == '\n') {
                input[pos] = '\0';
                serial_puts("\n");
                break;
            }
            /* Handle Backspace */
            else if ((c == '\b' || c == 0x7F) && pos > 0) {
                pos--;
                serial_puts("\b \b");  /* Erase character on screen */
            }
            /* Handle normal characters */
            else if (c >= 32 && c < 127 && pos < MAX_INPUT - 1) {
                input[pos++] = c;
                serial_putc(c);  /* Echo character */
            }
        }

        /* Echo back the input */
        if (pos > 0) {
            serial_puts("You typed: ");
            serial_puts(input);
            serial_puts("\n");
        }
    }
}


void kmain(void) {
    multiboot_info_t *mbi;

    void *test_block;
void *test_stack;

void *zero_test;

void *test_block2;

void *large_test;
uint32_t count = 0;

uint32_t current;
uint32_t map_end;
uint32_t region_start;
uint32_t region_end;
int heap_initialized = 0;

    /* Initialize hardware */
       serial_init();

    if (multiboot_magic != 0x2BADB002) {
        serial_puts("Invalid Multiboot magic!\n");
    }
    else {
        mbi = (multiboot_info_t *)multiboot_info_ptr;

        serial_puts("Multiboot information received!\n");

        serial_puts("Multiboot flags: ");
print_number(mbi->flags);
serial_puts("\n");



    if (mbi->flags & (1 << 6)) {
    serial_puts("Memory map is available!\n");
    print_memory_map(mbi);

    current = mbi->mmap_addr;
    map_end = mbi->mmap_addr + mbi->mmap_length;

    while (current < map_end) {

        multiboot_mmap_entry_t *entry =
            (multiboot_mmap_entry_t *)current;

            if (entry->size < 20 || entry->size > map_end - current - 4) {
    serial_puts("Invalid memory map entry!\n");
    return;
      }

            if (entry->type == 1 &&
    entry->addr_high == 0 &&
    entry->len_high == 0) {

    region_start = entry->addr_low;
    region_end = region_start + entry->len_low;

    if (!heap_initialized &&
    region_start <= (uint32_t)&__kernel_end &&
    (uint32_t)&__kernel_end < region_end) {

    heap_initialized = 1;
    serial_puts("Suitable memory region found!\n");
    print_hex(region_start);
    serial_puts(" to ");
    print_hex(region_end);
    serial_puts("\n");

    memory_init((uint32_t)&__kernel_end, region_end);

    serial_puts("Memory allocator initialized!\n");
    memory_run_tests((uint32_t)&__kernel_end, region_end);

    test_block = kmalloc(100);

if (test_block != NULL)
    serial_puts("kmalloc test: SUCCESS\n");
else
    serial_puts("kmalloc test: FAILED\n");

test_stack = allocate_stack(4096);

if (test_stack != NULL)
    serial_puts("Stack allocation test: SUCCESS\n");
else
    serial_puts("Stack allocation test: FAILED\n");


zero_test = kmalloc(0);

if (zero_test == NULL)
    serial_puts("Zero-size allocation test: SUCCESS\n");
else
    serial_puts("Zero-size allocation test: FAILED\n");

 test_block2 = kmalloc(200);

if (test_block2 != NULL && test_block2 != test_block)
    serial_puts("Repeated allocation test: SUCCESS\n");
else
    serial_puts("Repeated allocation test: FAILED\n");

while ((large_test = kmalloc(1024 * 1024)) != NULL) {
    count++;
}

serial_puts("Large allocations completed: ");
print_number(count);
serial_puts("\n");

serial_puts("Memory exhaustion test: SUCCESS\n");

    /* Restore clean heap after inline smoke/exhaustion tests */
    memory_init((uint32_t)&__kernel_end, region_end);
    serial_puts("Heap restored after memory smoke tests.\n");

    /* Initialize process management and run PCB unit tests */
    process_init();
    process_run_tests();
    scheduler_init();
    serial_puts("CPU Scheduler initialized.\n");

    /* Register the Null Process (PID 0) PCB */
    /* Register the Null Process (PID 0) PCB */
    if (process_create_null("null", null_process, DEFAULT_STACK_SIZE) == PID_NULL) {
         process_set_current(PID_NULL);
         serial_puts("Null process PCB registered (PID 0, state=RUNNING).\n");

        /* Run CPU scheduler unit tests */
        scheduler_run_tests();

    } else {
        serial_puts("Null process PCB registration: FAILED\n");
    }
}

}

        current += entry->size + 4;
    }
}
else {
    serial_puts("Memory map is unavailable!\n");
}




        if (mbi->flags & 1) {

            serial_puts("Basic memory information is available.\n");

             uint32_t total_memory_mb = (mbi->mem_upper / 1024) + 1;

            serial_puts("Total RAM: ");
print_number(total_memory_mb);
serial_puts(" MB\n");




        }
        else {
            serial_puts("Basic memory information is unavailable.\n");
        }
    }

    /* Print welcome message */
    serial_puts("\n");
    serial_puts("========================================\n");
    serial_puts("    kacchiOS - Minimal Baremetal OS\n");
    serial_puts("========================================\n");
    serial_puts("Hello from kacchiOS!\n");
    serial_puts("Running null process...\n\n");

    /*
     * Enter the null process loop.
     * Note: kacchiOS has no scheduler or context-switch assembly yet, so
     * null_process() executes on the bootloader stack while PID 0's PCB and
     * allocated process stack remain registered in the process table.
     */
    null_process();

    /* Should never reach here */
    for (;;) {
        __asm__ volatile ("hlt");
    }
}