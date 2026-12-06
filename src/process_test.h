/* process_test.h - Unit tests for PCB creation and process management */
#ifndef PROCESS_TEST_H
#define PROCESS_TEST_H

#include "types.h"

/*
 * Runs PCB creation and process management tests.
 * Destroys all test processes and restores heap free memory before returning.
 * Preserves an existing live Null Process (PID 0) if already created.
 */
void process_run_tests(void);

#endif
