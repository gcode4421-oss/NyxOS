/*
 * NyxOS Kernel - Process Scheduler (CFS-lite)
 * Copyright (c) 2024 NyxOS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Preemptive multitasking scheduler with:
 * - CFS-like fair scheduling (virtual runtime tracking)
 * - Priority classes (realtime, normal, idle)
 * - MS-DOS compatible single-app foreground mode
 * - Gaming mode (low-latency, short timeslices)
 * - Support for up to 4096 processes
 */

#include "../../include/kernel.h"
#include "../../include/types.h"

/* =========================================================================
 * Process and Thread State
 * ========================================================================= */

typedef enum {
    TASK_RUNNING = 0,
    TASK_READY,
    TASK_SLEEPING,
    TASK_BLOCKED,
    TASK_ZOMBIE,
    TASK_DEAD
} task_state_t;

typedef enum {
    SCHED_CLASS_RT = 0,     /* Realtime (highest priority) */
    SCHED_CLASS_NORMAL,     /* Normal (CFS) */
    SCHED_CLASS_IDLE        /* Idle (lowest priority) */
} sched_class_t;

typedef enum {
    PROC_FLAG_KERNEL    = (1 << 0),
    PROC_FLAG_DOS_MODE  = (1 << 1),     /* MS-DOS compatible mode */
    PROC_FLAG_GAMING    = (1 << 2),     /* Gaming mode (low latency) */
    PROC_FLAG_FOREGROUND = (1 << 3),    /* Foreground process */
} proc_flags_t;

/* Register context (architecture-specific) */
#if defined(ARCH_X86_64) || defined(ARCH_X86)
typedef struct {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;
    uint64_t rip, rsp, rflags;
    uint16_t cs, ds, es, fs, gs, ss;
} cpu_context_t;
#elif defined(ARCH_ARM64)
typedef struct {
    uint64_t x[31];
    uint64_t sp;
    uint64_t pc;
    uint64_t pstate;
} cpu_context_t;
#else
typedef struct {
    uint64_t regs[32];
} cpu_context_t;
#endif

/* Thread Control Block */
typedef struct thread {
    tid_t tid;
    pid_t owner_pid;
    task_state_t state;
    sched_class_t sched_class;

    /* Scheduling parameters */
    int priority;                   /* Nice value: -20 to 19 */
    int static_priority;            /* Base priority */
    uint64_t vruntime;              /* Virtual runtime (CFS) */
    uint64_t timeslice;             /* Remaining time in current quantum */
    uint64_t total_runtime;         /* Total CPU time used */
    uint64_t last_ran;              /* Timestamp of last scheduling */
    uint64_t sleep_until;           /* Wake-up time for sleeping threads */

    /* CPU context */
    cpu_context_t context;
    uint64_t kernel_stack;
    uint64_t kernel_stack_size;
    uint64_t user_stack;
    uint64_t user_stack_size;

    /* Linked list */
    struct thread *next;
    struct thread *prev;
    struct list_head sched_node;    /* Node in scheduler run queue */

    /* Thread name */
    char name[32];

    /* Statistics */
    uint64_t context_switches;
    uint64_t voluntary_switches;
    uint64_t involuntary_switches;
} thread_t;

/* Process Control Block */
typedef struct process {
    pid_t pid;
    pid_t ppid;                     /* Parent process ID */
    task_state_t state;
    uint32_t flags;

    /* Process identity */
    uid_t uid;
    gid_t gid;
    char name[64];

    /* Memory management */
    void *address_space;            /* VMM address space */
    uint64_t code_start;
    uint64_t code_end;
    uint64_t data_start;
    uint64_t data_end;
    uint64_t heap_start;
    uint64_t heap_end;
    uint64_t stack_start;

    /* Thread management */
    thread_t *main_thread;
    thread_t *threads;              /* Linked list of threads */
    uint32_t num_threads;

    /* File descriptors */
    void *fd_table[MAX_OPEN_FILES];
    uint32_t num_open_files;

    /* Working directory */
    char cwd[256];

    /* Environment variables */
    char **environ;
    uint32_t env_count;

    /* Exit status */
    int exit_code;

    /* Process list */
    struct process *next;
    struct process *prev;
    struct list_head proc_node;

    /* Children */
    struct list_head children;
    struct list_head sibling;
} process_t;

