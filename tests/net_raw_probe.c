#include "../src/arch/riscv/timer.h"
#include "../src/memory.h"
#include "../src/net_dev.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    TEST_FRAMES = 12,
    PROBE_ETHERTYPE_HI = 0x88,
    PROBE_ETHERTYPE_LO = 0xb5,
    PROBE_TIMEOUT_TICKS = QEMU_VIRT_TIMEBASE_HZ * 5,
};

bool net_raw_probe(struct net_device nic)
{
    unsigned char tx[64];
    unsigned char rx[NET_MAX_FRAME_LEN];
    const unsigned char dst[6] = {0x52, 0x54, 0x00, 0xaa, 0xbb, 0xcc};

    for (unsigned int seq = 0; seq < TEST_FRAMES; ++seq) {
        memset(tx, 0, sizeof(tx));
        memcpy(tx, dst, 6);
        memcpy(tx + 6, nic.mac, 6);
        tx[12] = PROBE_ETHERTYPE_HI;
        tx[13] = PROBE_ETHERTYPE_LO;
        tx[14] = (unsigned char)seq;
        tx[15] = (unsigned char)(0xa0 ^ seq);
        if (!nic.send(nic.context, tx, sizeof(tx))) {
            return false;
        }

        uint64_t start = timer_now();
        long n = 0;
        while (n == 0) {
            if (timer_now() - start >= PROBE_TIMEOUT_TICKS) {
                return false;
            }
            n = nic.poll_rx(nic.context, rx, sizeof(rx));
            if (n < 0) {
                return false;
            }
        }
        if ((size_t)n < sizeof(tx) || rx[12] != PROBE_ETHERTYPE_HI ||
            rx[13] != PROBE_ETHERTYPE_LO || rx[14] != (unsigned char)seq ||
            rx[15] != (unsigned char)(0x55 ^ seq)) {
            return false;
        }
    }
    return true;
}
