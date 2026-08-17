#ifndef NET_H
#define NET_H

#include "klib.h"
#include "vga_driver.h"

#define ETH_TYPE_IPV4 0x0800
#define ETH_TYPE_ARP  0x0806

typedef struct __attribute__((packed)) {
    uint8_t  dst_mac[6];
    uint8_t  src_mac[6];
    uint16_t ethertype;
} eth_hdr_t;

extern const uint8_t ETH_BROADCAST_MAC[6];

static inline uint16_t __attribute__((always_inline)) htons(uint16_t val) {
    return (uint16_t)((val << 8) | (val >> 8));
}

static inline uint16_t __attribute__((always_inline)) ntohs(uint16_t val) {
    return (uint16_t)((val << 8) | (val >> 8));
}

static inline uint32_t __attribute__((always_inline)) htonl(uint32_t val) {
    return ((val & 0x000000FF) << 24) |
           ((val & 0x0000FF00) << 8)  |
           ((val & 0x00FF0000) >> 8)  |
           ((val & 0xFF000000) >> 24);
}

static inline uint32_t __attribute__((always_inline)) ntohl(uint32_t val) {
    return htonl(val);
}

uint32_t parse_ip(const char* str);
void format_ip(uint32_t ip, char* out);
void print_mac(const uint8_t mac[6]);
void print_ip(uint32_t ip);

int net_eth_send(const uint8_t dst_mac[6], uint16_t ethertype, const void* payload, uint32_t len);
void net_eth_receive(const uint8_t* frame, uint32_t len);

#endif
