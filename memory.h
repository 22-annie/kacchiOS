#ifndef MEMORY_H
#define MEMORY_H

#include "types.h"

#define PAGE_SIZE   4096
#define MAX_BLOCKS  128

typedef struct {
    uint32_t start;
    uint32_t size;
    int      is_free;   /* 1 = free, 0 = allocated */
} block_t;

void  memory_init(uint32_t start, uint32_t end);
void* kmalloc(size_t size);
void* allocate_stack(size_t size);

#endif