/* =========================================================================
 * Scheduler State
 * ========================================================================= */

/* Run queue (red-black tree would be ideal, using sorted list for simplicity) */
typedef struct {
    struct list_head queue;
    uint32_t count;
    uint64_t min_vruntime;
    spinlock_t lock;
} run_queue_t;

/* Global scheduler state */
static struct {
    /* Process table */
    process_t *process_table[MAX_PROCESSES];
    uint32_t process_count;
    pid_t next_pid;
    spinlock_t proc_lock;

    /* Run queues (one per scheduling class) */
    run_queue_t rt_queue;
    run_queue_t normal_queue;
    run_queue_t idle_queue;

    /* Current execution context */
    thread_t *current_thread;
    process_t *current_process;

    /* Timer ticks */
    volatile uint64_t tick_count;
    uint64_t timeslice_default;
    uint64_t timeslice_gaming;

    /* Mode flags */
    bool gaming_mode;
    bool dos_mode;                  /* Single-tasking DOS mode */

    /* Statistics */
    uint64_t total_context_switches;
    uint64_t total_schedules;

    bool initialized;
} sched;

/* =========================================================================
 * Weight table for CFS (priority to weight mapping)
 * Based on Linux kernel's prio_to_weight table
 * ========================================================================= */
static const uint32_t sched_weight[40] = {
    /* Nice -20 to +19 */
    88761, 71755, 58043, 46983, 38010, 30754, 24882, 20128,
    16284, 13175, 10659, 8623, 6975, 5640, 4563, 3691,
    2986, 2415, 1954, 1580, 1278, 1034, 837, 677,
    548, 443, 358, 290, 235, 190, 154, 125,
    101, 82, 66, 54, 44, 36, 29, 23
};

#define NICE_TO_INDEX(nice) ((nice) + 20)
#define WEIGHT_FROM_NICE(nice) sched_weight[NICE_TO_INDEX(CLAMP(nice, -20, 19))]

/* =========================================================================
 * Process Management
 * ========================================================================= */

/*
 * Initialize the process subsystem
 */
int process_init(void)
{
    /* Clear process table */
    for (int i = 0; i < MAX_PROCESSES; i++)
        sched.process_table[i] = NULL;

    sched.process_count = 0;
    sched.next_pid = 1;
    sched.proc_lock = (spinlock_t)SPINLOCK_INIT("proc_table");

    /* Create kernel process (PID 0) - the idle/swapper process */
    process_t *kern_proc = (process_t *)kcalloc(1, sizeof(process_t));
    if (!kern_proc)
        return STATUS_NO_MEMORY;

    kern_proc->pid = 0;
    kern_proc->ppid = 0;
    kern_proc->state = TASK_RUNNING;
    kern_proc->flags = PROC_FLAG_KERNEL;
    kern_proc->uid = 0;
    kern_proc->gid = 0;

    const char *name = "kernel";
    int i = 0;
    while (name[i] && i < 63) {
        kern_proc->name[i] = name[i];
        i++;
    }
    kern_proc->name[i] = '\0';

    const char *cwd = "C:\\";
    i = 0;
    while (cwd[i] && i < 255) {
        kern_proc->cwd[i] = cwd[i];
        i++;
    }
    kern_proc->cwd[i] = '\0';

    list_init(&kern_proc->children);
    list_init(&kern_proc->sibling);
    list_init(&kern_proc->proc_node);

    /* Create main thread for kernel process */
    thread_t *kern_thread = (thread_t *)kcalloc(1, sizeof(thread_t));
    if (!kern_thread) {
        kfree(kern_proc);
        return STATUS_NO_MEMORY;
    }

    kern_thread->tid = 0;
    kern_thread->owner_pid = 0;
    kern_thread->state = TASK_RUNNING;
    kern_thread->sched_class = SCHED_CLASS_IDLE;
    kern_thread->priority = 0;
    kern_thread->vruntime = 0;
    kern_thread->kernel_stack = 0;  /* Uses boot stack */
    kern_thread->kernel_stack_size = KERNEL_STACK_SIZE;

    const char *tname = "idle";
    i = 0;
    while (tname[i] && i < 31) {
        kern_thread->name[i] = tname[i];
        i++;
    }
    kern_thread->name[i] = '\0';

    list_init(&kern_thread->sched_node);

    kern_proc->main_thread = kern_thread;
    kern_proc->threads = kern_thread;
    kern_proc->num_threads = 1;

    sched.process_table[0] = kern_proc;
    sched.process_count = 1;
    sched.current_process = kern_proc;
    sched.current_thread = kern_thread;

    return STATUS_OK;
}

