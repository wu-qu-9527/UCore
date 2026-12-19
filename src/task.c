#include "address_space.h"
#include "arch/riscv/fence.h"
#include "arch/riscv/sv39.h"
#include "arch/riscv/task_context.h"
#include "arch/riscv/timer.h"
#include "arch/riscv/trap.h"
#include "kmalloc.h"
#include "kprintf.h"
#include "list.h"
#include "task.h"
#include "user_apps.h"
#include "user_layout.h"

#include <stdbool.h>
#include <stddef.h>

enum task_state {
    TASK_READY,
    TASK_RUNNING,
    TASK_SLEEPING,
    TASK_EXITED,
};

enum {
    TASK_KERNEL_STACK_SIZE = SV39_PAGE_SIZE,
};

struct task {
    struct list_head link;
    unsigned long pid;
    const char *name;
    unsigned char *kernel_stack;
    uint64_t wakeup;
    struct task_context context;
    enum task_state state;
    uintptr_t entry;
    struct address_space space;
    long exit_status;
};

/* 运行中的任务不在队列中。就绪队列按 FIFO 轮转，睡眠队列按唤醒时间升序排列。 */
static LIST_HEAD(ready);
static LIST_HEAD(sleeping);
static unsigned long next_pid = 1;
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

unsigned long task_current_pid(void)
{
    return running_task->pid;
}

long task_sleep(uint64_t seconds)
{
    if (seconds == 0) {
        return 0;
    }
    uint64_t now = timer_now();
    /* UINT64_MAX 保留给禁用定时器，同时检查乘法和加法溢出。 */
    if (now == UINT64_MAX || seconds > (UINT64_MAX - now - 1) / QEMU_VIRT_TIMEBASE_HZ) {
        return -1;
    }
    struct task *task = running_task;
    task->wakeup = now + seconds * QEMU_VIRT_TIMEBASE_HZ;
    task->state = TASK_SLEEPING;
    task_switch(&task->context, &manager_context);
    return 0;
}

/* 仅在任务未运行且已切回内核页表时回收。 */
static void task_destroy(struct task *task)
{
    address_space_destroy(&task->space);
    kfree(task->kernel_stack);
    kfree(task);
}

static bool task_create(const struct user_app *app, size_t slot)
{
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
    *task = (struct task){
        .kernel_stack = kmalloc(TASK_KERNEL_STACK_SIZE),
        .entry = image.entry,
        .name = app->name,
        .state = TASK_READY,
    };
    if (task->kernel_stack == NULL || !address_space_init(&task->space, slot, &image)) {
        kprintf("Failed to initialize task: %s\n", app->name);
        task_destroy(task);
        return false;
    }
    riscv_fence_i();
    task->pid = next_pid++;
    task->context.ra = (uintptr_t)task_start;
    task->context.sp = (uintptr_t)(task->kernel_stack + TASK_KERNEL_STACK_SIZE);
    list_add_tail(&task->link, &ready);
    kprintf("Loaded user ELF: %s entry=0x%lx segments=%lu pages=%lu\n",
            app->name, (unsigned long)image.entry, (unsigned long)image.segment_count,
            (unsigned long)task->space.image_page_count);
    return true;
}

static void enqueue_sleeping(struct task *task)
{
    struct list_head *pos;
    list_for_each(pos, &sleeping) {
        struct task *other = list_entry(pos, struct task, link);
        if (task->wakeup < other->wakeup) {
            break;
        }
    }
    list_insert_between(&task->link, pos->prev, pos);
}

/* 把已到期的任务移至就绪队尾，返回下一次需要唤醒的时刻。 */
static uint64_t wake_sleepers(void)
{
    uint64_t now = timer_now();
    while (!list_empty(&sleeping)) {
        struct task *task = list_entry(sleeping.next, struct task, link);
        if (task->wakeup > now) {
            return task->wakeup;
        }
        list_del(&task->link);
        task->state = TASK_READY;
        list_add_tail(&task->link, &ready);
    }
    return UINT64_MAX;
}

static void destroy_queue(struct list_head *queue)
{
    while (!list_empty(queue)) {
        struct task *task = list_entry(queue->next, struct task, link);
        list_del(&task->link);
        task_destroy(task);
    }
}

void task_manager_run(uintptr_t kernel_root)
{
    for (size_t i = 0; i < USER_TASK_COUNT; ++i) {
        if (!task_create(&user_apps[i], i)) {
            goto cleanup;
        }
    }

    while (!list_empty(&ready) || !list_empty(&sleeping)) {
        uint64_t wakeup = wake_sleepers();
        if (list_empty(&ready)) {
            if (timer_wait_until(wakeup) != 0) {
                kprintf("Failed to wait for sleeping tasks\n");
                break;
            }
            continue;
        }

        struct task *task = list_entry(ready.next, struct task, link);
        long timer_status = timer_start_slice(wakeup);
        if (timer_status != 0) {
            kprintf("Failed to arm user time slice: %ld\n", timer_status);
            break;
        }
        const bool active = sv39_enable(task->space.root) != 0;
        if (active) {
            list_del(&task->link);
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
            kprintf("Failed to activate user page table: %s\n", task->name);
            break;
        }

        if (task->state == TASK_EXITED) {
            kprintf("U-mode %s exited with status %ld\n", task->name, task->exit_status);
            task_destroy(task);
        } else if (task->state == TASK_SLEEPING) {
            enqueue_sleeping(task);
        } else {
            /* 若本次抢占由睡眠到期触发，唤醒的任务要排在被抢占任务之前。 */
            wake_sleepers();
            list_add_tail(&task->link, &ready);
        }
    }

cleanup:
    destroy_queue(&ready);
    destroy_queue(&sleeping);
}
