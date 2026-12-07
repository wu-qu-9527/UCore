#include "../../kprintf.h"
#include "sbi.h"
#include "timer.h"

enum {
    SSTATUS_SIE = 1 << 1,
    SIE_STIE = 1 << 5,
};

static struct {
    uint64_t interval;
    uint64_t deadline;
    unsigned int limit;
    volatile unsigned int ticks;
    volatile long status;
} timer;

static uint64_t read_time(void)
{
    uint64_t now;
    /* Read the time counter in the same units as the SBI timer deadline. */
    asm volatile("rdtime %0\n" : "=r"(now));
    return now;
}

static void arm_timer(uint64_t now)
{
    timer.deadline = now + timer.interval;
    timer.status = sbi_set_timer(timer.deadline);
}

static void mask_timer_interrupt(void)
{
    /* Clear sie.STIE to mask the supervisor timer source. */
    asm volatile("csrc sie, %0\n" :: "r"(SIE_STIE) : "memory");
}

void timer_handle_interrupt(void)
{
    uint64_t now = read_time();
    /* A pending timer interrupt can remain visible briefly after rearming. */
    if (now < timer.deadline) {
        return;
    }

    unsigned int tick = ++timer.ticks;
    if (tick < timer.limit) {
        arm_timer(now);
    }
    if (tick == timer.limit || timer.status != 0) {
        mask_timer_interrupt();
    }
    kprintf("Timer tick %u\n", tick);
}

long timer_run(uint64_t interval, unsigned int count)
{
    if (count == 0) {
        return 0;
    }

    unsigned long previous_status;

    /* csrrc saves the old sstatus and clears sstatus.SIE in one instruction. */
    asm volatile("csrrc %0, sstatus, %1\n" : "=r"(previous_status) : "r"(SSTATUS_SIE) : "memory");

    timer.interval = interval;
    timer.limit = count;
    timer.ticks = 0;

    /* Arm the first deadline before enabling the timer interrupt source. */
    arm_timer(read_time());

    long status = timer.status;
    if (status == 0) {
        /* Enable the timer source in sie.STIE while sstatus.SIE remains clear. */
        asm volatile("csrs sie, %0\n" :: "r"(SIE_STIE) : "memory");
        while (timer.ticks < count && timer.status == 0) {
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

        /* The handler masks STIE on completion or a rearm error. Clear any pending tick. */
        long disarm_status = sbi_set_timer(UINT64_MAX);
        status = timer.status != 0 ? timer.status : disarm_status;
    }

    /* Restore the saved SIE setting by setting that bit only if it was set on entry. */
    asm volatile("csrs sstatus, %0\n" :: "r"(previous_status & SSTATUS_SIE) : "memory");
    return status;
}