/*
 * Create a new process
 */
process_t *process_create(const char *name)
{
    spin_lock(&sched.proc_lock);

    /* Find a free PID */
    pid_t pid = -1;
    for (uint32_t i = 1; i < MAX_PROCESSES; i++) {
        if (!sched.process_table[i]) {
            pid = i;
            break;
        }
    }

    if (pid < 0) {
        spin_unlock(&sched.proc_lock);
        return NULL;
    }

    /* Allocate process structure */
    process_t *proc = (process_t *)kcalloc(1, sizeof(process_t));
    if (!proc) {
        spin_unlock(&sched.proc_lock);
        return NULL;
    }

    proc->pid = pid;
    proc->ppid = sched.current_process ? sched.current_process->pid : 0;
    proc->state = TASK_READY;
    proc->uid = 0;
    proc->gid = 0;

    /* Copy process name */
    int i = 0;
    while (name && name[i] && i < 63) {
        proc->name[i] = name[i];
        i++;
    }
    proc->name[i] = '\0';

    /* Set default CWD */
    const char *cwd = "C:\\";
    i = 0;
    while (cwd[i] && i < 255) {
        proc->cwd[i] = cwd[i];
        i++;
    }
    proc->cwd[i] = '\0';

    list_init(&proc->children);
    list_init(&proc->sibling);
    list_init(&proc->proc_node);

    /* Create main thread */
    thread_t *thread = (thread_t *)kcalloc(1, sizeof(thread_t));
    if (!thread) {
        kfree(proc);
        spin_unlock(&sched.proc_lock);
        return NULL;
    }

    thread->tid = 0;
    thread->owner_pid = pid;
    thread->state = TASK_READY;
    thread->sched_class = SCHED_CLASS_NORMAL;
    thread->priority = SCHED_DEFAULT_PRIORITY;
    thread->static_priority = SCHED_DEFAULT_PRIORITY;
    thread->vruntime = sched.normal_queue.min_vruntime;
    thread->timeslice = sched.timeslice_default;

    /* Copy thread name */
    i = 0;
    while (name && name[i] && i < 31) {
        thread->name[i] = name[i];
        i++;
    }
    thread->name[i] = '\0';

    /* Allocate kernel stack */
    thread->kernel_stack = (uint64_t)(uintptr_t)kmalloc(KERNEL_STACK_SIZE);
    if (!thread->kernel_stack) {
        kfree(thread);
        kfree(proc);
        spin_unlock(&sched.proc_lock);
        return NULL;
    }
    thread->kernel_stack_size = KERNEL_STACK_SIZE;

    list_init(&thread->sched_node);

    proc->main_thread = thread;
    proc->threads = thread;
    proc->num_threads = 1;

    sched.process_table[pid] = proc;
    sched.process_count++;

    spin_unlock(&sched.proc_lock);

    return proc;
}

/*
 * Destroy a process
 */
int process_destroy(process_t *proc)
{
    if (!proc || proc->pid == 0)
        return STATUS_INVALID_ARG;

    spin_lock(&sched.proc_lock);

    /* Mark as zombie */
    proc->state = TASK_ZOMBIE;

    /* Free threads */
    thread_t *thread = proc->threads;
    while (thread) {
        thread_t *next = thread->next;
        thread->state = TASK_DEAD;

        /* Remove from run queue */
        if (!list_empty(&thread->sched_node))
            list_del(&thread->sched_node);

        if (thread->kernel_stack)
            kfree((void *)(uintptr_t)thread->kernel_stack);

        kfree(thread);
        thread = next;
    }

    sched.process_table[proc->pid] = NULL;
    sched.process_count--;

    kfree(proc);

    spin_unlock(&sched.proc_lock);
    return STATUS_OK;
}

