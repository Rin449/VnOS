#include "pci.h"

uint32_t pci_read(uint8_t bus, uint8_t device, uint8_t func, uint8_t offset) {
    uint32_t address = (1U << 31) | ((uint32_t)bus << 16) | ((uint32_t)device << 11) | ((uint32_t)func << 8) | (offset & 0xFC);
    outl(PCI_CONFIG_ADDRESS, address);
    return inl(PCI_CONFIG_DATA);
}

void pci_write(uint8_t bus, uint8_t device, uint8_t func, uint8_t offset, uint32_t value) {
    uint32_t address = (1U << 31) | ((uint32_t)bus << 16) | ((uint32_t)device << 11) | ((uint32_t)func << 8) | (offset & 0xFC);
    outl(PCI_CONFIG_ADDRESS, address);
    outl(PCI_CONFIG_DATA, value);
}

int pci_find_device(uint16_t vendor_id, uint16_t device_id, pci_device_t* dev_out) {
    for (uint16_t bus = 0; bus < 256; bus++) {
        for (uint8_t device = 0; device < 32; device++) {
            for (uint8_t func = 0; func < 8; func++) {
                uint32_t id = pci_read((uint8_t)bus, device, func, 0x00);
                uint16_t vendor = id & 0xFFFF;
                uint16_t dev_code = (id >> 16) & 0xFFFF;

                if (vendor == 0xFFFF) continue;

                if (vendor == vendor_id && dev_code == device_id) {
                    if (dev_out) {
                        dev_out->bus = (uint8_t)bus;
                        dev_out->device = device;
                        dev_out->function = func;
                        dev_out->vendor_id = vendor;
                        dev_out->device_id = dev_code;

                        uint32_t cmd_stat = pci_read((uint8_t)bus, device, func, 0x04);
                        dev_out->command = cmd_stat & 0xFFFF;
                        dev_out->status = (cmd_stat >> 16) & 0xFFFF;

                        uint32_t rev_class = pci_read((uint8_t)bus, device, func, 0x08);
                        dev_out->revision_id = rev_class & 0xFF;
                        dev_out->prog_if = (rev_class >> 8) & 0xFF;
                        dev_out->subclass = (rev_class >> 16) & 0xFF;
                        dev_out->class_code = (rev_class >> 24) & 0xFF;

                        dev_out->bar0 = pci_read((uint8_t)bus, device, func, 0x10);
                        dev_out->irq = pci_read((uint8_t)bus, device, func, 0x3C) & 0xFF;
                    }
                    return 1;
                }

                if (func == 0) {
                    uint32_t header_type = pci_read((uint8_t)bus, device, 0, 0x0C);
                    if (!((header_type >> 16) & 0x80)) {
                        break;
                    }
                }
            }
        }
    }
    return 0;
}
