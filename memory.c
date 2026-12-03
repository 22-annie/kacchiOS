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

 
    blocks[0].start   = aligned;
    blocks[0].size    = end - aligned;
    blocks[0].is_free = 1;

    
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

                blocks[i + 1].start   = blocks[i].start + size;
                blocks[i + 1].size    = blocks[i].size - size;
                blocks[i + 1].is_free = 1;

                blocks[i].size = size;    
                block_count++;
            }

            blocks[i].is_free = 0;
            return (void*)blocks[i].start;
        }
    }

 
    return NULL;
}


void* allocate_stack(size_t size)
{
    return kmalloc(size);
}