/*
 * Get the current process
 */
process_t *process_current(void)
{
    return sched.current_process;
}

/*
 * Yield CPU to another process
 */
void process_yield(void)
{
    if (sched.current_thread) {
        sched.current_thread->state = TASK_READY;
        sched.current_thread->voluntary_switches++;
    }
    scheduler_schedule();
}

/* =========================================================================
 * Scheduler Implementation
 * ========================================================================= */

/*
 * Initialize the scheduler
 */
int scheduler_init(void)
{
    /* Initialize run queues */
    list_init(&sched.rt_queue.queue);
    sched.rt_queue.count = 0;
    sched.rt_queue.min_vruntime = 0;
    sched.rt_queue.lock = (spinlock_t)SPINLOCK_INIT("rq_rt");

    list_init(&sched.normal_queue.queue);
    sched.normal_queue.count = 0;
    sched.normal_queue.min_vruntime = 0;
    sched.normal_queue.lock = (spinlock_t)SPINLOCK_INIT("rq_normal");

    list_init(&sched.idle_queue.queue);
    sched.idle_queue.count = 0;
    sched.idle_queue.min_vruntime = 0;
    sched.idle_queue.lock = (spinlock_t)SPINLOCK_INIT("rq_idle");

    /* Default timeslice: 10ms, gaming mode: 2ms */
    sched.timeslice_default = SCHED_TIMESLICE_MS;
    sched.timeslice_gaming = SCHED_GAMING_TIMESLICE;

    sched.gaming_mode = false;
    sched.dos_mode = false;
    sched.tick_count = 0;
    sched.total_context_switches = 0;
    sched.total_schedules = 0;
    sched.initialized = true;

    kprintf("[SCHED] Scheduler initialized (CFS-lite, default timeslice=%llums)\n",
            (uint64_t)sched.timeslice_default);

    return STATUS_OK;
}

/*
 * Add a thread to the appropriate run queue
 */
void scheduler_add_thread(thread_t *t)
{
    if (!t) return;

    run_queue_t *rq;
    switch (t->sched_class) {
    case SCHED_CLASS_RT:
        rq = &sched.rt_queue;
        break;
    case SCHED_CLASS_IDLE:
        rq = &sched.idle_queue;
        break;
    default:
        rq = &sched.normal_queue;
        break;
    }

    spin_lock(&rq->lock);

    t->state = TASK_READY;
    list_add_tail(&t->sched_node, &rq->queue);
    rq->count++;

    spin_unlock(&rq->lock);
}

/*
 * Remove a thread from its run queue
 */
void scheduler_remove_thread(thread_t *t)
{
    if (!t) return;

    run_queue_t *rq;
    switch (t->sched_class) {
    case SCHED_CLASS_RT:
        rq = &sched.rt_queue;
        break;
    case SCHED_CLASS_IDLE:
        rq = &sched.idle_queue;
        break;
    default:
        rq = &sched.normal_queue;
        break;
    }

    spin_lock(&rq->lock);

    if (!list_empty(&t->sched_node)) {
        list_del(&t->sched_node);
        rq->count--;
    }

    spin_unlock(&rq->lock);
}

/*
 * Select the next thread to run (CFS-lite algorithm)
 *
 * Priority order:
 * 1. Realtime queue (round-robin)
 * 2. Normal queue (CFS - lowest vruntime)
 * 3. Idle queue (only when nothing else to run)
 */
