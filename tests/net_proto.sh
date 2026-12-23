#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
cc -std=c11 -Wall -Wextra -O2 tests/net_checksum.c src/net/checksum.c -o build/test-net_checksum
timeout 5 build/test-net_checksum
cc -std=c11 -Wall -Wextra -O2 tests/net_eth.c src/net/eth.c -o build/test-net_eth
timeout 5 build/test-net_eth
cc -std=c11 -Wall -Wextra -O2 tests/net_arp.c src/net/arp.c src/net/eth.c -o build/test-net_arp
timeout 5 build/test-net_arp
cc -std=c11 -Wall -Wextra -O2 tests/net_ipv4.c src/net/ipv4.c src/net/arp.c src/net/eth.c src/net/checksum.c -o build/test-net_ipv4
timeout 5 build/test-net_ipv4
cc -std=c11 -Wall -Wextra -O2 tests/net_icmp_udp.c src/net/net.c src/net/icmp.c src/net/udp.c src/net/ipv4.c src/net/arp.c src/net/eth.c src/net/checksum.c -o build/test-net_icmp_udp
timeout 5 build/test-net_icmp_udp
echo "Net protocol tests passed: byteorder, checksum, Ethernet II, ARP, IPv4, ICMP, and UDP."
