#ifndef MEMORY_H
#define MEMORY_H

#include "types.h"

#define PAGE_SIZE   4096
#define MAX_BLOCKS  128

/* Status codes returned by deallocation functions */
#define MEM_OK                0
#define MEM_NO_OWNER         -1   /* block not owned by any process */
#define MEM_ERR_INVALID      -2   /* NULL or not the start of a block */
#define MEM_ERR_DOUBLE_FREE  -3   /* block is already free */

typedef struct {
    uint32_t start;
    uint32_t size;
    int      is_free;     /* 1 = free, 0 = allocated */
    int      owner_pid;   /* owning process, or MEM_NO_OWNER */
} block_t;

/* Allocation (Annie) */
void  memory_init(uint32_t start, uint32_t end);
void* kmalloc(size_t size);
void* allocate_stack(size_t size);

/* Deallocation (Nafisa) */
int      kfree(void* ptr);
int      free_stack(void* ptr);
void*    kmalloc_owned(size_t size, int pid);
int      memory_free_process(int pid);
uint32_t memory_free_bytes(void);

#endif