static thread_t *pick_next_thread(void)
{
    /* DOS mode: only run the foreground process */
    if (sched.dos_mode && sched.current_process &&
        (sched.current_process->flags & PROC_FLAG_FOREGROUND)) {
        thread_t *fg = sched.current_process->main_thread;
        if (fg && fg->state == TASK_READY)
            return fg;
    }

    /* Check realtime queue first */
    if (sched.rt_queue.count > 0) {
        spin_lock(&sched.rt_queue.lock);
        if (!list_empty(&sched.rt_queue.queue)) {
            struct list_head *node = sched.rt_queue.queue.next;
            thread_t *t = list_entry(node, thread_t, sched_node);
            spin_unlock(&sched.rt_queue.lock);
            return t;
        }
        spin_unlock(&sched.rt_queue.lock);
    }

    /* Check normal queue (CFS - pick lowest vruntime) */
    if (sched.normal_queue.count > 0) {
        spin_lock(&sched.normal_queue.lock);
        if (!list_empty(&sched.normal_queue.queue)) {
            thread_t *best = NULL;
            struct list_head *pos;

            list_for_each(pos, &sched.normal_queue.queue) {
                thread_t *t = list_entry(pos, thread_t, sched_node);
                if (!best || t->vruntime < best->vruntime)
                    best = t;
            }

            spin_unlock(&sched.normal_queue.lock);
            return best;
        }
        spin_unlock(&sched.normal_queue.lock);
    }

    /* Fall back to idle queue */
    if (sched.idle_queue.count > 0) {
        spin_lock(&sched.idle_queue.lock);
        if (!list_empty(&sched.idle_queue.queue)) {
            struct list_head *node = sched.idle_queue.queue.next;
            thread_t *t = list_entry(node, thread_t, sched_node);
            spin_unlock(&sched.idle_queue.lock);
            return t;
        }
        spin_unlock(&sched.idle_queue.lock);
    }

    /* Nothing to run - return current (idle) */
    return sched.current_thread;
}

/*
 * Context switch between two threads
 * Saves current context and restores next context
 */
static void context_switch(thread_t *prev, thread_t *next)
{
    if (prev == next)
        return;

    sched.total_context_switches++;

#if defined(ARCH_X86_64)
    /* Save current register context */
    __asm__ volatile(
        "pushfq\n"
        "pushq %%rax\n"
        "pushq %%rbx\n"
        "pushq %%rcx\n"
        "pushq %%rdx\n"
        "pushq %%rsi\n"
        "pushq %%rdi\n"
        "pushq %%rbp\n"
        "pushq %%r8\n"
        "pushq %%r9\n"
        "pushq %%r10\n"
        "pushq %%r11\n"
        "pushq %%r12\n"
        "pushq %%r13\n"
        "pushq %%r14\n"
        "pushq %%r15\n"
        : : : "memory"
    );

    /* Save stack pointer to prev thread */
    if (prev) {
        __asm__ volatile("movq %%rsp, %0" : "=m"(prev->context.rsp));
    }

    /* Update current thread/process */
    sched.current_thread = next;
    if (next && next->owner_pid >= 0 && next->owner_pid < MAX_PROCESSES)
        sched.current_process = sched.process_table[next->owner_pid];

    /* Restore next thread's stack pointer */
    if (next && next->context.rsp) {
        __asm__ volatile("movq %0, %%rsp" : : "m"(next->context.rsp));
    }

    /* Restore registers */
    __asm__ volatile(
        "popq %%r15\n"
        "popq %%r14\n"
        "popq %%r13\n"
        "popq %%r12\n"
        "popq %%r11\n"
        "popq %%r10\n"
        "popq %%r9\n"
        "popq %%r8\n"
        "popq %%rbp\n"
        "popq %%rdi\n"
        "popq %%rsi\n"
        "popq %%rdx\n"
        "popq %%rcx\n"
        "popq %%rbx\n"
        "popq %%rax\n"
        "popfq\n"
        : : : "memory"
    );

#elif defined(ARCH_ARM64)
    /* ARM64 context switch would be implemented here */
    sched.current_thread = next;
    if (next && next->owner_pid >= 0 && next->owner_pid < MAX_PROCESSES)
        sched.current_process = sched.process_table[next->owner_pid];

#else
    sched.current_thread = next;
#endif
}

/*
 * Main scheduling function - called when a reschedule is needed
 */
