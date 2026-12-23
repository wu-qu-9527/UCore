#include "../../fd.h"
#include "../../address_space.h"
#include "../../kprintf.h"
#include "../../syscall_ids.h"
#include "../../syscall_abi.h"
#include "../../user_memory.h"
#include "../../task.h"
#include "../../file_io.h"
#include "../../net_socket.h"
#include "sbi.h"
#include "sv39.h"
#include "timer.h"
#include "trap.h"
#include "trap_frame.h"

#include <limits.h>
#include <stdbool.h>

/* On RV64, bit 63 of scause distinguishes interrupts from exceptions. */
#define SCAUSE_INTERRUPT (1UL << 63)

enum {
    STVEC_MODE_VECTORED = 1,
    SCAUSE_SUPERVISOR_TIMER = 5,
    SCAUSE_USER_ECALL = 8,
};

void supervisor_trap_vector(void);

/* UCore 尚无参数栈和环境变量。只接受空向量，避免默默丢弃参数。 */
static long check_empty_vector(uintptr_t address)
{
    uintptr_t first;
    if (!address) {
        return 0;
    }
    if (!copy_from_user(task_current_space(), &first, address, sizeof(first))) {
        return -EFAULT;
    }
    return first ? -E2BIG : 0;
}

static long sys_execve(struct trap_frame *frame)
{
    long error = check_empty_vector(frame->a1);
    if (!error) {
        error = check_empty_vector(frame->a2);
    }
    return error ? error : task_exec(frame, frame->a0);
}

static long sys_reboot(unsigned int magic1, unsigned int magic2, unsigned int command)
{
    if (magic1 != LINUX_REBOOT_MAGIC1 || magic2 != LINUX_REBOOT_MAGIC2 ||
        command != LINUX_REBOOT_CMD_POWER_OFF) {
        return -EINVAL;
    }
    kprintf("Shutdown.\n");
    sbi_shutdown();
    return -EIO;
}

static long dispatch_syscall(struct trap_frame *frame)
{
    switch (frame->a7) {
#ifdef TEST_ABI
    case 0x7fff:
        return frame->a0 == 0x123456789abcdef0UL && frame->a1 == 0x8000000000000001UL &&
               frame->a2 == 0xfedcba9876543210UL && frame->a3 == 0xa300000000000003UL &&
               frame->a4 == 0xa400000000000004UL && frame->a5 == 0xa500000000000005UL;
#endif
    case USER_SYS_CLONE:
        /* 仅支持 fork 语义，父子使用独立地址空间，子进程沿用复制的栈。 */
        if (frame->a0 != SIGCHLD || frame->a1 || frame->a2 || frame->a3 || frame->a4) {
            return -EINVAL;
        }
        return task_fork(frame);
    case USER_SYS_EXECVE:
        return sys_execve(frame);
    case USER_SYS_WAIT4:
        if (frame->a3) {
            return -EINVAL; /* 尚未收集 rusage。 */
        }
        return task_wait4((int)frame->a0, frame->a1, (int)frame->a2);
    case USER_SYS_GETPID:
        return task_current_pid();
    case USER_SYS_NANOSLEEP:
        /* 当前没有信号中断睡眠，成功时不改写剩余时间。 */
        return task_nanosleep(frame->a0);
    case USER_SYS_SCHED_YIELD:
        frame->a0 = 0;
        task_yield();
        return 0;
    case USER_SYS_REBOOT:
        return sys_reboot(frame->a0, frame->a1, frame->a2);
    case USER_SYS_BRK:
        return address_space_brk(task_current_space(), frame->a0);
    case USER_SYS_GETCWD:
        return sys_getcwd(frame->a0, (unsigned int)frame->a1);
    case USER_SYS_GETDENTS64:
        return sys_getdents64((int)frame->a0, frame->a1, (unsigned int)frame->a2);
    case USER_SYS_OPENAT:
        return sys_openat((int)frame->a0, frame->a1, frame->a2, frame->a3);
    case USER_SYS_CLOSE:
        return fd_close(task_files(), (int)frame->a0) ? -EBADF : 0;
    case UCORE_SYS_SKIP_LF:
        return sys_skip_lf((int)frame->a0);
    case USER_SYS_READ:
        return sys_read((int)frame->a0, frame->a1, frame->a2);
    case USER_SYS_WRITE:
        return sys_write((int)frame->a0, frame->a1, frame->a2);
    case USER_SYS_SOCKET:
        return sys_socket((int)frame->a0, (int)frame->a1, (int)frame->a2);
    case USER_SYS_BIND:
        return sys_bind((long)frame->a0, frame->a1, (unsigned int)frame->a2);
    case USER_SYS_SENDTO:
        return sys_sendto((long)frame->a0, frame->a1, frame->a2, (unsigned int)frame->a3,
                          frame->a4, (unsigned int)frame->a5);
    case USER_SYS_RECVFROM:
        return sys_recvfrom((long)frame->a0, frame->a1, frame->a2, (unsigned int)frame->a3,
                            frame->a4, frame->a5);
    case USER_SYS_SETSOCKOPT:
        return sys_setsockopt((long)frame->a0, (int)frame->a1, (int)frame->a2,
                              frame->a3, (unsigned int)frame->a4);
    default:
        return -ENOSYS;
    }
}

