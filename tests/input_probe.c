#include "../src/arch/riscv/sbi.h"
#include "../src/arch/riscv/timer.h"
#include "../src/kprintf.h"

bool input_probe(void)
{
    static unsigned char data[2];
    if (sbi_console_read((uintptr_t)data, sizeof(data)) != 0) {
        return false;
    }
    kprintf("Input ready\n");
    uint64_t start = timer_now();
    size_t count = 0;
    while (count < sizeof(data)) {
        long n = sbi_console_read((uintptr_t)data + count, sizeof(data) - count);
        if (n < 0 || timer_now() - start > 3 * QEMU_VIRT_TIMEBASE_HZ) {
            return false;
        }
        count += n;
    }
    kprintf("Received %u %u\n", (unsigned int)data[0], (unsigned int)data[1]);
    return true;
}
