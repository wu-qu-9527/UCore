#ifndef UCORE_NET_H
#define UCORE_NET_H

#include "../net_dev.h"
#include "arp.h"
#include "config.h"
#include "icmp.h"
#include "stats.h"
#include "udp.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void net_init(struct net_device nic);
void net_shutdown(void);
bool net_is_ready(void);
void net_configure(uint32_t ip, uint32_t netmask, uint32_t gateway);
struct net_config net_get_config(void);
struct net_stats net_get_stats(void);

/* Drain pending RX frames and retry any ARP-deferred TX packets. Returns frames handled. */
unsigned int net_poll(uint64_t now);

/* Internal accessors for socket layer. */
int net_udp_open(void);
void net_udp_close(int handle);
int net_udp_bind(int handle, uint32_t ip, uint16_t port);
bool net_udp_has_data(int handle);
long net_udp_recv(int handle, void *out, size_t capacity, uint32_t *src_ip, uint16_t *src_port);
bool net_udp_send(int handle, uint32_t dst_ip, uint16_t dst_port,
                  const void *payload, size_t length, uint64_t now);

int net_icmp_open(void);
void net_icmp_close(int handle);
bool net_icmp_has_data(int handle);
long net_icmp_recv(int handle, void *out, size_t capacity, uint32_t *src_ip);
bool net_icmp_send_echo(int handle, uint32_t dst_ip, const void *payload, size_t length, uint64_t now);

#endif
