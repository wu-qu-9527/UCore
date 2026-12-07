#include "arch/riscv/task_context.h"
#include "arch/riscv/timer.h"
#include "arch/riscv/trap.h"
#include "kprintf.h"
#include "task.h"
#include "user_apps.h"

enum task_state {
    TASK_READY,
    TASK_RUNNING,
    TASK_EXITED,
};

enum {
    TASK_KERNEL_STACK_SIZE = 4096,
};

struct task {
    struct task_context context;
    enum task_state state;
    uintptr_t entry;
    uintptr_t user_stack_top;
    long exit_status;
};

static struct task tasks[USER_STACK_COUNT];
static _Alignas(16) unsigned char kernel_stacks[USER_STACK_COUNT][TASK_KERNEL_STACK_SIZE];
static struct task_context manager_context;
static struct task *running_task;

static _Noreturn void task_start(void)
{
    struct task *task = running_task;
    task->exit_status = user_run(task->entry, task->user_stack_top);
    task->state = TASK_EXITED;
    task_switch(&task->context, &manager_context);

    /* An exited task has no continuation that the manager can schedule. */
    for (;;) {
        asm volatile("wfi");
    }
}

void task_yield(void)
{
    struct task *task = running_task;
    task->state = TASK_READY;
    task_switch(&task->context, &manager_context);
}

void task_manager_run(void)
{
    size_t remaining = USER_STACK_COUNT;
    for (size_t i = 0; remaining != 0; i = (i + 1) % USER_STACK_COUNT) {
        const struct user_app *app = &user_apps[i];
        struct task *task = &tasks[i];
        if (task->state != TASK_READY) {
            continue;
        }

        /* Resuming a suspended task also needs its code in the shared window. */
        uintptr_t entry = user_app_load(app);
        if (entry == 0) {
            kprintf("Failed to load user ELF: %s\n", app->name);
            return;
        }
        if (task->entry == 0) {
            for (size_t offset = 0; offset < USER_STACK_SIZE; ++offset) {
                user_stacks[i][offset] = 0;
            }
            task->entry = entry;
            task->user_stack_top = USER_STACK_BASE + (i + 1) * USER_STACK_SIZE;
            task->context.ra = (uintptr_t)task_start;
            task->context.sp = (uintptr_t)(kernel_stacks[i] + TASK_KERNEL_STACK_SIZE);
        }

        long timer_status = timer_start_slice();
        if (timer_status != 0) {
            kprintf("Failed to arm user time slice: %ld\n", timer_status);
            return;
        }

        task->state = TASK_RUNNING;
        running_task = task;
        task_switch(&manager_context, &task->context);
        timer_stop_slice();
        running_task = NULL;
        if (task->state == TASK_EXITED) {
            --remaining;
            kprintf("U-mode %s exited with status %ld\n", app->name, task->exit_status);
        }
    }
}
