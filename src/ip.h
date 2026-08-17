#ifndef IP_H
#define IP_H

#include "klib.h"
#include "net.h"

#define IP_PROTO_ICMP 1
#define IP_PROTO_TCP  6
#define IP_PROTO_UDP  17

typedef struct __attribute__((packed)) {
    uint8_t  ver_ihl;
    uint8_t  tos;
    uint16_t tot_len;
    uint16_t id;
    uint16_t frag_off;
    uint8_t  ttl;
    uint8_t  protocol;
    uint16_t check;
    uint32_t src_ip;
    uint32_t dst_ip;
} ip_hdr_t;

uint16_t net_checksum(const void* data, size_t len);
int ip_send(uint32_t dst_ip, uint8_t protocol, const void* payload, uint32_t len);
void ip_receive(const uint8_t* packet, uint32_t len);

#endif
