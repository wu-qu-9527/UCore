#ifndef UCORE_NET_CHECKSUM_H
#define UCORE_NET_CHECKSUM_H

#include <stddef.h>
#include <stdint.h>

/* Accumulate big-endian 16-bit words into a running 32-bit one's-complement sum. */
uint32_t net_checksum_add(uint32_t sum, const void *data, size_t length);

/* Fold carries and invert to produce the RFC 1071 checksum in host byte order. */
uint16_t net_checksum_finish(uint32_t sum);

uint16_t net_checksum(const void *data, size_t length);

/* Compute transport checksum over an IPv4 pseudo-header and payload (host byte order). */
uint16_t net_checksum_pseudo(uint32_t src_ip, uint32_t dst_ip, uint8_t proto,
                             const void *payload, size_t length);

#endif
