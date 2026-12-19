#include "sbi.h"
#include "timer.h"

enum {
    SSTATUS_SIE = 1 << 1,
    SIE_STIE = 1 << 5,
    /* The timebase is in ticks per second. One hundredth of a second is 10 ms. */
    SLICE_TICKS = QEMU_VIRT_TIMEBASE_HZ / 100,
};

static uint64_t slice_deadline;
static uint64_t wait_deadline;
/* S 态定时器中断置位，调度器在等待循环中读取。 */
static volatile bool wait_expired;

uint64_t timer_now(void)
{
    uint64_t now;
    /* Read the time counter in the same units as the SBI timer deadline. */
    asm volatile("rdtime %0\n" : "=r"(now));
    return now;
}

/* 先设置截止时间，成功后才启用定时器中断源。 */
static long start_timer(uint64_t deadline)
{
    long status = sbi_set_timer(deadline);
    if (status == 0) {
        asm volatile("csrs sie, %0\n" :: "r"(SIE_STIE) : "memory");
    }
    return status;
}

static void mask_timer_interrupt(void)
{
    /* Clear sie.STIE to mask the supervisor timer source. */
    asm volatile("csrc sie, %0\n" :: "r"(SIE_STIE) : "memory");
}

long timer_start_slice(uint64_t wakeup)
{
    uint64_t now = timer_now();
    if (SLICE_TICKS >= UINT64_MAX - now) {
        return -1;
    }
    slice_deadline = now + SLICE_TICKS;
    if (wakeup < slice_deadline) {
        slice_deadline = wakeup;
    }
    return start_timer(slice_deadline);
}

bool timer_slice_expired(void)
{
    return timer_now() >= slice_deadline;
}

void timer_stop_slice(void)
{
    mask_timer_interrupt();
}

void timer_handle_interrupt(void)
{
    /* 重设定时器后旧中断可能短暂挂起，只有真正到期才能结束等待。 */
    if (timer_now() >= wait_deadline) {
        mask_timer_interrupt();
        wait_expired = true;
    }
}

long timer_wait_until(uint64_t deadline)
{
    if (deadline == UINT64_MAX) {
        return -1;
    }
    if (deadline <= timer_now()) {
        return 0;
    }

    unsigned long previous_status;

    /* csrrc saves the old sstatus and clears sstatus.SIE in one instruction. */
    asm volatile("csrrc %0, sstatus, %1\n" : "=r"(previous_status) : "r"(SSTATUS_SIE) : "memory");

    wait_deadline = deadline;
    wait_expired = false;
    long status = start_timer(deadline);
    if (status == 0) {
        while (!wait_expired) {
            /*
             * Keep SIE clear from the loop check through wfi to avoid a lost wakeup.
             * With STIE set, a pending timer can wake wfi while SIE is clear.
             * csrsi sets SIE so the pending interrupt can be taken.
             * csrci clears SIE again before the loop rechecks the timer state.
             */
            asm volatile("wfi\n\t"
                         "csrsi sstatus, %0\n\t"
                         "csrci sstatus, %0\n"
                         :: "i"(SSTATUS_SIE) : "memory");
        }

        /* 中断处理函数已关闭 STIE，清除仍挂起的定时器中断。 */
        status = sbi_set_timer(UINT64_MAX);
    }

    /* Restore the saved SIE setting by setting that bit only if it was set on entry. */
    asm volatile("csrs sstatus, %0\n" :: "r"(previous_status & SSTATUS_SIE) : "memory");
    return status;
}
