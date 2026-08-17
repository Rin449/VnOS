#ifndef ICMP_H
#define ICMP_H

#include "klib.h"
#include "net.h"
#include "ip.h"

#define ICMP_TYPE_ECHO_REPLY   0
#define ICMP_TYPE_ECHO_REQUEST 8

typedef struct __attribute__((packed)) {
    uint8_t  type;
    uint8_t  code;
    uint16_t checksum;
    uint16_t id;
    uint16_t sequence;
} icmp_hdr_t;

int  icmp_send_ping(uint32_t dst_ip);
void icmp_handle_packet(const void* data, uint32_t len, uint32_t src_ip);

#endif
