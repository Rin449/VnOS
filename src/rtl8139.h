#ifndef RTL8139_H
#define RTL8139_H

#include "klib.h"
#include "vga_driver.h"
#include "pci.h"

// Register offsets
#define RTL_MAC0        0x00
#define RTL_MAR0        0x08
#define RTL_TSD0        0x10
#define RTL_TSD1        0x14
#define RTL_TSD2        0x18
#define RTL_TSD3        0x1C
#define RTL_TSAD0       0x20
#define RTL_TSAD1       0x24
#define RTL_TSAD2       0x28
#define RTL_TSAD3       0x2C
#define RTL_RBSTART     0x30
#define RTL_CMD         0x37
#define RTL_CAPR        0x38
#define RTL_CBR         0x3A
#define RTL_IMR         0x3C
#define RTL_ISR         0x3E
#define RTL_TCR         0x40
#define RTL_RCR         0x44
#define RTL_CONFIG1     0x52

#define RX_BUF_SIZE     8192
#define RX_BUF_ALLOC    (8192 + 16 + 1500)

typedef struct {
    uint16_t io_base;
    uint8_t  irq;
    uint8_t  mac[6];
    uint32_t rx_phys;
    uint8_t* rx_virt;
    uint16_t rx_offset;
    uint8_t  current_tx_desc;
    uint32_t tx_phys[4];
    uint8_t* tx_virt[4];
    uint32_t rx_packets;
    uint32_t tx_packets;
} rtl8139_dev_t;

extern rtl8139_dev_t rtl8139_device;

int  rtl8139_init(void);
void rtl8139_irq_handler_c(void);
int  rtl8139_send_packet(const void* data, uint32_t len);
void rtl8139_print_info(void);

#endif
