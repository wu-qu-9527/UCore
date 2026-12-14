#include "boot_memory.h"
#include "align.h"
#include "arch/riscv/sv39.h"
#include "kprintf.h"
#include "memory.h"

extern const char __boot_reserved_start[], __kernel_end[];

static bool add_ram(struct memory_map *ram, uintptr_t base, uintptr_t limit)
{
    struct memory_range *ranges = ram->ranges;
    uintptr_t end = align_down(limit, SV39_PAGE_SIZE);
    /* 零地址用作分配失败的返回值。 */
    if (base == 0) {
        base = SV39_PAGE_SIZE;
    }
    if (base >= end) {
        return true;
    }
    uintptr_t start = align_up(base, SV39_PAGE_SIZE);
    if (start == end) {
        return true;
    }

    /* 合并重叠的 RAM 区间，避免同一物理页被重复分配。
       合并相邻区间可减少槽位占用，保持地址有序便于后续剔除保留区。 */
    size_t first = 0;
    while (first < ram->count && ranges[first].end < start) {
        ++first;
    }
    size_t last = first;
    while (last < ram->count && ranges[last].start <= end) {
        if (ranges[last].start < start) {
            start = ranges[last].start;
        }
        if (ranges[last].end > end) {
            end = ranges[last].end;
        }
        ++last;
    }
    if (first == last && ram->count == MAX_MEMORY_RANGES) {
        return false;
    }
    memmove(ranges + first + 1, ranges + last, (ram->count - last) * sizeof(ranges[0]));
    ranges[first] = (struct memory_range){.start = start, .end = end};
    ram->count = ram->count - (last - first) + 1;
    return true;
}

static bool exclude_reservation(struct memory_map *ram, struct memory_range reservation)
{
    struct memory_range *ranges = ram->ranges;
    /* Round start down and end up to exclude every page the reservation touches. */
    uintptr_t start = align_down(reservation.start, SV39_PAGE_SIZE);
    /* Cap the end at UINTPTR_MAX if rounding up would overflow. */
    uintptr_t end;
    if (!align_up_checked(reservation.end, SV39_PAGE_SIZE, &end)) {
        end = UINTPTR_MAX;
    }

    /*
     * RAM ranges are sorted, disjoint, and half-open [start, end).
     * Stop once a range starts at or beyond the reservation's end.
     */
    for (size_t i = 0; i < ram->count && ranges[i].start < end;) {
        struct memory_range *range = &ranges[i];
        if (range->end <= start) {
            /* This range lies entirely before the reservation. */
            ++i;
        } else if (range->start < start && end < range->end) {
            /* Split the range around the reservation. The right fragment needs a new slot. */
            if (ram->count == MAX_MEMORY_RANGES) {
                return false;
            }
            memmove(ranges + i + 2, ranges + i + 1, (ram->count - i - 1) * sizeof(ranges[0]));
            ranges[i + 1] = (struct memory_range){.start = end, .end = range->end};
            range->end = start;
            ++ram->count;
            break;
        } else if (range->start < start) {
            /* Keep the prefix. The reservation may also overlap later ranges. */
            range->end = start;
            ++i;
        } else if (end < range->end) {
            /* Keep the suffix. The reservation ends here, so later ranges are clear. */
            range->start = end;
            break;
        } else {
            /* Remove the fully covered range and check the next range now at index i. */
            --ram->count;
            memmove(range, range + 1, (ram->count - i) * sizeof(ranges[0]));
        }
    }
    return true;
}

bool boot_memory_build(const struct memory_map *ram, const struct memory_map *reserved,
                       struct memory_map *usable)
{
    usable->count = 0;
    uint64_t ram_bytes = 0;
    for (size_t i = 0; i < ram->count; ++i) {
        struct memory_range range = ram->ranges[i];
        uintptr_t size = range.end - range.start;
        if (size > UINT64_MAX - ram_bytes || !add_ram(usable, range.start, range.end)) {
            return false;
        }
        ram_bytes += size;
        kprintf("RAM region base=0x%lx end=0x%lx size=0x%lx\n",
                (unsigned long)range.start, (unsigned long)range.end, (unsigned long)size);
    }
    kprintf("RAM total %lu MiB (%lu bytes)\n",
            (unsigned long)(ram_bytes / (1024 * 1024)), (unsigned long)ram_bytes);

    /* QEMU virt boots OpenSBI below the kernel, even without an FDT reservation. */
    struct memory_range boot = {(uintptr_t)__boot_reserved_start, (uintptr_t)__kernel_end};
    if (!exclude_reservation(usable, boot)) {
        return false;
    }
    for (size_t i = 0; i < reserved->count; ++i) {
        if (!exclude_reservation(usable, reserved->ranges[i])) {
            return false;
        }
    }
    return usable->count != 0;
}
