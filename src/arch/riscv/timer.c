#include "../../kprintf.h"
#include "sbi.h"
#include "timer.h"

enum {
    SSTATUS_SIE = 1 << 1,
    SIE_STIE = 1 << 5,
    /* The timebase is in ticks per second. One hundredth of a second is 10 ms. */
    SLICE_TICKS = QEMU_VIRT_TIMEBASE_HZ / 100,
};

static struct {
    uint64_t interval;
    uint64_t deadline;
    unsigned int limit;
    bool report_ticks;
    volatile unsigned int ticks;
    volatile long status;
} timer;

static uint64_t slice_deadline;

static uint64_t read_time(void)
{
    uint64_t now;
    /* Read the time counter in the same units as the SBI timer deadline. */
    asm volatile("rdtime %0\n" : "=r"(now));
    return now;
}

static void arm_timer(uint64_t now)
{
    /* UINT64_MAX is reserved for disarming the timer. */
    if (timer.interval >= UINT64_MAX - now) {
        timer.status = -1;
        return;
    }
    timer.deadline = now + timer.interval;
    timer.status = sbi_set_timer(timer.deadline);
}

static void mask_timer_interrupt(void)
{
    /* Clear sie.STIE to mask the supervisor timer source. */
    asm volatile("csrc sie, %0\n" :: "r"(SIE_STIE) : "memory");
}

long timer_resume_slice(void)
{
    long status = sbi_set_timer(slice_deadline);
    if (status == 0) {
        asm volatile("csrs sie, %0\n" :: "r"(SIE_STIE) : "memory");
    }
    return status;
}

long timer_start_slice(void)
{
    uint64_t now = read_time();
    if (SLICE_TICKS >= UINT64_MAX - now) {
        return -1;
    }
    slice_deadline = now + SLICE_TICKS;
    return timer_resume_slice();
}

bool timer_slice_expired(void)
{
    return read_time() >= slice_deadline;
}

void timer_stop_slice(void)
{
    mask_timer_interrupt();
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
    if (timer.report_ticks) {
        kprintf("Timer tick %u\n", tick);
    }
}

static long timer_wait(uint64_t interval, unsigned int count, bool report_ticks)
{
    if (count == 0) {
        return 0;
    }

    unsigned long previous_status;

    /* csrrc saves the old sstatus and clears sstatus.SIE in one instruction. */
    asm volatile("csrrc %0, sstatus, %1\n" : "=r"(previous_status) : "r"(SSTATUS_SIE) : "memory");

    timer.interval = interval;
    timer.limit = count;
    timer.report_ticks = report_ticks;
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

long timer_run(uint64_t interval, unsigned int count)
{
    return timer_wait(interval, count, true);
}

long timer_sleep(uint64_t seconds)
{
    if (seconds == 0) {
        return 0;
    }
    if (seconds > UINT64_MAX / QEMU_VIRT_TIMEBASE_HZ) {
        return -1;
    }
    return timer_wait(seconds * QEMU_VIRT_TIMEBASE_HZ, 1, false);
}
