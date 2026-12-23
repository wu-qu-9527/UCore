#include "icmp.h"
#include "../memory.h"
#include "byteorder.h"
#include "checksum.h"

void icmp_reset(struct icmp_state *state)
{
    memset(state, 0, sizeof(*state));
    state->next_id = 1;
}

int icmp_socket_open(struct icmp_state *state)
{
    for (int i = 0; i < ICMP_SOCKET_LIMIT; ++i) {
        if (!state->sockets[i].in_use) {
            memset(&state->sockets[i], 0, sizeof(state->sockets[i]));
            state->sockets[i].in_use = true;
            state->sockets[i].id = state->next_id++;
            if (state->next_id == 0) {
                state->next_id = 1;
            }
            return i;
        }
    }
    return -1;
}

void icmp_socket_close(struct icmp_state *state, int handle)
{
    if (handle >= 0 && handle < ICMP_SOCKET_LIMIT) {
        memset(&state->sockets[handle], 0, sizeof(state->sockets[handle]));
    }
}

bool icmp_socket_has_data(const struct icmp_state *state, int handle)
{
    return handle >= 0 && handle < ICMP_SOCKET_LIMIT &&
           state->sockets[handle].in_use && state->sockets[handle].count > 0;
}

long icmp_socket_recv(struct icmp_state *state, int handle,
                      void *out, size_t capacity, uint32_t *src_ip)
{
    if (handle < 0 || handle >= ICMP_SOCKET_LIMIT || !state->sockets[handle].in_use) {
        return -1;
    }
    struct icmp_socket *sock = &state->sockets[handle];
    if (sock->count == 0) {
        return 0;
    }
    struct icmp_rx_packet *pkt = &sock->queue[sock->head];
    size_t copy_len = pkt->length < capacity ? pkt->length : capacity;
    if (copy_len > 0 && out != NULL) {
        memcpy(out, pkt->data, copy_len);
    }
    if (src_ip != NULL) {
        *src_ip = pkt->src_ip;
    }
    sock->head = (sock->head + 1) % ICMP_RX_QUEUE;
    --sock->count;
    return (long)copy_len;
}

size_t icmp_build_echo(const struct icmp_state *state, int handle,
                       const void *payload, size_t length, uint8_t *buf, size_t capacity)
{
    if (handle < 0 || handle >= ICMP_SOCKET_LIMIT || !state->sockets[handle].in_use ||
        buf == NULL || payload == NULL || length < ICMP_HEADER_LEN ||
        length > ICMP_MAX_PACKET || length > capacity) {
        return 0;
    }
    const uint8_t *in = payload;
    if (in[0] != ICMP_TYPE_ECHO_REQUEST || in[1] != 0) {
        return 0;
    }
    memcpy(buf, in, length);
    /* Force identifier to match the socket (Linux unprivileged ICMP semantics). */
    put_be16(buf + 4, state->sockets[handle].id);
    put_be16(buf + 2, 0);
    put_be16(buf + 2, net_checksum(buf, length));
    return length;
}

static void deliver_reply(struct icmp_state *state, const struct ipv4_packet *ip,
                          struct net_stats *stats)
{
    uint16_t id = get_be16(ip->payload + 4);
    for (int i = 0; i < ICMP_SOCKET_LIMIT; ++i) {
        struct icmp_socket *sock = &state->sockets[i];
        if (!sock->in_use || sock->id != id) {
            continue;
        }
        if (sock->count == ICMP_RX_QUEUE) {
            if (stats) {
                ++stats->rx_dropped;
            }
            return;
        }
        struct icmp_rx_packet *slot = &sock->queue[sock->tail];
        slot->src_ip = ip->src_ip;
        slot->length = (uint16_t)ip->payload_len;
        memcpy(slot->data, ip->payload, ip->payload_len);
        sock->tail = (sock->tail + 1) % ICMP_RX_QUEUE;
        ++sock->count;
        return;
    }
}

bool icmp_handle(struct icmp_state *state, const struct ipv4_packet *ip,
                 uint8_t *reply_buf, size_t reply_cap, size_t *reply_len,
                 uint32_t *reply_ip, struct net_stats *stats)
{
    *reply_len = 0;
    if (ip == NULL || ip->payload_len < ICMP_HEADER_LEN || ip->payload_len > ICMP_MAX_PACKET) {
        if (stats) {
            ++stats->rx_dropped;
        }
        return false;
    }
    if (net_checksum(ip->payload, ip->payload_len) != 0) {
        if (stats) {
            ++stats->checksum_errors;
            ++stats->rx_dropped;
        }
        return false;
    }

    uint8_t type = ip->payload[0];
    uint8_t code = ip->payload[1];
    if (type == ICMP_TYPE_ECHO_REQUEST && code == 0) {
        if (ip->is_broadcast) {
            if (stats) {
                ++stats->rx_dropped;
            }
            return false;
        }
        if (stats) {
            ++stats->icmp_echo_rx;
        }
        if (reply_buf != NULL && ip->payload_len <= reply_cap) {
            memcpy(reply_buf, ip->payload, ip->payload_len);
            reply_buf[0] = ICMP_TYPE_ECHO_REPLY;
            reply_buf[1] = 0;
            put_be16(reply_buf + 2, 0);
            put_be16(reply_buf + 2, net_checksum(reply_buf, ip->payload_len));
            *reply_len = ip->payload_len;
            *reply_ip = ip->src_ip;
            return true;
        }
        return false;
    }

    if (type == ICMP_TYPE_ECHO_REPLY && code == 0) {
        deliver_reply(state, ip, stats);
        return false;
    }

    if (stats) {
        ++stats->rx_dropped;
    }
    return false;
}
