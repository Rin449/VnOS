#ifndef PCI_H
#define PCI_H

#include "klib.h"
#include "vga_driver.h"

#define PCI_CONFIG_ADDRESS  0xCF8
#define PCI_CONFIG_DATA     0xCFC

typedef struct {
    uint8_t  bus;
    uint8_t  device;
    uint8_t  function;
    uint16_t vendor_id;
    uint16_t device_id;
    uint16_t command;
    uint16_t status;
    uint8_t  revision_id;
    uint8_t  prog_if;
    uint8_t  subclass;
    uint8_t  class_code;
    uint32_t bar0;
    uint8_t  irq;
} pci_device_t;

uint32_t pci_read(uint8_t bus, uint8_t device, uint8_t func, uint8_t offset);
void     pci_write(uint8_t bus, uint8_t device, uint8_t func, uint8_t offset, uint32_t value);
int      pci_find_device(uint16_t vendor_id, uint16_t device_id, pci_device_t* dev_out);

#endif
