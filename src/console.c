#include "console.h"
#include "arch/riscv/sbi.h"

static unsigned char ring[256];
static size_t head;
static size_t count;

long console_peek(const unsigned char **data)
{
    /* 内核静态区恒等映射。只允许固件填充尾部连续的空槽。 */
    if (count < sizeof(ring)) {
        size_t tail = (head + count) % sizeof(ring);
        size_t room = sizeof(ring) - count;
        if (room > sizeof(ring) - tail) {
            room = sizeof(ring) - tail;
        }
        long n = sbi_console_read((uintptr_t)&ring[tail], room);
        if (n < 0 && !count) {
            return -1;
        }
        if (n > 0) {
            count += n;
        }
    }
    *data = ring + head;
    return count < sizeof(ring) - head ? count : sizeof(ring) - head;
}

void console_consume(size_t bytes)
{
    head = (head + bytes) % sizeof(ring);
    count -= bytes;
}
