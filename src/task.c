#include "address_space.h"
#include "arch/riscv/fence.h"
#include "arch/riscv/sbi.h"
#include "arch/riscv/sv39.h"
#include "arch/riscv/task_context.h"
#include "arch/riscv/timer.h"
#include "arch/riscv/trap.h"
#include "arch/riscv/trap_frame.h"
#include "fd.h"
#include "file_io.h"
#include "console.h"
#include "kmalloc.h"
#include "net/net.h"
#include "kprintf.h"
#include "list.h"
#include "memory.h"
#include "task.h"
#include "syscall_abi.h"
#include "user_apps.h"
#include "user_layout.h"
#include "user_memory.h"

#include <stdbool.h>
#include <stddef.h>

enum task_state {
    TASK_READY,
    TASK_RUNNING,
    TASK_SLEEPING,
    TASK_WAITING,
    TASK_INPUT,
    TASK_NET,
    TASK_EXITED,
};

enum {
    TASK_KERNEL_STACK_SIZE = SV39_PAGE_SIZE,
};

struct task {
    struct list_head link;
    struct task *parent;
    int waiting_pid; /* -1 等待任意子进程。 */
    struct trap_frame fork_frame;
    size_t index;
    unsigned long pid;
    char name[NAME_SIZE];
    unsigned char *kernel_stack;
    uint64_t wakeup;
    struct task_context context;
    enum task_state state;
    uintptr_t entry;
    struct address_space space;
    struct fd_table files;
    long exit_status;
};

/* 运行中的任务不在队列中。就绪队列按 FIFO 轮转，睡眠队列按唤醒时间升序排列。 */
static LIST_HEAD(ready);
static LIST_HEAD(sleeping);
static LIST_HEAD(readers);
static LIST_HEAD(net_waiters);
/* 包含阻塞和已退出待回收的任务。进程表索引、PID、页表槽位互相独立。 */
static struct task *tasks[USER_TASK_LIMIT];
static unsigned long next_pid = 1;
static struct task_context manager_context;
static struct task *running_task;

struct fd_table *task_files(void)
{
    return &running_task->files;
}

struct address_space *task_current_space(void)
{
    return running_task ? &running_task->space : NULL;
}

