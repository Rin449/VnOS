#include "udp.h"

int udp_send(uint32_t dst_ip, uint16_t src_port, uint16_t dst_port, const void* payload, uint32_t len) {
    if (!payload || len == 0 || len > 1472) return -1;

    static uint8_t packet_buffer[1500] __attribute__((aligned(4)));
    udp_hdr_t* udp = (udp_hdr_t*)packet_buffer;

    uint16_t total_len = sizeof(udp_hdr_t) + len;

    udp->src_port = htons(src_port);
    udp->dst_port = htons(dst_port);
    udp->len = htons(total_len);
    udp->checksum = 0; // Checksum optional in IPv4 UDP

    memcpy(packet_buffer + sizeof(udp_hdr_t), payload, len);

    return ip_send(dst_ip, IP_PROTO_UDP, packet_buffer, total_len);
}

void udp_handle_packet(const void* data, uint32_t len, uint32_t src_ip) {
    if (!data || len < sizeof(udp_hdr_t) || len > 1480) return;

    const udp_hdr_t* udp = (const udp_hdr_t*)data;

    uint16_t src_port = ntohs(udp->src_port);
    uint16_t dst_port = ntohs(udp->dst_port);
    uint16_t udp_len = ntohs(udp->len);

    if (udp_len < sizeof(udp_hdr_t) || udp_len > len) udp_len = len;

    const char* payload = (const char*)data + sizeof(udp_hdr_t);
    uint32_t payload_len = udp_len - sizeof(udp_hdr_t);

    print_string("[UDP] Packet from ");
    print_ip(src_ip);
    print_string(":");
    print_uint(src_port);
    print_string(" -> Port ");
    print_uint(dst_port);
    print_string(" (len: ");
    print_uint(payload_len);
    print_string(" bytes)\r\n");

    if (payload_len > 0) {
        print_string("      Data: ");
        for (uint32_t i = 0; i < payload_len && i < 64; i++) {
            char c = payload[i];
            if (c >= 32 && c <= 126) print_char(c);
            else print_char('.');
        }
        print_string("\r\n");
    }
}
