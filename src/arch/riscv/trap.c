#include "../../kprintf.h"
#include "sbi.h"
#include "timer.h"
#include "trap.h"

enum {
    SCAUSE_SUPERVISOR_TIMER = 5,
};

static void supervisor_trap(void) __attribute__((interrupt("supervisor"), aligned(4)));

static void supervisor_trap(void)
{
    unsigned long cause;
    /* On RV64, scause bit 63 marks an interrupt and the low bits give its cause code. */
    asm volatile("csrr %0, scause\n" : "=r"(cause));
    if (cause == ((1UL << 63) | SCAUSE_SUPERVISOR_TIMER)) {
        timer_handle_interrupt();
        return;
    }

    unsigned long pc;
    unsigned long value;
    /* Save the trapped PC and any trap-specific value, such as a faulting address. */
    asm volatile("csrr %0, sepc\n\t"
                 "csrr %1, stval\n"
                 : "=r"(pc), "=r"(value));
    kprintf("Unexpected supervisor trap scause=0x%lx sepc=0x%lx stval=0x%lx\n", cause, pc, value);
    sbi_shutdown();
    /* If firmware returns, park this hart in a wait-for-interrupt loop. */
    for (;;) {
        asm volatile("wfi\n");
    }
}

void trap_init(void)
{
    /* The aligned entry address leaves stvec.MODE at zero for direct dispatch. */
    asm volatile("csrw stvec, %0\n" :: "r"(supervisor_trap) : "memory");
}
