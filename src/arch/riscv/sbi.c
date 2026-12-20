#include "sbi.h"

enum {
    SBI_DEBUG_CONSOLE = 0x4442434E,
    SBI_CONSOLE_READ = 1,
    SBI_CONSOLE_WRITE_BYTE = 2,
    SBI_TIME = 0x54494D45,
    SBI_TIME_SET_TIMER = 0,
    SBI_SYSTEM_RESET = 0x53525354,
    SBI_RESET = 0,
    SBI_SHUTDOWN = 0,
    SBI_RESET_NO_REASON = 0,
};

struct sbi_result {
    long error;
    unsigned long value;
};

static inline struct sbi_result sbi_call(unsigned long extension, unsigned long function,
                            unsigned long arg0, unsigned long arg1)
{
    /* SBI takes the extension in a7, the function in a6, and these arguments in a0 and a1. */
    register unsigned long a0 asm("a0") = arg0;
    register unsigned long a1 asm("a1") = arg1;
    register unsigned long a2 asm("a2") = 0; /* RV64 物理地址高半部。 */
    register unsigned long a6 asm("a6") = function;
    register unsigned long a7 asm("a7") = extension;

    /*
     * ecall traps from S-mode into OpenSBI. On return, a0 holds the SBI status
     * and a1 holds the result, so both register operands are read-write.
     */
    asm volatile("ecall\n" : "+r"(a0), "+r"(a1) : "r"(a2), "r"(a6), "r"(a7) : "memory");
    return (struct sbi_result){(long)a0, a1};
}

long sbi_console_write_byte(unsigned char ch)
{
    return sbi_call(SBI_DEBUG_CONSOLE, SBI_CONSOLE_WRITE_BYTE, ch, 0).error;
}

long sbi_set_timer(uint64_t deadline)
{
    return sbi_call(SBI_TIME, SBI_TIME_SET_TIMER, deadline, 0).error;
}

void sbi_shutdown(void)
{
    sbi_call(SBI_SYSTEM_RESET, SBI_RESET, SBI_SHUTDOWN, SBI_RESET_NO_REASON);
}

long sbi_console_read(uintptr_t physical, size_t capacity)
{
    struct sbi_result result = sbi_call(SBI_DEBUG_CONSOLE, SBI_CONSOLE_READ, capacity, physical);
    if (result.error) {
        return result.error;
    }
    return result.value <= capacity ? (long)result.value : -1;
}
