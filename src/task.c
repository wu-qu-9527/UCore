#include "arch/riscv/sv39.h"
#include "arch/riscv/task_context.h"
#include "arch/riscv/timer.h"
#include "arch/riscv/trap.h"
#include "kprintf.h"
#include "task.h"
#include "user_apps.h"
#include "user_layout.h"

#include <stdbool.h>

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
    uintptr_t page_table_root;
    long exit_status;
};

static struct task tasks[USER_TASK_COUNT];
static _Alignas(16) unsigned char kernel_stacks[USER_TASK_COUNT][TASK_KERNEL_STACK_SIZE];
static _Alignas(SV39_PAGE_SIZE) unsigned char user_code[USER_TASK_COUNT][USER_CODE_SIZE];
static _Alignas(SV39_PAGE_SIZE) unsigned char user_stacks[USER_TASK_COUNT][USER_STACK_SIZE];
static struct task_context manager_context;
static struct task *running_task;

static _Noreturn void task_start(void)
{
    struct task *task = running_task;
    task->exit_status = user_run(task->entry, USER_STACK_TOP);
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

static bool task_init_all(void)
{
    for (size_t i = 0; i < USER_TASK_COUNT; ++i) {
        const struct user_app *app = &user_apps[i];
        struct task *task = &tasks[i];

        uintptr_t entry = user_app_load(app, user_code[i]);
        if (entry == 0) {
            kprintf("Failed to load user ELF: %s\n", app->name);
            return false;
        }
        for (size_t offset = 0; offset < USER_STACK_SIZE; ++offset) {
            user_stacks[i][offset] = 0;
        }
        task->entry = entry;
        task->page_table_root = sv39_init_user(i, (uintptr_t)user_code[i], (uintptr_t)user_stacks[i]);
        task->context.ra = (uintptr_t)task_start;
        task->context.sp = (uintptr_t)(kernel_stacks[i] + TASK_KERNEL_STACK_SIZE);
        task->state = TASK_READY;
    }
    return true;
}

void task_manager_run(uintptr_t kernel_root)
{
    if (!task_init_all()) {
        return;
    }

    size_t remaining = USER_TASK_COUNT;
    for (size_t i = 0; remaining != 0; i = (i + 1) % USER_TASK_COUNT) {
        const struct user_app *app = &user_apps[i];
        struct task *task = &tasks[i];
        if (task->state != TASK_READY) {
            continue;
        }

        long timer_status = timer_start_slice();
        if (timer_status != 0) {
            kprintf("Failed to arm user time slice: %ld\n", timer_status);
            return;
        }
        if (sv39_enable(task->page_table_root) == 0) {
            timer_stop_slice();
            kprintf("Failed to activate user page table: %s\n", app->name);
            return;
        }

        task->state = TASK_RUNNING;
        running_task = task;
        task_switch(&manager_context, &task->context);
        timer_stop_slice();
        running_task = NULL;
        if (sv39_enable(kernel_root) == 0) {
            kprintf("Failed to restore kernel page table\n");
            return;
        }
        if (task->state == TASK_EXITED) {
            --remaining;
            kprintf("U-mode %s exited with status %ld\n", app->name, task->exit_status);
        }
    }
}
