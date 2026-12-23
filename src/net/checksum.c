#include "checksum.h"

uint32_t net_checksum_add(uint32_t sum, const void *data, size_t length)
{
    const uint8_t *bytes = data;
    size_t i = 0;
    while (i + 1 < length) {
        sum += ((uint32_t)bytes[i] << 8) | bytes[i + 1];
        i += 2;
    }
    if (i < length) {
        sum += (uint32_t)bytes[i] << 8;
    }
    return sum;
}

uint16_t net_checksum_finish(uint32_t sum)
{
    while (sum >> 16) {
        sum = (sum & 0xffffu) + (sum >> 16);
    }
    return (uint16_t)(~sum & 0xffffu);
}

uint16_t net_checksum(const void *data, size_t length)
{
    return net_checksum_finish(net_checksum_add(0, data, length));
}

uint16_t net_checksum_pseudo(uint32_t src_ip, uint32_t dst_ip, uint8_t proto,
                             const void *payload, size_t length)
{
    uint32_t sum = 0;
    sum += (src_ip >> 16) & 0xffffu;
    sum += src_ip & 0xffffu;
    sum += (dst_ip >> 16) & 0xffffu;
    sum += dst_ip & 0xffffu;
    sum += proto;
    sum += (uint32_t)length;
    sum = net_checksum_add(sum, payload, length);
    return net_checksum_finish(sum);
}
