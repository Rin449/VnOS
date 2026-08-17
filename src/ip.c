#include "ip.h"
#include "arp.h"
#include "icmp.h"
#include "udp.h"

static uint16_t ip_id_counter = 1;

uint16_t net_checksum(const void* data, size_t len) {
    const uint16_t* ptr = (const uint16_t*)data;
    uint32_t sum = 0;
    while (len > 1) {
        sum += *ptr++;
        len -= 2;
    }
    if (len > 0) {
        sum += *(const uint8_t*)ptr;
    }
    while (sum >> 16) {
        sum = (sum & 0xFFFF) + (sum >> 16);
    }
    return (uint16_t)(~sum);
}

int ip_send(uint32_t dst_ip, uint8_t protocol, const void* payload, uint32_t len) {
    if (!payload || len == 0 || len > 1480) return -1;

    uint32_t flags = irq_save();

    static uint8_t packet_buffer[1500] __attribute__((aligned(4)));
    ip_hdr_t* ip = (ip_hdr_t*)packet_buffer;
    static uint8_t dst_mac[8] __attribute__((aligned(4)));

    if (dst_ip == 0xFFFFFFFF) {
        memcpy(dst_mac, ETH_BROADCAST_MAC, 6);
    } else if (!arp_lookup(dst_ip, dst_mac)) {
        arp_send_request(dst_ip);
        print_string("[IP] Resolving ARP for ");
        print_ip(dst_ip);
        print_string("...\r\n");
        irq_restore(flags);
        return -1;
    }

    uint16_t total_len = sizeof(ip_hdr_t) + len;

    uint16_t id = ip_id_counter++;
    memset(packet_buffer, 0, sizeof(ip_hdr_t));
    ip->ver_ihl = 0x45; // Version 4, 5 * 4 = 20 bytes header
    ip->tos = 0;
    ip->tot_len = htons(total_len);
    ip->id = htons(id);
    ip->frag_off = htons(0x4000); // Don't Fragment
    ip->ttl = 64;
    ip->protocol = protocol;
    ip->check = 0;
    ip->src_ip = net_our_ip;
    ip->dst_ip = dst_ip;

    ip->check = net_checksum(ip, sizeof(ip_hdr_t));

    memcpy(packet_buffer + sizeof(ip_hdr_t), payload, len);

    int res = net_eth_send(dst_mac, ETH_TYPE_IPV4, packet_buffer, total_len);

    irq_restore(flags);
    return res;
}

void ip_receive(const uint8_t* packet, uint32_t len) {
    if (!packet || len < sizeof(ip_hdr_t)) return;

    const ip_hdr_t* ip = (const ip_hdr_t*)packet;

    uint8_t version = (ip->ver_ihl >> 4) & 0x0F;
    uint8_t ihl = (ip->ver_ihl & 0x0F) * 4;

    uint16_t total_len = ntohs(ip->tot_len);

    if (version != 4 || ihl < sizeof(ip_hdr_t) || ihl > len || ihl > total_len) return;

    // Verify Checksum
    if (net_checksum(ip, ihl) != 0) {
        print_string("[IP] Header checksum error, dropping packet.\r\n");
        return;
    }

    if (total_len > len) total_len = len;

    // Verify destination IP (must match our IP or broadcast)
    if (ip->dst_ip != net_our_ip && ip->dst_ip != 0xFFFFFFFF) {
        return;
    }

    const uint8_t* payload = packet + ihl;
    uint32_t payload_len = total_len - ihl;

    if (ip->protocol == IP_PROTO_ICMP) {
        icmp_handle_packet(payload, payload_len, ip->src_ip);
    } else if (ip->protocol == IP_PROTO_UDP) {
        udp_handle_packet(payload, payload_len, ip->src_ip);
    }
}
