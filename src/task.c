#include "address_space.h"
#include "arch/riscv/fence.h"
#include "arch/riscv/sv39.h"
#include "arch/riscv/task_context.h"
#include "arch/riscv/timer.h"
#include "arch/riscv/trap.h"
#include "kmalloc.h"
#include "kprintf.h"
#include "task.h"
#include "user_apps.h"
#include "user_layout.h"

#include <stdbool.h>
#include <stddef.h>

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
    struct address_space space;
    long exit_status;
};

static _Alignas(16) unsigned char kernel_stacks[USER_TASK_COUNT][TASK_KERNEL_STACK_SIZE];
static struct task_context manager_context;
static struct task *running_task;

struct address_space *task_current_space(void)
{
    return running_task ? &running_task->space : NULL;
}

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

static bool task_init_all(struct task **tasks)
{
    for (size_t i = 0; i < USER_TASK_COUNT; ++i) {
        const struct user_app *app = &user_apps[i];
        struct user_image image;
        if (!user_app_parse(app, &image)) {
            kprintf("Failed to parse user ELF: %s\n", app->name);
            return false;
        }
        struct task *task = kmalloc(sizeof(*task));
        if (task == NULL) {
            kprintf("Failed to allocate task: %s\n", app->name);
            return false;
        }
        *task = (struct task){0};
        tasks[i] = task;
        if (!address_space_init(&task->space, i, &image)) {
            kprintf("Failed to initialize user address space: %s\n", app->name);
            return false;
        }
        riscv_fence_i();
        kprintf("Loaded user ELF: %s entry=0x%lx segments=%lu pages=%lu\n",
                app->name, (unsigned long)image.entry, (unsigned long)image.segment_count,
                (unsigned long)task->space.image_page_count);
        task->entry = image.entry;
        task->context.ra = (uintptr_t)task_start;
        task->context.sp = (uintptr_t)(kernel_stacks[i] + TASK_KERNEL_STACK_SIZE);
        task->state = TASK_READY;
    }
    return true;
}

/* 仅在任务未运行且已切回内核页表时回收。 */
static void task_destroy(struct task *task)
{
    address_space_destroy(&task->space);
    kfree(task);
}

void task_manager_run(uintptr_t kernel_root)
{
    struct task *tasks[USER_TASK_COUNT] = {0};
    if (!task_init_all(tasks)) {
        goto release_tasks;
    }

    size_t remaining = USER_TASK_COUNT;
    for (size_t i = 0; remaining != 0; i = (i + 1) % USER_TASK_COUNT) {
        const struct user_app *app = &user_apps[i];
        struct task *task = tasks[i];
        if (task == NULL || task->state != TASK_READY) {
            continue;
        }

        long timer_status = timer_start_slice();
        if (timer_status != 0) {
            kprintf("Failed to arm user time slice: %ld\n", timer_status);
            break;
        }
        const bool active = sv39_enable(task->space.root) != 0;
        if (active) {
            task->state = TASK_RUNNING;
            running_task = task;
            task_switch(&manager_context, &task->context);
        }
        timer_stop_slice();
        running_task = NULL;
        if (sv39_enable(kernel_root) == 0) {
            kprintf("Failed to restore kernel page table\n");
            return;
        }
        if (!active) {
            kprintf("Failed to activate user page table: %s\n", app->name);
            break;
        }
        if (task->state == TASK_EXITED) {
            kprintf("U-mode %s exited with status %ld\n", app->name, task->exit_status);
            task_destroy(task);
            tasks[i] = NULL;
            --remaining;
        }
    }

release_tasks:
    for (size_t i = 0; i < USER_TASK_COUNT; ++i) {
        if (tasks[i] != NULL) {
            task_destroy(tasks[i]);
        }
    }
}
