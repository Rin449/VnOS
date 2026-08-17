#include "arp.h"
#include "rtl8139.h"

uint32_t net_our_ip = 0;
arp_entry_t arp_cache[ARP_CACHE_SIZE];

extern unsigned int timer_ticks;

void arp_init(void) {
    for (int i = 0; i < ARP_CACHE_SIZE; i++) {
        arp_cache[i].valid = 0;
        arp_cache[i].ip = 0;
        memset(arp_cache[i].mac, 0, 6);
        arp_cache[i].timestamp = 0;
    }
    // Default IP: 10.0.2.15 (standard QEMU user network IP)
    net_our_ip = parse_ip("10.0.2.15");
}

void arp_set_ip(uint32_t ip) {
    net_our_ip = ip;
}

int arp_lookup(uint32_t ip, uint8_t mac_out[6]) {
    for (int i = 0; i < ARP_CACHE_SIZE; i++) {
        if (arp_cache[i].valid && arp_cache[i].ip == ip) {
            if (timer_ticks - arp_cache[i].timestamp < ARP_TIMEOUT_TICKS) {
                if (mac_out) memcpy(mac_out, arp_cache[i].mac, 6);
                return 1;
            } else {
                arp_cache[i].valid = 0; // Expired
            }
        }
    }
    return 0;
}

void arp_insert(uint32_t ip, const uint8_t mac[6]) {
    if (ip == 0 || !mac) return;

    // Check if IP already exists in cache
    for (int i = 0; i < ARP_CACHE_SIZE; i++) {
        if (arp_cache[i].valid && arp_cache[i].ip == ip) {
            memcpy(arp_cache[i].mac, mac, 6);
            arp_cache[i].timestamp = timer_ticks;
            return;
        }
    }

    // Find first empty slot
    int slot = -1;
    for (int i = 0; i < ARP_CACHE_SIZE; i++) {
        if (!arp_cache[i].valid) {
            slot = i;
            break;
        }
    }

    // If cache full, replace oldest entry
    if (slot == -1) {
        uint32_t oldest_time = 0xFFFFFFFF;
        slot = 0;
        for (int i = 0; i < ARP_CACHE_SIZE; i++) {
            if (arp_cache[i].timestamp < oldest_time) {
                oldest_time = arp_cache[i].timestamp;
                slot = i;
            }
        }
    }

    arp_cache[slot].ip = ip;
    memcpy(arp_cache[slot].mac, mac, 6);
    arp_cache[slot].timestamp = timer_ticks;
    arp_cache[slot].valid = 1;
}

void arp_send_request(uint32_t target_ip) {
    arp_pkt_t arp;
    arp.hw_type = htons(ARP_HARDWARE_ETH);
    arp.proto_type = htons(ARP_PROTO_IPV4);
    arp.hw_len = 6;
    arp.proto_len = 4;
    arp.opcode = htons(ARP_OP_REQUEST);

    memcpy(arp.src_mac, rtl8139_device.mac, 6);
    arp.src_ip = net_our_ip;
    memset(arp.dst_mac, 0x00, 6);
    arp.dst_ip = target_ip;

    print_string("[ARP] Sending Request: Who has ");
    print_ip(target_ip);
    print_string("? Tell ");
    print_ip(net_our_ip);
    print_string("\r\n");

    net_eth_send(ETH_BROADCAST_MAC, ETH_TYPE_ARP, &arp, sizeof(arp));
}

void arp_send_reply(uint32_t target_ip, const uint8_t target_mac[6]) {
    arp_pkt_t arp;
    arp.hw_type = htons(ARP_HARDWARE_ETH);
    arp.proto_type = htons(ARP_PROTO_IPV4);
    arp.hw_len = 6;
    arp.proto_len = 4;
    arp.opcode = htons(ARP_OP_REPLY);

    memcpy(arp.src_mac, rtl8139_device.mac, 6);
    arp.src_ip = net_our_ip;
    memcpy(arp.dst_mac, target_mac, 6);
    arp.dst_ip = target_ip;

    print_string("[ARP] Sending Reply to ");
    print_ip(target_ip);
    print_string("\r\n");

    net_eth_send(target_mac, ETH_TYPE_ARP, &arp, sizeof(arp));
}

void arp_handle_packet(const void* data, uint32_t len) {
    if (!data || len < sizeof(arp_pkt_t)) return;

    const arp_pkt_t* arp = (const arp_pkt_t*)data;
    uint16_t hw = ntohs(arp->hw_type);
    uint16_t proto = ntohs(arp->proto_type);
    uint16_t op = ntohs(arp->opcode);

    if (hw != ARP_HARDWARE_ETH || proto != ARP_PROTO_IPV4) return;

    // Learn sender mapping
    arp_insert(arp->src_ip, arp->src_mac);

    print_string("[ARP] Learned: ");
    print_ip(arp->src_ip);
    print_string(" -> ");
    print_mac(arp->src_mac);
    print_string("\r\n");

    if (op == ARP_OP_REQUEST && arp->dst_ip == net_our_ip) {
        print_string("[ARP] Who-has request for our IP! Replying...\r\n");
        arp_send_reply(arp->src_ip, arp->src_mac);
    }
}

void arp_print_table(void) {
    print_string("\r\n--- ARP Cache Table ---\r\n");
    print_string("Our IP: ");
    print_ip(net_our_ip);
    print_string("\r\n");

    int count = 0;
    for (int i = 0; i < ARP_CACHE_SIZE; i++) {
        if (arp_cache[i].valid) {
            count++;
            print_string("  ");
            print_ip(arp_cache[i].ip);
            print_string(" -> ");
            print_mac(arp_cache[i].mac);
            print_string(" (age: ");
            print_uint((timer_ticks - arp_cache[i].timestamp) / 100);
            print_string("s)\r\n");
        }
    }
    if (count == 0) {
        print_string("  [Cache is empty]\r\n");
    }
    print_string("-----------------------\r\n");
}
