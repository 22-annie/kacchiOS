# kacchiOS — Memory Manager, Process Manager & Scheduler

CSE 3202 (Operating Systems Sessional) lab project, RUET, Session 2022-23.
Team: `Series_XX_Section_X_Group_XX`

kacchiOS is a minimal 32-bit x86 bare-metal OS. Starting from the provided
bootloader, serial driver and null process, we added a memory manager, a
process manager, a scheduler with real context switching, and message-passing IPC.

## Build and run

```bash
# Ubuntu/Debian prerequisites
sudo apt-get install build-essential qemu-system-x86 gcc-multilib

cd src
make clean
make            # needs the i686-elf cross toolchain (see Makefile)
make run
```

Without a cross compiler, the host toolchain works too:

```bash
make CC=gcc LD=ld AS=as
make run
```

On boot the kernel runs every test suite, then a scheduling + IPC demo, and
finally drops into the null-process shell:

| Command     | Description                                   |
|-------------|-----------------------------------------------|
| `help`      | List commands                                 |
| `ps`        | Show the process table                        |
| `mem`       | Show free heap memory                         |
| `sched`     | Show time quantum and ready queue with aging  |
| `quantum N` | Set the time quantum to N ticks               |
| `demo`      | Run the scheduling + IPC demo again           |

## Components

### Memory manager (`memory.c`, `memory.h`)
- Heap is built on the usable RAM region found in the Multiboot memory map.
- First-fit allocation with block splitting (`kmalloc`).
- Stack allocation/deallocation (`allocate_stack`, `free_stack`).
- Heap deallocation (`kfree`) with double-free and invalid-pointer detection.
- Coalescing of neighbouring free blocks to reduce fragmentation.
- Ownership tracking: `kmalloc_owned` + `memory_free_process` free all memory
  of a process when it terminates.

### Process manager (`process.c`, `process.h`)
- Process table of 16 PCBs (`pcb_t`): PID, name, state, priority, stack,
  saved stack pointer, CPU context and IPC mailbox.
- States: `READY`, `RUNNING` (= CURRENT), `BLOCKED`, `TERMINATED`, with a
  validated state-transition table.
- Process creation builds an initial stack frame so a new process starts at
  its entry function the first time it is switched to.
- Termination: a process that returns from its entry function goes through
  `process_exit_trampoline` → TERMINATED → `yield()`; it is reaped (stack and
  PCB freed) by the next process, since a process cannot free the stack it is
  running on.
- Utilities: `process_get_name`, `process_get_state`, `process_get_priority`,
  `process_count_by_state`, `process_dump`, ...

### Scheduler (`scheduler.c`, `scheduler.h`, `ctxsw.S`)
- **Policy:** priority scheduling with Round Robin among equal priorities.
  The READY process with the highest *effective* priority runs next; ties go
  to the one that has waited longest (FIFO).
- **Aging:** every scheduling round a process waits adds to its age; each
  `SCHEDULER_AGING_LIMIT` (3) rounds raise its effective priority by 1, so
  low-priority processes cannot starve. The boost resets when it runs.
- **Configurable time quantum:** `scheduler_set_time_quantum()` / shell
  command `quantum N`. `scheduler_run_tick()` counts ticks for the running
  process and switches when the quantum is used up.
- **Context switch:** `ctxsw.S` saves EFLAGS and callee-saved registers on the
  old stack, stores `esp` in the old PCB, loads `esp` from the new PCB and
  restores the new process's registers. `PCB_ESP_OFFSET` is checked against
  `pcb_t` at compile time.
- Scheduling is cooperative (`yield()`, `scheduler_run_tick()`); there is no
  hardware timer interrupt.

### IPC (`ipc.c`, `ipc.h`)
- One-slot mailbox per process (XINU style).
- `ipc_send(pid, msg)` never blocks; fails with `IPC_ERR_FULL` if the
  receiver has an unread message.
- `ipc_receive()` blocks the caller (`BLOCKED`) until a message arrives;
  `ipc_send()` makes it `READY` and puts it back in the ready queue.
- `ipc_try_receive()` is the non-blocking version.

## Tests

| Suite                | File               | Result              |
|----------------------|--------------------|---------------------|
| Memory manager       | `memory_test.c`    | 18 passed, 0 failed |
| Process manager      | `process_test.c`   | 85 passed, 0 failed |
| Scheduler + switch   | `scheduler_test.c` | 38 passed, 0 failed |
| IPC                  | `ipc_test.c`       | 14 passed, 0 failed |

## Project structure

```
src/
├── boot.S              Multiboot header and entry point
├── ctxsw.S             Context switch (assembly)
├── kernel.c            Kernel setup, demo processes, null-process shell
├── memory.c/.h         Memory manager
├── process.c/.h        Process manager
├── scheduler.c/.h      Scheduler
├── ipc.c/.h            Inter-process communication
├── *_test.c/.h         Test suites
├── serial.c/.h, io.h   Serial (COM1) driver
├── string.c/.h, types.h
├── link.ld             Linker script
└── Makefile
docs/   Checklist, project report, individual contributions
video/  Demo video
```

## License

MIT (see `LICENSE`).
