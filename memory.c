#include "memory.h"

#ifndef NULL
#define NULL ((void*)0)
#endif

static block_t  blocks[MAX_BLOCKS];
static uint32_t block_count = 0;


void memory_init(uint32_t start, uint32_t end)
{
    uint32_t aligned;

    /* 1. invalid range */
    if (start >= end) {
        block_count = 0;
        return;
    }

    aligned = (start + (PAGE_SIZE - 1)) & ~(uint32_t)(PAGE_SIZE - 1);

    if (aligned < start || aligned >= end) {
        block_count = 0;
        return;
    }

    blocks[0].start     = aligned;
    blocks[0].size      = end - aligned;
    blocks[0].is_free   = 1;
    blocks[0].owner_pid = MEM_NO_OWNER;

    block_count = 1;
}


void* kmalloc(size_t size)
{
    if (size == 0)
        return NULL;

    for (uint32_t i = 0; i < block_count; i++) {

        if (blocks[i].is_free && blocks[i].size >= size) {

            if (blocks[i].size > size && block_count >= MAX_BLOCKS)
                return NULL;

            if (blocks[i].size > size && block_count < MAX_BLOCKS) {

                for (uint32_t j = block_count; j > i + 1; j--)
                    blocks[j] = blocks[j - 1];

                blocks[i + 1].start     = blocks[i].start + size;
                blocks[i + 1].size      = blocks[i].size - size;
                blocks[i + 1].is_free   = 1;
                blocks[i + 1].owner_pid = MEM_NO_OWNER;

                blocks[i].size = size;
                block_count++;
            }

            blocks[i].owner_pid = MEM_NO_OWNER;
            blocks[i].is_free   = 0;
            return (void*)blocks[i].start;
        }
    }

    return NULL;
}


void* allocate_stack(size_t size)
{
    return kmalloc(size);
}


/* ===================== Deallocation (Nafisa) ===================== */

/* Find the index of the block that starts at addr, or -1 if none. */
static int find_block(uint32_t addr)
{
    for (uint32_t i = 0; i < block_count; i++)
        if (blocks[i].start == addr)
            return (int)i;
    return -1;
}

/* Remove blocks[index] by shifting later entries down by one. */
static void remove_block(uint32_t index)
{
    for (uint32_t j = index; j + 1 < block_count; j++)
        blocks[j] = blocks[j + 1];
    block_count--;
}

/* Merge blocks[i] with free, adjacent neighbours to fight fragmentation.
   Returns the index of the merged block. */
static uint32_t coalesce(uint32_t i)
{
    /* merge with the next block */
    if (i + 1 < block_count && blocks[i + 1].is_free &&
        blocks[i].start + blocks[i].size == blocks[i + 1].start) {
        blocks[i].size += blocks[i + 1].size;
        remove_block(i + 1);
    }

    /* merge with the previous block */
    if (i > 0 && blocks[i - 1].is_free &&
        blocks[i - 1].start + blocks[i - 1].size == blocks[i].start) {
        blocks[i - 1].size += blocks[i].size;
        remove_block(i);
        i--;
    }

    return i;
}

/* Heap deallocation. Returns MEM_OK or an error code. */
int kfree(void* ptr)
{
    int idx;

    if (ptr == NULL)
        return MEM_ERR_INVALID;

    idx = find_block((uint32_t)ptr);
    if (idx < 0)
        return MEM_ERR_INVALID;          /* not the start of a block */
    if (blocks[idx].is_free)
        return MEM_ERR_DOUBLE_FREE;

    blocks[idx].is_free   = 1;
    blocks[idx].owner_pid = MEM_NO_OWNER;
    coalesce((uint32_t)idx);
    return MEM_OK;
}

/* Stack deallocation (stacks come from kmalloc). */
int free_stack(void* ptr)
{
    return kfree(ptr);
}

/* Allocate memory and record which process owns it. */
void* kmalloc_owned(size_t size, int pid)
{
    void* p = kmalloc(size);
    int idx;

    if (p == NULL)
        return NULL;

    idx = find_block((uint32_t)p);
    if (idx >= 0)
        blocks[idx].owner_pid = pid;
    return p;
}

/* Free every block owned by pid (call on process termination).
   Returns the number of blocks freed, or an error code. */
int memory_free_process(int pid)
{
    int freed = 0;
    uint32_t i = 0;

    if (pid == MEM_NO_OWNER)
        return MEM_ERR_INVALID;

    while (i < block_count) {
        if (!blocks[i].is_free && blocks[i].owner_pid == pid) {
            blocks[i].is_free   = 1;
            blocks[i].owner_pid = MEM_NO_OWNER;
            freed++;
            i = coalesce(i);
        }
        i++;
    }
    return freed;
}

/* Total free bytes, used by leak tests. */
uint32_t memory_free_bytes(void)
{
    uint32_t total = 0;
    for (uint32_t i = 0; i < block_count; i++)
        if (blocks[i].is_free)
            total += blocks[i].size;
    return total;
}