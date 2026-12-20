#include "../src/arch/riscv/mmio.h"
#include "../src/arch/riscv/sv39.h"
#include "../src/arch/riscv/timer.h"
#include "../src/page_pool.h"
#include "../src/virtio_mmio.h"
#include "../src/virtio_ring.h"
#include <assert.h>
#include <string.h>

enum { BASE = 0x10000, PAGE = SV39_PAGE_SIZE };
static _Alignas(PAGE) unsigned char ram[4 * PAGE];
static bool ready;
static uint32_t features;
static struct block_device disk;
static uint32_t status, word, events;
static unsigned int notifications;
static uint16_t index;
static enum { OK, IO_ERROR, BAD_ID, BAD_LENGTH, BAD_INDEX, TIMEOUT, CONFIG } fault;

uint64_t timer_now(void)
{
    static uint64_t ticks;
    return ticks += QEMU_VIRT_TIMEBASE_HZ / 1000;
}

static void complete(void)
{
    struct virtq_desc *d = (void *)ram;
    struct virtq_avail *avail = (void *)(ram + PAGE);
    struct virtq_used *used = (void *)(ram + 2 * PAGE);
    struct virtio_request *r = (void *)d[0].address;
    unsigned int slot = index % QUEUE_SIZE;
    assert(avail->index == (uint16_t)(index + 1) && avail->ring[slot] == 0);
    assert(d[0].length == 16 && d[0].flags == DESC_NEXT && d[0].next == (r->type == 4 ? 2 : 1));
    assert(d[2].address == (uintptr_t)&r->status && d[2].length == 1 && d[2].flags == DESC_WRITE);
    assert(r->status == 0xff);
    if (r->type == 4) {
        assert(r->sector == 0);
    } else {
        assert(r->sector == 7);
        assert(d[1].address == (uintptr_t)r->data && d[1].length == 512);
        assert(d[1].flags == (r->type == 0 ? DESC_NEXT | DESC_WRITE : DESC_NEXT));
        assert(d[1].next == 2);
    }
    ++notifications;
    if (fault == TIMEOUT) {
        return;
    }
    memset(r->data, 42, 512);
    r->status = fault == IO_ERROR;
    used->ring[slot].id = fault == BAD_ID;
    used->ring[slot].length = fault == BAD_LENGTH || r->type != 0 ? 1 : 513;
    used->index = ++index + (fault == BAD_INDEX);
    events = fault == CONFIG ? 3 : 1;
}

void mmio_write32(uintptr_t address, uint32_t value)
{
    switch (address - BASE) {
    case 0x070:
        status = value;
        if (!value) {
            index = 0;
            ready = false;
        }
        break;
    case 0x044: ready = value; break;
    case 0x014: word = value; break;
    case 0x050: assert(status == 15 && !events && value == 0); complete(); break;
    case 0x064: assert(value == events); events = 0; break;
    }
}

uint32_t mmio_read32(uintptr_t address)
{
    switch (address - BASE) {
    case 0x070: return status;
    case 0x010: return word == 1 ? 1 : features;
    case 0x100: return 8;
    case 0x034: return 4;
    case 0x044: return ready;
    case 0x060: return events;
    default: return 0;
    }
}

static void start(void)
{
    struct memory_range window = {BASE, BASE + 0x108};
    struct virtio_block_info info;
    assert(virtio_mmio_negotiate_block(window, &info));
    assert(virtio_mmio_start_block(window));
    disk = virtio_block_device();
}

int main(void)
{
    uintptr_t base = (uintptr_t)ram;
    struct memory_map usable = {.ranges = {{base, base + sizeof(ram)}}, .count = 1};
    assert(page_pool_init(&usable));
    unsigned char data[512];
    start();
    assert(!disk.read_sector(disk.context, 8, data) && !notifications);
    for (unsigned int i = 0; i < 65538; ++i) {
        assert(disk.read_sector(disk.context, 7, data) && data[511] == 42);
    }
    assert(index == 2 && !events);
    for (fault = IO_ERROR; fault <= CONFIG; ++fault) {
        memset(data, 99, sizeof(data));
        assert(!disk.read_sector(disk.context, 7, data));
        for (size_t i = 0; i < sizeof(data); ++i) {
            assert(data[i] == 99);
        }
        if (fault != IO_ERROR) {
            assert(status == 0 && page_pool_available() == 4);
            start();
        }
    }
    assert(virtio_mmio_stop_block());
    features = 1 << 5;
    start();
    unsigned int before = notifications;
    assert(!disk.write_sector(NULL, 7, data) && !disk.flush(NULL) && notifications == before);
    assert(virtio_mmio_stop_block());
    features = 1 << 9;
    start();
    fault = IO_ERROR;
    assert(!disk.write_sector(NULL, 8, data) && notifications == before);
    assert(!disk.write_sector(NULL, 7, data) && !disk.flush(NULL));
    assert(notifications == before + 2);
    assert(virtio_mmio_stop_block());
    return 0;
}
