#ifndef UDP_H
#define UDP_H

#include "klib.h"
#include "net.h"
#include "ip.h"

typedef struct __attribute__((packed)) {
    uint16_t src_port;
    uint16_t dst_port;
    uint16_t len;
    uint16_t checksum;
} udp_hdr_t;

int  udp_send(uint32_t dst_ip, uint16_t src_port, uint16_t dst_port, const void* payload, uint32_t len);
void udp_handle_packet(const void* data, uint32_t len, uint32_t src_ip);

#endif
