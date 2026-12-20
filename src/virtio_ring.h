#ifndef UCORE_VIRTIO_RING_H
#define UCORE_VIRTIO_RING_H

#include <stdint.h>

/* 分离式队列，一次只允许一个三描述符请求在途。 */
enum { QUEUE_SIZE = 4, DESC_NEXT = 1, DESC_WRITE = 2 };

struct virtq_desc {
    uint64_t address;
    uint32_t length;
    uint16_t flags;
    uint16_t next;
};

struct virtq_avail {
    uint16_t flags;
    uint16_t index;
    uint16_t ring[QUEUE_SIZE];
    uint16_t used_event;
};

struct virtq_used {
    uint16_t flags;
    uint16_t index;
    struct {
        uint32_t id;
        uint32_t length;
    } ring[QUEUE_SIZE];
    uint16_t avail_event;
};

struct virtio_request {
    uint32_t type;
    uint32_t reserved;
    uint64_t sector;
    unsigned char data[512];
    unsigned char status;
};

#endif
