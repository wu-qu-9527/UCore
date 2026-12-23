#include "../src/net/byteorder.h"
#include "../src/net/checksum.h"
#include "../src/net/stats.h"
#include <assert.h>
#include <string.h>

int main(void)
{
    uint8_t buf[4];
    put_be16(buf, 0x1234);
    assert(buf[0] == 0x12 && buf[1] == 0x34 && get_be16(buf) == 0x1234);
    put_be32(buf, 0x0a02000f);
    assert(buf[0] == 0x0a && buf[1] == 0x02 && buf[2] == 0x00 && buf[3] == 0x0f);
    assert(get_be32(buf) == 0x0a02000f);

    /* RFC 1071 example packet. */
    const uint8_t rfc_sample[8] = {0x00, 0x01, 0xf2, 0x03, 0xf4, 0xf5, 0xf6, 0xf7};
    assert(net_checksum(rfc_sample, sizeof(rfc_sample)) == 0x220d);

    /* IPv4 header example from RFC 791 / Wikipedia. */
    uint8_t ip_hdr[20] = {
        0x45, 0x00, 0x00, 0x73, 0x00, 0x00, 0x40, 0x00,
        0x40, 0x11, 0x00, 0x00, 0xc0, 0xa8, 0x00, 0x01,
        0xc0, 0xa8, 0x00, 0xc7,
    };
    uint16_t ip_csum = net_checksum(ip_hdr, sizeof(ip_hdr));
    assert(ip_csum == 0xb861);
    put_be16(ip_hdr + 10, ip_csum);
    assert(net_checksum(ip_hdr, sizeof(ip_hdr)) == 0);

    /* Odd-length payload. */
    const uint8_t odd[3] = {0x12, 0x34, 0x56};
    assert(net_checksum(odd, sizeof(odd)) == (uint16_t)~(0x1234u + 0x5600u));

    /* All-zero and all-0xff folding. */
    const uint8_t zeros[4] = {0, 0, 0, 0};
    assert(net_checksum(zeros, sizeof(zeros)) == 0xffff);
    const uint8_t ones[4] = {0xff, 0xff, 0xff, 0xff};
    assert(net_checksum(ones, sizeof(ones)) == 0x0000);

    /* UDP pseudo-header verification over a known datagram. */
    uint8_t udp[12] = {
        0x12, 0x34, 0x00, 0x35, 0x00, 0x0c, 0x00, 0x00,
        't', 'e', 's', 't',
    };
    uint32_t src = 0x0a02000f;
    uint32_t dst = 0x0a020002;
    uint16_t udp_csum = net_checksum_pseudo(src, dst, 17, udp, sizeof(udp));
    put_be16(udp + 6, udp_csum);
    assert(net_checksum_pseudo(src, dst, 17, udp, sizeof(udp)) == 0);

    /* Split incremental add must match contiguous call. */
    uint32_t acc = net_checksum_add(0, rfc_sample, 4);
    acc = net_checksum_add(acc, rfc_sample + 4, 4);
    assert(net_checksum_finish(acc) == 0x220d);

    struct net_stats stats = {0};
    assert(stats.rx_frames == 0 && stats.checksum_errors == 0);
    return 0;
}
