#include "rtl8139.h"
#include "pmm.h"
#include "net.h"

rtl8139_dev_t rtl8139_device;

extern void pic_unmask_irq(uint8_t irq);
extern void register_irq_handler(uint8_t irq, void (*handler)(void));

int rtl8139_init(void) {
    pci_device_t pci_dev;
    if (!pci_find_device(0x10EC, 0x8139, &pci_dev)) {
        print_string("RTL8139: Card not found on PCI bus.\r\n");
        return -1;
    }

    rtl8139_device.io_base = (uint16_t)(pci_dev.bar0 & ~0x3);
    rtl8139_device.irq = pci_dev.irq;
    rtl8139_device.rx_offset = 0;
    rtl8139_device.current_tx_desc = 0;
    rtl8139_device.rx_packets = 0;
    rtl8139_device.tx_packets = 0;

    print_string("RTL8139: Card found at PCI ");
    print_uint(pci_dev.bus);
    print_string(":");
    print_uint(pci_dev.device);
    print_string(":");
    print_uint(pci_dev.function);
    print_string(" [IO Base: 0x");
    print_uint(rtl8139_device.io_base);
    print_string(", IRQ: ");
    print_uint(rtl8139_device.irq);
    print_string("]\r\n");

    // Enable Bus Master + I/O Space
    uint16_t cmd = pci_read(pci_dev.bus, pci_dev.device, pci_dev.function, 0x04) & 0xFFFF;
    cmd |= (1 << 0) | (1 << 2);
    pci_write(pci_dev.bus, pci_dev.device, pci_dev.function, 0x04, cmd);

    // 1. Power on
    outb(rtl8139_device.io_base + RTL_CONFIG1, 0x00);

    // 2. Soft reset
    outb(rtl8139_device.io_base + RTL_CMD, 0x10);
    while (inb(rtl8139_device.io_base + RTL_CMD) & 0x10);

    // 3. Read MAC Address
    for (int i = 0; i < 6; i++) {
        rtl8139_device.mac[i] = inb(rtl8139_device.io_base + RTL_MAC0 + i);
    }

    print_string("RTL8139: MAC Address: ");
    for (int i = 0; i < 6; i++) {
        uint8_t b = rtl8139_device.mac[i];
        char hex[3];
        static const char hex_chars[] = "0123456789ABCDEF";
        hex[0] = hex_chars[(b >> 4) & 0x0F];
        hex[1] = hex_chars[b & 0x0F];
        hex[2] = '\0';
        print_string(hex);
        if (i < 5) print_string(":");
    }
    print_string("\r\n");

    // 4. Allocate RX Buffer (3 contiguous frames = 12KB)
    rtl8139_device.rx_phys = pmm_alloc_contiguous(3);
    if (!rtl8139_device.rx_phys) {
        print_string("RTL8139: Failed to allocate RX buffer!\r\n");
        return -1;
    }
    rtl8139_device.rx_virt = (uint8_t*)rtl8139_device.rx_phys;
    memset(rtl8139_device.rx_virt, 0, 12288);

    outl(rtl8139_device.io_base + RTL_RBSTART, rtl8139_device.rx_phys);

    // 5. Allocate TX Buffers (2 contiguous frames = 8KB, 2KB per descriptor)
    uint32_t tx_base = pmm_alloc_contiguous(2);
    if (!tx_base) {
        print_string("RTL8139: Failed to allocate TX buffers!\r\n");
        return -1;
    }
    for (int i = 0; i < 4; i++) {
        rtl8139_device.tx_phys[i] = tx_base + (i * 2048);
        rtl8139_device.tx_virt[i] = (uint8_t*)rtl8139_device.tx_phys[i];
        memset(rtl8139_device.tx_virt[i], 0, 2048);
    }

    // 6. Configure Receive (RCR): Accept Broadcast, Multicast, My Phys, Promiscuous + WRAP
    outl(rtl8139_device.io_base + RTL_RCR, 0x0F | (1 << 7));

    // 7. Configure Transmit (TCR): DMA burst size 1024
    outl(rtl8139_device.io_base + RTL_TCR, 0x03000700);

    // 8. Enable TX + RX
    outb(rtl8139_device.io_base + RTL_CMD, 0x0C);

    // 9. Enable Interrupts (RxOK | TxOK)
    outw(rtl8139_device.io_base + RTL_IMR, 0x0005);

    // 10. Register IRQ Handler & Unmask PIC
    register_irq_handler(rtl8139_device.irq, rtl8139_irq_handler_c);
    pic_unmask_irq(rtl8139_device.irq);

    print_string("RTL8139: Driver initialized successfully.\r\n");
    return 0;
}