void scheduler_schedule(void)
{
    if (!sched.initialized)
        return;

    sched.total_schedules++;

    thread_t *prev = sched.current_thread;
    thread_t *next = pick_next_thread();

    if (!next || next == prev)
        return;

    /* Update previous thread state */
    if (prev) {
        if (prev->state == TASK_RUNNING)
            prev->state = TASK_READY;
        prev->involuntary_switches++;
        prev->context_switches++;
    }

    /* Update next thread */
    next->state = TASK_RUNNING;
    next->last_ran = sched.tick_count;
    next->timeslice = sched.gaming_mode ?
        sched.timeslice_gaming : sched.timeslice_default;
    next->context_switches++;

    /* Perform the context switch */
    context_switch(prev, next);
}

/*
 * Timer tick handler - called every 1ms by the system timer
 */
void scheduler_tick(void)
{
    sched.tick_count++;

    thread_t *current = sched.current_thread;
    if (!current)
        return;

    /* Update runtime statistics */
    current->total_runtime++;

    /* Update virtual runtime (CFS) */
    if (current->sched_class == SCHED_CLASS_NORMAL) {
        uint32_t weight = WEIGHT_FROM_NICE(current->priority);
        if (weight > 0) {
            /* vruntime += (delta_exec * NICE_0_LOAD) / weight */
            /* Simplified: vruntime += 1024 / weight */
            current->vruntime += (1024 + weight - 1) / weight;
        }

        /* Update min_vruntime */
        if (current->vruntime > sched.normal_queue.min_vruntime)
            sched.normal_queue.min_vruntime = current->vruntime;
    }

    /* Decrement timeslice */
    if (current->timeslice > 0)
        current->timeslice--;

    /* Check for sleeping threads that should wake up */
    /* (In a full implementation, this would check a sleep queue) */

    /* Preempt if timeslice expired */
    if (current->timeslice == 0 && current->sched_class != SCHED_CLASS_IDLE) {
        scheduler_schedule();
    }
}

/*
 * Enable/disable gaming mode
 * Gaming mode uses shorter timeslices for lower latency
 */
void scheduler_set_gaming_mode(int enable)
{
    sched.gaming_mode = enable;
    if (enable) {
        kprintf("[SCHED] Gaming mode ENABLED (timeslice=%llums)\n",
                (uint64_t)sched.timeslice_gaming);
    } else {
        kprintf("[SCHED] Gaming mode DISABLED (timeslice=%llums)\n",
                (uint64_t)sched.timeslice_default);
    }
}

/*
 * Enable/disable DOS single-tasking mode
 */
void scheduler_set_dos_mode(int enable)
{
    sched.dos_mode = enable;
    if (enable) {
        kprintf("[SCHED] DOS compatibility mode ENABLED\n");
    } else {
        kprintf("[SCHED] DOS compatibility mode DISABLED\n");
    }
}

/*
 * Sleep current thread for specified milliseconds
 */
void scheduler_sleep(uint64_t ms)
{
    thread_t *current = sched.current_thread;
    if (!current)
        return;

    current->state = TASK_SLEEPING;
    current->sleep_until = sched.tick_count + ms;

    /* Remove from run queue */
    scheduler_remove_thread(current);

    /* Schedule next thread */
    scheduler_schedule();
}

/*
 * Wake up sleeping threads whose timeout has expired
 */
void scheduler_check_sleepers(void)
{
    /* In a full implementation, maintain a separate sleep queue
     * sorted by wake-up time for O(1) check */
    spin_lock(&sched.proc_lock);

    for (uint32_t i = 0; i < MAX_PROCESSES; i++) {
        process_t *proc = sched.process_table[i];
        if (!proc) continue;

        thread_t *t = proc->threads;
        while (t) {
            if (t->state == TASK_SLEEPING && t->sleep_until <= sched.tick_count) {
                t->state = TASK_READY;
                t->sleep_until = 0;
                scheduler_add_thread(t);
            }
            t = t->next;
        }
    }

    spin_unlock(&sched.proc_lock);
}

/*
 * Get scheduler statistics
 */
void scheduler_get_stats(uint64_t *switches, uint64_t *schedules,
                         uint64_t *ticks)
{
    if (switches) *switches = sched.total_context_switches;
    if (schedules) *schedules = sched.total_schedules;
    if (ticks) *ticks = sched.tick_count;
}
