#ifndef UCORE_BLOCK_H
#define UCORE_BLOCK_H

#include <stdbool.h>
#include <stdint.h>

enum { SECTOR_SIZE = 512 };

/* 单次传输一个扇区。flush 仅在设备确认持久化后返回 true。 */
struct block_device {
    uint64_t sectors;
    bool read_only;
    void *context;
    bool (*read_sector)(void *context, uint64_t sector, void *data);
    bool (*write_sector)(void *context, uint64_t sector, const void *data);
    /* 未协商刷新能力时为 NULL，文件系统只能读取。 */
    bool (*flush)(void *context);
};

#endif
