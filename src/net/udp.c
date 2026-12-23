#include "udp.h"
#include "../memory.h"
#include "byteorder.h"
#include "checksum.h"

void udp_reset(struct udp_state *state)
{
    memset(state, 0, sizeof(*state));
    state->next_ephemeral = UDP_EPHEMERAL_START;
}

int udp_socket_open(struct udp_state *state)
{
    for (int i = 0; i < UDP_SOCKET_LIMIT; ++i) {
        if (!state->sockets[i].in_use) {
            memset(&state->sockets[i], 0, sizeof(state->sockets[i]));
            state->sockets[i].in_use = true;
            return i;
        }
    }
    return -1;
}

void udp_socket_close(struct udp_state *state, int handle)
{
    if (handle >= 0 && handle < UDP_SOCKET_LIMIT) {
        memset(&state->sockets[handle], 0, sizeof(state->sockets[handle]));
    }
}

static bool port_in_use(const struct udp_state *state, int exclude, uint16_t port)
{
    for (int i = 0; i < UDP_SOCKET_LIMIT; ++i) {
        if (i != exclude && state->sockets[i].in_use &&
            state->sockets[i].bound && state->sockets[i].local_port == port) {
            return true;
        }
    }
    return false;
}

static uint16_t allocate_ephemeral(struct udp_state *state, int handle)
{
    uint32_t span = UDP_EPHEMERAL_END - UDP_EPHEMERAL_START + 1;
    for (uint32_t i = 0; i < span; ++i) {
        uint16_t port = state->next_ephemeral++;
        if (state->next_ephemeral < UDP_EPHEMERAL_START) {
            state->next_ephemeral = UDP_EPHEMERAL_START;
        }
        if (!port_in_use(state, handle, port)) {
            return port;
        }
    }
    return 0;
}

int udp_socket_bind(struct udp_state *state, int handle, uint32_t ip, uint16_t port)
{
    if (handle < 0 || handle >= UDP_SOCKET_LIMIT || !state->sockets[handle].in_use) {
        return -1;
    }
    if (port == 0) {
        port = allocate_ephemeral(state, handle);
        if (port == 0) {
            return -2;
        }
    } else if (port_in_use(state, handle, port)) {
        return -2;
    }
    state->sockets[handle].bound = true;
    state->sockets[handle].local_ip = ip;
    state->sockets[handle].local_port = port;
    return 0;
}

bool udp_socket_has_data(const struct udp_state *state, int handle)
{
    return handle >= 0 && handle < UDP_SOCKET_LIMIT &&
           state->sockets[handle].in_use && state->sockets[handle].count > 0;
}

long udp_socket_recv(struct udp_state *state, int handle, void *out, size_t capacity,
                     uint32_t *src_ip, uint16_t *src_port)
{
    if (handle < 0 || handle >= UDP_SOCKET_LIMIT || !state->sockets[handle].in_use) {
        return -1;
    }
    struct udp_socket *sock = &state->sockets[handle];
    if (sock->count == 0) {
        return 0;
    }
    struct udp_rx_datagram *dgram = &sock->queue[sock->head];
    size_t copy_len = dgram->length < capacity ? dgram->length : capacity;
    if (copy_len > 0 && out != NULL) {
        memcpy(out, dgram->data, copy_len);
    }
    if (src_ip != NULL) {
        *src_ip = dgram->src_ip;
    }
    if (src_port != NULL) {
        *src_port = dgram->src_port;
    }
    sock->head = (sock->head + 1) % UDP_RX_QUEUE;
    --sock->count;
    return (long)copy_len;
}

size_t udp_build(struct udp_state *state, int handle, uint32_t src_ip, uint32_t dst_ip,
                 uint16_t dst_port, const void *payload, size_t length,
                 uint8_t *buf, size_t capacity)
{
    if (handle < 0 || handle >= UDP_SOCKET_LIMIT || !state->sockets[handle].in_use ||
        buf == NULL || length > UDP_MAX_PAYLOAD || (length > 0 && payload == NULL)) {
        return 0;
    }
    size_t udp_len = UDP_HEADER_LEN + length;
    if (udp_len > capacity) {
        return 0;
    }
    struct udp_socket *sock = &state->sockets[handle];
    if (!sock->bound) {
        uint16_t port = allocate_ephemeral(state, handle);
        if (port == 0) {
            return 0;
        }
        sock->bound = true;
        sock->local_ip = 0;
        sock->local_port = port;
    }

    put_be16(buf + 0, sock->local_port);
    put_be16(buf + 2, dst_port);
    put_be16(buf + 4, (uint16_t)udp_len);
    put_be16(buf + 6, 0);
    if (length > 0) {
        memcpy(buf + UDP_HEADER_LEN, payload, length);
    }
    uint16_t csum = net_checksum_pseudo(src_ip, dst_ip, IPPROTO_UDP, buf, udp_len);
    /* RFC 768: a computed checksum of 0 is transmitted as all ones (0xFFFF). */
    put_be16(buf + 6, csum == 0 ? 0xffffu : csum);
    return udp_len;
}

void udp_handle(struct udp_state *state, const struct ipv4_packet *ip, struct net_stats *stats)
{
    if (ip == NULL || ip->payload_len < UDP_HEADER_LEN) {
        if (stats) {
            ++stats->rx_dropped;
        }
        return;
    }

    uint16_t udp_len = get_be16(ip->payload + 4);
    if (udp_len < UDP_HEADER_LEN || udp_len > ip->payload_len) {
        if (stats) {
            ++stats->rx_dropped;
        }
        return;
    }

    uint16_t csum = get_be16(ip->payload + 6);
    if (csum != 0 && net_checksum_pseudo(ip->src_ip, ip->dst_ip, IPPROTO_UDP, ip->payload, udp_len) != 0) {
        if (stats) {
            ++stats->checksum_errors;
            ++stats->rx_dropped;
        }
        return;
    }

    uint16_t src_port = get_be16(ip->payload + 0);
    uint16_t dst_port = get_be16(ip->payload + 2);
    size_t data_len = udp_len - UDP_HEADER_LEN;
    if (data_len > UDP_MAX_PAYLOAD) {
        if (stats) {
            ++stats->rx_dropped;
        }
        return;
    }

    for (int i = 0; i < UDP_SOCKET_LIMIT; ++i) {
        struct udp_socket *sock = &state->sockets[i];
        if (!sock->in_use || !sock->bound || sock->local_port != dst_port) {
            continue;
        }
        if (sock->local_ip != 0 && !ip->is_broadcast && sock->local_ip != ip->dst_ip) {
            continue;
        }
        if (sock->count == UDP_RX_QUEUE) {
            if (stats) {
                ++stats->udp_dropped;
            }
            return;
        }
        struct udp_rx_datagram *slot = &sock->queue[sock->tail];
        slot->src_ip = ip->src_ip;
        slot->src_port = src_port;
        slot->length = (uint16_t)data_len;
        if (data_len > 0) {
            memcpy(slot->data, ip->payload + UDP_HEADER_LEN, data_len);
        }
        sock->tail = (sock->tail + 1) % UDP_RX_QUEUE;
        ++sock->count;
        if (stats) {
            ++stats->udp_rx;
        }
        return;
    }

    if (stats) {
        ++stats->udp_dropped;
    }
}