/* Return true to end user_run() with the status stored in frame->a0. */
bool trap_handle(struct trap_frame *frame)
{
    const bool from_user = (frame->sstatus & SSTATUS_SPP) == 0;
    unsigned long cause;
    asm volatile("csrr %0, scause\n" : "=r"(cause));
    if (cause == (SCAUSE_INTERRUPT | SCAUSE_SUPERVISOR_TIMER)) {
        /*
         * SPP records where the interrupt arrived. S-mode handles kernel timer
         * waits. From U-mode, check the slice deadline before preempting because
         * an interrupt can remain pending briefly after the timer is rearmed.
         */
        if (!from_user) {
            timer_handle_interrupt();
        } else if (timer_slice_expired()) {
            task_yield();
        }
        return false;
    }

    if (from_user && cause == SCAUSE_USER_ECALL) {
        /* ecall is a 32-bit instruction. Resume at the following instruction. */
        frame->sepc += 4;
        if (frame->a7 == USER_SYS_EXIT || frame->a7 == USER_SYS_EXIT_GROUP) {
            /* 每个进程只有一个线程。wait4 在回收时编码低 8 位退出码。 */
            frame->a0 &= 0xff;
            return true;
        }
        frame->a0 = (uintptr_t)dispatch_syscall(frame);
        return false;
    }

    unsigned long trap_value;
    asm volatile("csrr %0, stval\n" : "=r"(trap_value));
    if (from_user && (cause & SCAUSE_INTERRUPT) == 0) {
        kprintf("User exception scause=0x%lx sepc=0x%lx stval=0x%lx\n",
                cause, (unsigned long)frame->sepc, trap_value);
        /* 只对等待者报告对应信号，当前不提供用户态信号处理器。 */
        int signal = cause == 2 ? SIGILL : cause == 3 ? SIGTRAP : SIGSEGV;
        frame->a0 = (uintptr_t)-signal;
        return true;
    }

    kprintf("Unexpected supervisor trap scause=0x%lx sepc=0x%lx stval=0x%lx\n",
            cause, (unsigned long)frame->sepc, trap_value);
    sbi_shutdown();
    /* If firmware returns, park this hart in a wait-for-interrupt loop. */
    for (;;) {
        asm volatile("wfi\n");
    }
}

void trap_init(void)
{
    const uintptr_t stvec = (uintptr_t)supervisor_trap_vector | STVEC_MODE_VECTORED;

    asm volatile("csrw sscratch, zero\n\t"
                 "csrw stvec, %0\n" :: "r"(stvec) : "memory");
}
