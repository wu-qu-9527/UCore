#include "../../fd.h"
#include "../../address_space.h"
#include "../../kprintf.h"
#include "../../syscall_ids.h"
#include "../../task.h"
#include "../../user_memory.h"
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
    USER_EXCEPTION_EXIT_STATUS = -1,
};

void supervisor_trap_vector(void);

static long sys_write(uintptr_t address, size_t size)
{
    if (size == 0) {
        return 0;
    }
    if (size > LONG_MAX || size - 1 > UINTPTR_MAX - address) {
        return -1;
    }

    const struct address_space *space = task_current_space();
    unsigned char buffer[128];
    size_t written = 0;
    while (written < size) {
        /* 每次只复制当前页的数据，下一页无效时仍能输出本页的有效前缀。 */
        uintptr_t current = address + written;
        size_t page_left = SV39_PAGE_SIZE - (current & (SV39_PAGE_SIZE - 1));
        size_t bytes = size - written;
        if (bytes > sizeof(buffer)) {
            bytes = sizeof(buffer);
        }
        if (bytes > page_left) {
            bytes = page_left;
        }
        if (!copy_from_user(space, buffer, current, bytes)) {
            return written ? (long)written : -1;
        }
        for (size_t i = 0; i < bytes; ++i) {
            if (sbi_console_write_byte(buffer[i]) != 0) {
                return written ? (long)written : -1;
            }
            ++written;
        }
    }
    return (long)written;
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
        switch (frame->a7) {
#ifdef TEST_ABI
        case 0x7fff:
            frame->a0 = frame->a0 == 0x123456789abcdef0UL &&
                        frame->a1 == 0x8000000000000001UL && frame->a2 == 0xfedcba9876543210UL;
            return false;
#endif
        case USER_SYS_CONSOLE_PUTCHAR:
            sbi_console_write_byte((unsigned char)frame->a0);
            frame->a0 = 0;
            return false;
        case USER_SYS_EXIT:
            return true;
        case USER_SYS_FORK:
            frame->a0 = (uintptr_t)task_fork(frame);
            return false;
        case USER_SYS_EXEC:
            frame->a0 = (uintptr_t)task_exec(frame, frame->a0);
            return false;
        case USER_SYS_WAITPID:
            frame->a0 = (uintptr_t)task_waitpid((long)frame->a0, frame->a1);
            return false;
        case USER_SYS_GETPID:
            frame->a0 = task_current_pid();
            return false;
        case USER_SYS_SLEEP:
            frame->a0 = (uintptr_t)task_sleep(frame->a0);
            return false;
        case USER_SYS_YIELD:
            frame->a0 = 0;
            task_yield();
            return false;
        case USER_SYS_SHUTDOWN:
            kprintf("Shutdown.\n");
            sbi_shutdown();
            frame->a0 = (uintptr_t)-1;
            return false;
        case USER_SYS_BRK:
            frame->a0 = address_space_brk(task_current_space(), frame->a0);
            return false;
        case USER_SYS_CLOSE:
            frame->a0 = fd_close(task_files(), (long)frame->a0);
            return false;
        case USER_SYS_WRITE:
            frame->a0 = (uintptr_t)sys_write(frame->a0, frame->a1);
            return false;
        default:
            frame->a0 = (uintptr_t)-1;
            return false;
        }
    }

    unsigned long trap_value;
    asm volatile("csrr %0, stval\n" : "=r"(trap_value));
    if (from_user && (cause & SCAUSE_INTERRUPT) == 0) {
        kprintf("User exception scause=0x%lx sepc=0x%lx stval=0x%lx\n",
                cause, (unsigned long)frame->sepc, trap_value);
        frame->a0 = (uintptr_t)USER_EXCEPTION_EXIT_STATUS;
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
