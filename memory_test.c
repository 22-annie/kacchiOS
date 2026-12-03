/* memory_test.c - tests for memory deallocation (Nafisa) */
#include "memory_test.h"
#include "memory.h"
#include "serial.h"

#ifndef NULL
#define NULL ((void*)0)
#endif

static int passed = 0;
static int failed = 0;

static void print_uint(uint32_t n)
{
    if (n >= 10)
        print_uint(n / 10);
    serial_putc('0' + (n % 10));
}

/* Print PASS/FAIL for one check and update the counters. */
static void check(const char* name, int condition)
{
    serial_puts(condition ? "[PASS] " : "[FAIL] ");
    serial_puts(name);
    serial_puts("\n");
    if (condition)
        passed++;
    else
        failed++;
}

/* Allocate and free several blocks: free memory must return to the start. */
static void test_leak(void)
{
    uint32_t before = memory_free_bytes();
    void* a = kmalloc(100);
    void* b = kmalloc(200);
    void* c = kmalloc(300);

    check("leak: three allocations succeed", a && b && c);
    check("leak: free memory dropped after allocation",
          memory_free_bytes() < before);

    kfree(a);
    kfree(b);
    kfree(c);
    check("leak: free memory restored after freeing all",
          memory_free_bytes() == before);
}

/* NULL, bad addresses, mid-block pointers and double free. */
static void test_invalid_free(void)
{
    void* a = kmalloc(100);
    void* b = kmalloc(100);   /* keeps a from merging with the tail */

    check("invalid: kfree(NULL) rejected", kfree(NULL) == MEM_ERR_INVALID);
    check("invalid: bad address rejected",
          kfree((void*)0x1234) == MEM_ERR_INVALID);
    check("invalid: mid-block pointer rejected",
          kfree((char*)a + 1) == MEM_ERR_INVALID);
    check("invalid: first free succeeds", kfree(a) == MEM_OK);
    check("invalid: double free detected",
          kfree(a) == MEM_ERR_DOUBLE_FREE);

    kfree(b);
}

/* Free neighbours in a bad order: all must merge back into one block. */
static void test_coalescing(void)
{
    uint32_t total = memory_free_bytes();
    void* a = kmalloc(100);
    void* b = kmalloc(200);
    void* c = kmalloc(300);
    void* big;

    kfree(a);
    kfree(c);
    kfree(b);   /* freeing the middle last must merge both sides */

    big = kmalloc(total);   /* only succeeds if one block holds everything */
    check("coalesce: whole heap is one block again", big != NULL);
    if (big != NULL)
        kfree(big);
}

/* A freed block must be reused by a later allocation that fits (first fit). */
static void test_reuse(void)
{
    void* a = kmalloc(100);
    void* b = kmalloc(200);
    void* c = kmalloc(300);
    void* d;

    kfree(b);
    d = kmalloc(150);
    check("reuse: freed block reused by smaller request", d == b);

    kfree(a);
    kfree(c);
    if (d != NULL)
        kfree(d);
}

/* Stack allocation and free. */
static void test_stack(void)
{
    uint32_t before = memory_free_bytes();
    void* s = allocate_stack(4096);

    check("stack: allocation succeeds", s != NULL);
    check("stack: free_stack succeeds", free_stack(s) == MEM_OK);
    check("stack: memory fully restored", memory_free_bytes() == before);
}

/* Reclaim everything a process owns when it terminates. */
static void test_process_reclaim(void)
{
    uint32_t before = memory_free_bytes();

    kmalloc_owned(100, 7);
    kmalloc_owned(200, 7);
    kmalloc_owned(150, 8);

    check("process: pid 7 frees 2 blocks", memory_free_process(7) == 2);
    check("process: pid 8 frees 1 block", memory_free_process(8) == 1);
    check("process: nothing left to free for pid 7",
          memory_free_process(7) == 0);
    check("process: invalid pid rejected",
          memory_free_process(MEM_NO_OWNER) == MEM_ERR_INVALID);
    check("process: all memory reclaimed", memory_free_bytes() == before);
}

void memory_run_tests(uint32_t start, uint32_t end)
{
    passed = 0;
    failed = 0;

    serial_puts("\n--- Memory deallocation tests ---\n");
    memory_init(start, end);

    test_leak();
    test_invalid_free();
    test_coalescing();
    test_reuse();
    test_stack();
    test_process_reclaim();

    serial_puts("Passed: ");
    print_uint(passed);
    serial_puts("  Failed: ");
    print_uint(failed);
    serial_puts("\n---------------------------------\n\n");

    memory_init(start, end);   /* hand a fresh heap back to kernel.c */
}