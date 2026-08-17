#include "net.h"
#include "rtl8139.h"
#include "arp.h"
#include "ip.h"

const uint8_t ETH_BROADCAST_MAC[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

uint32_t parse_ip(const char* str) {
    if (!str) return 0;
    uint32_t ip = 0;
    uint32_t octet = 0;
    int octet_count = 0;

    for (int i = 0; ; i++) {
        char c = str[i];
        if (c >= '0' && c <= '9') {
            octet = octet * 10 + (c - '0');
            if (octet > 255) return 0;
        } else if (c == '.' || c == '\0') {
            ip = (ip << 8) | octet;
            octet = 0;
            octet_count++;
            if (c == '\0') break;
        } else {
            return 0;
        }
    }
    if (octet_count != 4) return 0;
    return htonl(ip);
}

static int write_num(char* buf, int pos, uint8_t n) {
    if (n >= 100) buf[pos++] = '0' + (n / 100);
    if (n >= 10)  buf[pos++] = '0' + ((n / 10) % 10);
    buf[pos++] = '0' + (n % 10);
    return pos;
}

void format_ip(uint32_t ip, char* out) {
    uint32_t host_ip = ntohl(ip);
    uint8_t o1 = (host_ip >> 24) & 0xFF;
    uint8_t o2 = (host_ip >> 16) & 0xFF;
    uint8_t o3 = (host_ip >> 8) & 0xFF;
    uint8_t o4 = host_ip & 0xFF;

    int pos = 0;
    pos = write_num(out, pos, o1); out[pos++] = '.';
    pos = write_num(out, pos, o2); out[pos++] = '.';
    pos = write_num(out, pos, o3); out[pos++] = '.';
    pos = write_num(out, pos, o4); out[pos] = '\0';
}

void print_mac(const uint8_t mac[6]) {
    static const char hex_chars[] = "0123456789ABCDEF";
    for (int i = 0; i < 6; i++) {
        char buf[3];
        buf[0] = hex_chars[(mac[i] >> 4) & 0x0F];
        buf[1] = hex_chars[mac[i] & 0x0F];
        buf[2] = '\0';
        print_string(buf);
        if (i < 5) print_string(":");
    }
}

void print_ip(uint32_t ip) {
    uint32_t host_ip = ntohl(ip);
    print_uint((host_ip >> 24) & 0xFF);
    print_string(".");
    print_uint((host_ip >> 16) & 0xFF);
    print_string(".");
    print_uint((host_ip >> 8) & 0xFF);
    print_string(".");
    print_uint(host_ip & 0xFF);
}

int net_eth_send(const uint8_t dst_mac[6], uint16_t ethertype, const void* payload, uint32_t len) {
    if (!dst_mac || !payload || len == 0 || len > 1500) return -1;

    static uint8_t tx_frame_buffer[1514] __attribute__((aligned(4)));
    eth_hdr_t* eth = (eth_hdr_t*)tx_frame_buffer;

    memcpy(eth->dst_mac, dst_mac, 6);
    memcpy(eth->src_mac, rtl8139_device.mac, 6);
    eth->ethertype = htons(ethertype);

    memcpy(tx_frame_buffer + sizeof(eth_hdr_t), payload, len);

    uint32_t total_len = sizeof(eth_hdr_t) + len;
    if (total_len < 60) {
        memset(tx_frame_buffer + total_len, 0, 60 - total_len);
        total_len = 60;
    }

    return rtl8139_send_packet(tx_frame_buffer, total_len);
}

void net_eth_receive(const uint8_t* frame, uint32_t len) {
    if (!frame || len < sizeof(eth_hdr_t) || len > 1514) return;

    static uint8_t rx_frame_buf[1536] __attribute__((aligned(4)));
    memcpy(rx_frame_buf, frame, len);

    eth_hdr_t* eth = (eth_hdr_t*)rx_frame_buf;
    uint16_t ethertype = ntohs(eth->ethertype);
    const uint8_t* payload = rx_frame_buf + sizeof(eth_hdr_t);
    uint32_t payload_len = len - sizeof(eth_hdr_t);

    if (ethertype == ETH_TYPE_ARP) {
        arp_handle_packet(payload, payload_len);
    } else if (ethertype == ETH_TYPE_IPV4) {
        ip_receive(payload, payload_len);
    }
}
