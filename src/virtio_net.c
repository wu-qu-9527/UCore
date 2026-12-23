#include "virtio_net.h"
#include "virtio_mmio.h"

size_t virtio_mmio_find_net(const struct memory_map *windows)
{
    return virtio_mmio_find_device(windows, VIRTIO_DEVICE_NET);
}