static _Noreturn void task_start(void)
{
    struct task *task = running_task;
    const struct trap_frame *resume = task->fork_frame.sepc ? &task->fork_frame : NULL;
    task->exit_status = user_run(task->entry, USER_STACK_TOP, resume);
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

void task_wait_input(void)
{
    struct task *task = running_task;
    task->state = TASK_INPUT;
    list_add_tail(&task->link, &readers);
    task_switch(&task->context, &manager_context);
}

void task_wait_net(uint64_t deadline)
{
    struct task *task = running_task;
    task->wakeup = deadline;
    task->state = TASK_NET;
    list_add_tail(&task->link, &net_waiters);
    task_switch(&task->context, &manager_context);
}

static uint64_t poll_net(uint64_t wakeup)
{
    if (!net_is_ready()) {
        return wakeup;
    }
    uint64_t now = timer_now();
    unsigned int handled = net_poll(now);

    struct list_head *pos = net_waiters.next;
    while (pos != &net_waiters) {
        struct list_head *next = pos->next;
        struct task *task = list_entry(pos, struct task, link);
        if (handled > 0 || task->wakeup <= now || !net_is_ready()) {
            list_del(&task->link);
            task->state = TASK_READY;
            list_add_tail(&task->link, &ready);
        } else if (task->wakeup < wakeup) {
            wakeup = task->wakeup;
        }
        pos = next;
    }

    uint64_t poll = now + QEMU_VIRT_TIMEBASE_HZ / 100;
    return poll < wakeup ? poll : wakeup;
}

/* 只在有读者时轮询。无输入时把下一次检查并入睡眠和时间片的截止时间。 */
static uint64_t poll_input(uint64_t wakeup)
{
    if (list_empty(&readers)) {
        return wakeup;
    }
    const unsigned char *data;
    if (console_peek(&data) != 0) {
        struct task *reader = list_entry(readers.next, struct task, link);
        list_del(&reader->link);
        reader->state = TASK_READY;
        list_add_tail(&reader->link, &ready);
        return wakeup;
    }
    uint64_t poll = timer_now() + QEMU_VIRT_TIMEBASE_HZ / 100;
    return poll < wakeup ? poll : wakeup;
}

unsigned long task_current_pid(void)
{
    return running_task->pid;
}

long task_nanosleep(uintptr_t request)
{
    struct user_timespec time;
    if (!copy_from_user(task_current_space(), &time, request, sizeof(time))) {
        return -EFAULT;
    }
    if (time.tv_sec < 0 || time.tv_nsec < 0 || time.tv_nsec >= 1000000000) {
        return -EINVAL;
    }
    if (!time.tv_sec && !time.tv_nsec) {
        return 0;
    }
    /* 不足一个计数周期的部分向上取整，UINT64_MAX 留给禁用定时器。 */
    uint64_t now = timer_now();
    uint64_t fraction = ((uint64_t)time.tv_nsec * QEMU_VIRT_TIMEBASE_HZ + 999999999) / 1000000000;
    if (fraction >= UINT64_MAX - now ||
        (uint64_t)time.tv_sec > (UINT64_MAX - now - fraction - 1) / QEMU_VIRT_TIMEBASE_HZ) {
        return -EINVAL;
    }
    struct task *task = running_task;
    task->wakeup = now + (uint64_t)time.tv_sec * QEMU_VIRT_TIMEBASE_HZ + fraction;
    task->state = TASK_SLEEPING;
    task_switch(&task->context, &manager_context);
    return 0;
}

/* 退出时先关闭描述符，归还页表、数据页和内核栈。父进程读取状态后才释放控制块。 */
static void release_resources(struct task *task)
{
    fd_close_all(&task->files);
    address_space_destroy(&task->space);
    kfree(task->kernel_stack);
    task->kernel_stack = NULL;
}

static void reap_task(struct task *task)
{
    tasks[task->index] = NULL;
    kfree(task);
}

static struct task *allocate_task(const char *name)
{
    size_t index = 0;
    while (index < USER_TASK_LIMIT && tasks[index] != NULL) {
        ++index;
    }
    if (index == USER_TASK_LIMIT) {
        return NULL;
    }
    struct task *task = kmalloc(sizeof(*task));
    if (task == NULL) {
        return NULL;
    }
    *task = (struct task){
        .index = index,
        .kernel_stack = kmalloc(TASK_KERNEL_STACK_SIZE),
        .state = TASK_READY,
    };
    if (task->kernel_stack == NULL) {
        kfree(task);
        return NULL;
    }
    memcpy(task->name, name, strlen(name) + 1);
    task->context.ra = (uintptr_t)task_start;
    task->context.sp = (uintptr_t)(task->kernel_stack + TASK_KERNEL_STACK_SIZE);
    return task;
}

static void start_task(struct task *task)
{
    riscv_fence_i();
    task->pid = next_pid++;
    tasks[task->index] = task;
    list_add_tail(&task->link, &ready);
}

static bool task_create(const struct user_app *app)
{
    struct user_image image;
    if (!user_app_parse(app, &image)) {
        return false;
    }
    struct task *task = allocate_task(app->name);
    if (task == NULL) {
        return false;
    }
    if (!fd_install_console(&task->files) ||
        !address_space_init(&task->space, sv39_free_slot(), &image)) {
        release_resources(task);
        kfree(task);
        return false;
    }
    task->entry = image.entry;
    start_task(task);
    kprintf("Loaded user ELF: %s entry=0x%lx segments=%lu pages=%lu\n",
            app->name, (unsigned long)image.entry, (unsigned long)image.segment_count,
            (unsigned long)task->space.image_page_count);
    return true;
}

long task_fork(const struct trap_frame *frame)
{
    struct task *child = allocate_task(running_task->name);
    if (child == NULL) {
        return -EAGAIN;
    }
    if (!address_space_clone(&child->space, &running_task->space)) {
        release_resources(child);
        kfree(child);
        return -ENOMEM;
    }
    /* 克隆成功后才增加引用，后续发布任务不再分配资源。 */
    fd_inherit(&child->files, &running_task->files);
    child->parent = running_task;
    /* trap_handle 已跳过 ecall。父子从同一条指令继续，只有返回值不同。 */
    child->fork_frame = *frame;
    child->fork_frame.a0 = 0;
    start_task(child);
    return (long)child->pid;
}

static int parse_executable(const char *name, struct user_image *image)
{
    if (!embedded_exec) {
        return disk_image_parse(name, image);
    }
    for (size_t i = 0; user_apps[i].name; ++i) {
        if (!memcmp(name, user_apps[i].name, strlen(user_apps[i].name) + 1)) {
            return user_app_parse(&user_apps[i], image) ? 0 : -ENOEXEC;
        }
    }
    return -ENOENT;
}

long task_exec(struct trap_frame *frame, uintptr_t name)
{
    char filename[NAME_SIZE];
    struct user_image image;
    struct address_space replacement = {0};
    int error = copy_user_name(&running_task->space, filename, name);
    if (error) {
        return error;
    }
    error = parse_executable(filename, &image);
    if (error) {
        return error;
    }
    if (!address_space_init(&replacement, sv39_free_slot(), &image)) {
        return -ENOMEM;
    }

    /* 切换后仍在共享的内核栈上。保留 fd 表、PID 和亲属关系，重置用户寄存器。 */
    struct task *task = running_task;
    if (!sv39_enable(replacement.root)) {
        /* 无法确认当前页表时不能释放它，也不能返回用户态。 */
        if (!sv39_enable(task->space.root)) {
            kprintf("Failed to restore address space after exec\n");
            sbi_shutdown();
            for (;;) {
                asm volatile("wfi");
            }
        }
        address_space_destroy(&replacement);
        return -EIO;
    }
    riscv_fence_i();
    address_space_destroy(&task->space);
    task->space = replacement;
    memcpy(task->name, filename, strlen(filename) + 1);
    task->entry = image.entry;
    *frame = (struct trap_frame){
        .sepc = image.entry,
        .sp = USER_STACK_TOP,
        .sstatus = frame->sstatus,
    };
    return 0;
}

long task_wait4(int pid, uintptr_t status, int options)
{
    if ((pid <= 0 && pid != -1) || (options & ~WNOHANG)) {
        return -EINVAL;
    }
    struct task *parent = running_task;
    for (;;) {
        bool found = false;
        for (size_t i = 0; i < USER_TASK_LIMIT; ++i) {
            struct task *child = tasks[i];
            if (!child || child->parent != parent || (pid != -1 && child->pid != (unsigned int)pid)) {
                continue;
            }
            found = true;
            if (child->state != TASK_EXITED) {
                continue;
            }
            /* Linux wait 状态是 32 位。正常退出码在高字节，异常终止记录信号号。 */
            int code = child->exit_status < 0 ? -child->exit_status : child->exit_status << 8;
            if (status && !copy_to_user(&parent->space, status, &code, sizeof(code))) {
                return -EFAULT; /* 保留退出记录供重试。 */
            }
            long result = child->pid;
            reap_task(child);
            return result;
        }
        if (!found) {
            return -ECHILD;
        }
        if (options & WNOHANG) {
            return 0;
        }
        parent->waiting_pid = pid;
        parent->state = TASK_WAITING;
        task_switch(&parent->context, &manager_context);
    }
}

static void finish_task(struct task *task)
{
    kprintf("U-mode %s exited with status %ld\n", task->name,
            task->exit_status < 0 ? -1L : task->exit_status);
    release_resources(task);
    /* 没有 init 进程，孤儿退出时由管理器直接回收。 */
    for (size_t i = 0; i < USER_TASK_LIMIT; ++i) {
        struct task *child = tasks[i];
        if (child != NULL && child->parent == task) {
            child->parent = NULL;
            if (child->state == TASK_EXITED) {
                reap_task(child);
            }
        }
    }
    struct task *parent = task->parent;
    if (parent == NULL) {
        reap_task(task);
    } else if (parent->state == TASK_WAITING &&
               (parent->waiting_pid == -1 || parent->waiting_pid == (int)task->pid)) {
        parent->waiting_pid = 0;
        parent->state = TASK_READY;
        list_add_tail(&parent->link, &ready);
    }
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

void task_manager_run(uintptr_t kernel_root)
{
    for (size_t i = 0; user_apps[i].name != NULL; ++i) {
        if (!task_create(&user_apps[i])) {
            kprintf("Failed to create task: %s\n", user_apps[i].name);
            goto cleanup;
        }
    }

    while (!list_empty(&ready) || !list_empty(&sleeping) ||
           !list_empty(&readers) || !list_empty(&net_waiters)) {
        uint64_t wakeup = poll_net(poll_input(wake_sleepers()));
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
            finish_task(task);
        } else if (task->state == TASK_SLEEPING) {
            enqueue_sleeping(task);
        } else if (task->state == TASK_READY) {
            /* 若本次抢占由睡眠到期触发，唤醒的任务要排在被抢占任务之前。 */
            wake_sleepers();
            list_add_tail(&task->link, &ready);
        }
    }

cleanup:
    list_init(&ready);
    list_init(&sleeping);
    list_init(&readers);
    list_init(&net_waiters);
    for (size_t i = 0; i < USER_TASK_LIMIT; ++i) {
        if (tasks[i] != NULL) {
            release_resources(tasks[i]);
            reap_task(tasks[i]);
        }
    }
}
