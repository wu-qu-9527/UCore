#include "../src/console.h"
#include "../src/arch/riscv/sbi.h"
#include <assert.h>

static long available;
static unsigned int sent;
long sbi_console_read(uintptr_t address, size_t capacity)
{
    if (available <= 0) {
        return available;
    }
    size_t n = (size_t)available < capacity ? (size_t)available : capacity;
    for (size_t i = 0; i < n; ++i) {
        ((unsigned char *)address)[i] = sent++;
    }
    available -= n;
    return n;
}

int main(void)
{
    const unsigned char *data;
    assert(!console_peek(&data));
    available = 512;
    assert(console_peek(&data) == 256 && data[255] == 255);
    assert(console_peek(&data) == 256 && sent == 256);
    console_consume(250);
    assert(console_peek(&data) == 6 && data[0] == 250);
    console_consume(6);
    assert(console_peek(&data) == 256 && data[0] == 0 && data[255] == 255);
    console_consume(256);
    available = -1;
    assert(console_peek(&data) < 0);
    return 0;
}