void rtl8139_irq_handler_c(void) {
    uint16_t status = inw(rtl8139_device.io_base + RTL_ISR);
    outw(rtl8139_device.io_base + RTL_ISR, status); // ACK interrupt

    if (status & 0x01) { // RxOK
        while ((inb(rtl8139_device.io_base + RTL_CMD) & 0x01) == 0) { // Rx buffer not empty
            uint16_t cur = rtl8139_device.rx_offset;
            uint32_t header = *(uint32_t*)(rtl8139_device.rx_virt + cur);
            uint16_t rx_status = header & 0xFFFF;
            uint16_t rx_length = (header >> 16) & 0xFFFF;

            if (!(rx_status & 0x01) || rx_length == 0 || rx_length > 1536) {
                int bad_capr = (int)rtl8139_device.rx_offset - 16;
                if (bad_capr < 0) bad_capr += RX_BUF_SIZE;
                outw(rtl8139_device.io_base + RTL_CAPR, (uint16_t)bad_capr);
                break;
            }

            rtl8139_device.rx_packets++;

            // Forward received frame (skipping 4-byte header, excluding 4-byte CRC)
            if (rx_length > 8) {
                net_eth_receive(rtl8139_device.rx_virt + cur + 4, rx_length - 4);
            }

            // Advance offset
            cur = (cur + rx_length + 4 + 3) & ~3;
            cur %= RX_BUF_SIZE;
            rtl8139_device.rx_offset = cur;

            int capr = (int)cur - 16;
            if (capr < 0) capr += RX_BUF_SIZE;
            outw(rtl8139_device.io_base + RTL_CAPR, (uint16_t)capr);
        }
    }

    if (status & 0x04) { // TxOK
        rtl8139_device.tx_packets++;
    }
}

static volatile int tx_busy = 0;

int rtl8139_send_packet(const void* data, uint32_t len) {
    if (!data || len == 0 || len > 1792) return -1;
    if (rtl8139_device.io_base == 0) return -1;

    if (tx_busy) return -1;
    tx_busy = 1;

    int desc = rtl8139_device.current_tx_desc % 4;

    memcpy(rtl8139_device.tx_virt[desc], data, len);

    // Set physical address in TSAD
    outl(rtl8139_device.io_base + RTL_TSAD0 + (desc * 4), rtl8139_device.tx_phys[desc]);

    // Set length & clear OWN bit in TSD
    outl(rtl8139_device.io_base + RTL_TSD0 + (desc * 4), len & 0x1FFF);

    rtl8139_device.current_tx_desc = (rtl8139_device.current_tx_desc + 1) % 4;

    tx_busy = 0;
    return 0;
}

void rtl8139_print_info(void) {
    if (rtl8139_device.io_base == 0) {
        print_string("RTL8139: Device not active.\r\n");
        return;
    }
    print_string("\r\n--- RTL8139 Network Status ---\r\n");
    print_string("IO Base: 0x");
    print_hex(rtl8139_device.io_base);
    print_string("\r\nIRQ: ");
    print_uint(rtl8139_device.irq);
    print_string("\r\nMAC: ");
    for (int i = 0; i < 6; i++) {
        uint8_t b = rtl8139_device.mac[i];
        static const char hex_chars[] = "0123456789ABCDEF";
        char buf[3];
        buf[0] = hex_chars[(b >> 4) & 0x0F];
        buf[1] = hex_chars[b & 0x0F];
        buf[2] = '\0';
        print_string(buf);
        if (i < 5) print_string(":");
    }
    print_string("\r\nRX Packets: ");
    print_uint(rtl8139_device.rx_packets);
    print_string("\r\nTX Packets: ");
    print_uint(rtl8139_device.tx_packets);
    print_string("\r\n------------------------------\r\n");
}
