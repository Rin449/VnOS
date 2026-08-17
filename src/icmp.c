#include "icmp.h"

static uint16_t ping_seq = 1;

int icmp_send_ping(uint32_t dst_ip) {
    static uint8_t buffer[64];
    icmp_hdr_t* icmp = (icmp_hdr_t*)buffer;

    const char* ping_data = "VnOS Ping Payload 1234567890";
    uint32_t payload_len = strlen(ping_data);
    uint32_t total_len = sizeof(icmp_hdr_t) + payload_len;

    uint16_t seq = ping_seq++;
    icmp->type = ICMP_TYPE_ECHO_REQUEST;
    icmp->code = 0;
    icmp->checksum = 0;
    icmp->id = htons(0x1234);
    icmp->sequence = htons(seq);

    memcpy(buffer + sizeof(icmp_hdr_t), ping_data, payload_len);

    icmp->checksum = net_checksum(buffer, total_len);

    return ip_send(dst_ip, IP_PROTO_ICMP, buffer, total_len);
}

void icmp_handle_packet(const void* data, uint32_t len, uint32_t src_ip) {
    if (!data || len < sizeof(icmp_hdr_t) || len > 1480) return;

    if (net_checksum(data, len) != 0) {
        print_string("[ICMP] Invalid checksum, dropping packet.\r\n");
        return;
    }

    const icmp_hdr_t* icmp = (const icmp_hdr_t*)data;

    if (icmp->type == ICMP_TYPE_ECHO_REQUEST) {
        static uint8_t reply_buf[1500] __attribute__((aligned(4)));
        if (len > sizeof(reply_buf)) return;

        memcpy(reply_buf, data, len);
        icmp_hdr_t* reply_icmp = (icmp_hdr_t*)reply_buf;

        reply_icmp->type = ICMP_TYPE_ECHO_REPLY;
        reply_icmp->code = 0;
        reply_icmp->checksum = 0;
        reply_icmp->checksum = net_checksum(reply_buf, len);

        ip_send(src_ip, IP_PROTO_ICMP, reply_buf, len);
    } else if (icmp->type == ICMP_TYPE_ECHO_REPLY) {
        char msg[80];
        char ip_str[16];
        format_ip(src_ip, ip_str);

        strcpy(msg, "Reply from ");
        strcat(msg, ip_str);
        strcat(msg, ": bytes=32 seq=1\r\n");
        print_string(msg);
    }
}
