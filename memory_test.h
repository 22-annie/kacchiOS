#ifndef MEMORY_TEST_H
#define MEMORY_TEST_H

#include "types.h"

/* Runs the deallocation tests. Re-initialises the allocator before
   and after, so other code sees a fresh heap. */
void memory_run_tests(uint32_t start, uint32_t end);

#endif
