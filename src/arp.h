#ifndef ARP_H
#define ARP_H

#include "klib.h"
#include "net.h"

#define ARP_HARDWARE_ETH 0x0001
#define ARP_PROTO_IPV4   0x0800
#define ARP_OP_REQUEST   1
#define ARP_OP_REPLY     2

#define ARP_CACHE_SIZE   16
#define ARP_TIMEOUT_TICKS (600 * 100) // 10 minutes at 100Hz

typedef struct __attribute__((packed)) {
    uint16_t hw_type;
    uint16_t proto_type;
    uint8_t  hw_len;
    uint8_t  proto_len;
    uint16_t opcode;
    uint8_t  src_mac[6];
    uint32_t src_ip;
    uint8_t  dst_mac[6];
    uint32_t dst_ip;
} arp_pkt_t;

typedef struct {
    uint32_t ip;
    uint8_t  mac[6];
    uint32_t timestamp;
    int      valid;
} arp_entry_t;

extern uint32_t net_our_ip;
extern arp_entry_t arp_cache[ARP_CACHE_SIZE];

void arp_init(void);
void arp_set_ip(uint32_t ip);
int  arp_lookup(uint32_t ip, uint8_t mac_out[6]);
void arp_insert(uint32_t ip, const uint8_t mac[6]);
void arp_send_request(uint32_t target_ip);
void arp_send_reply(uint32_t target_ip, const uint8_t target_mac[6]);
void arp_handle_packet(const void* data, uint32_t len);
void arp_print_table(void);

#endif
