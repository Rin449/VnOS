#include "ata.h"
#include "vga_driver.h"

#define ATA_DATA        0x1F0
#define ATA_ERROR       0x1F1   /* (đọc) / Features (ghi) */
#define ATA_SECCOUNT    0x1F2
#define ATA_LBA_LO      0x1F3
#define ATA_LBA_MID     0x1F4
#define ATA_LBA_HI      0x1F5
#define ATA_DRIVE_HEAD  0x1F6
#define ATA_STATUS      0x1F7
#define ATA_CMD         0x1F7
#define ATA_DEV_CTRL    0x3F6   /* Device Control / Alt Status */

#define ATA_SR_BSY  0x80    /* Drive đang bận */
#define ATA_SR_DRDY 0x40    /* Drive Ready */
#define ATA_SR_DF   0x20    /* Drive Fault */
#define ATA_SR_ERR  0x01    /* Error */
#define ATA_SR_DRQ  0x08    /* Data Request — sẵn sàng truyền */

#define ATA_CMD_READ    0x20
#define ATA_CMD_WRITE   0x30
#define ATA_CMD_FLUSH   0xE7

#define ATA_TIMEOUT     100000

static inline unsigned char ata_alt_status(void) {
    return inb(ATA_DEV_CTRL);
}

static inline void ata_delay400(void) {
    ata_alt_status(); ata_alt_status();
    ata_alt_status(); ata_alt_status();
}

static int ata_wait_bsy(void) {
    for (int i = 0; i < ATA_TIMEOUT; i++) {
        unsigned char s = inb(ATA_STATUS);
        if (s == 0xFF) return ATA_ERR_NODEV;
        if (!(s & ATA_SR_BSY)) return ATA_OK;
    }
    return ATA_ERR_TIMEOUT;
}

static int ata_wait_drq(void) {
    for (int i = 0; i < ATA_TIMEOUT; i++) {
        unsigned char s = inb(ATA_STATUS);
        if (s == 0xFF)              return ATA_ERR_NODEV;
        if (s & (ATA_SR_ERR | ATA_SR_DF)) {
            inb(ATA_ERROR);
            return ATA_ERR_DRIVE;
        }
        if (s & (ATA_SR_ERR || ATA_SR_DF)) return ATA_ERR_DRIVE;
        if (s & ATA_SR_DRQ) return ATA_OK;
    }
    return ATA_ERR_TIMEOUT;
}
static int ata_check_error(void) {
    unsigned char s = inb(ATA_STATUS);
    if (s & (ATA_SR_ERR | ATA_SR_DF)) {
        inb(ATA_ERROR);
        return ATA_ERR_DRIVE;
    }
    return ATA_OK;
}

static int ata_select_drive(unsigned int lba) {
    outb(ATA_DRIVE_HEAD, 0xE0 | ((lba >> 24) & 0x0F));
    if (lba > 0x0FFFFFFF) return ATA_ERR_LBA;
    ata_delay400();
    return ata_wait_bsy();
}
static void ata_send_lba(unsigned int lba, unsigned int count) {
    outb(ATA_SECCOUNT, (unsigned char)count);
    outb(ATA_LBA_LO,   (unsigned char) lba);
    outb(ATA_LBA_MID,  (unsigned char)(lba >>  8));
    outb(ATA_LBA_HI,   (unsigned char)(lba >> 16));
}

int ata_read_sectors(unsigned int lba, unsigned int count, unsigned short* buffer) {
    if (count == 0) return ATA_OK;
    asm volatile("cli");
    int err;
    err = ata_select_drive(lba);
    if (err) { asm volatile("sti"); return err; }
    ata_send_lba(lba, count);
    outb(ATA_CMD, ATA_CMD_READ);
    ata_delay400();
    for (unsigned int s = 0; s < count; s++) {
        err = ata_wait_drq();
        if (err) { asm volatile("sti"); return err; }
        for (int i = 0; i < 256; i++) {
            buffer[s * 256 + i] = inw(ATA_DATA);
        }
        ata_delay400();
    }
    err = ata_check_error();
    asm volatile("sti");
    return err;
}

int ata_write_sectors(unsigned int lba, unsigned int count, const unsigned short* buffer) {
    if (count == 0) return ATA_OK;
    asm volatile("cli");
    int err;
    err = ata_select_drive(lba);
    if (err) { asm volatile("sti"); return err; }
    ata_send_lba(lba, count);
    outb(ATA_CMD, ATA_CMD_WRITE);
    ata_delay400();
    for (unsigned int s = 0; s < count; s++) {
        err = ata_wait_drq();
        if (err) { asm volatile("sti"); return err; }
        for (int i = 0; i < 256; i++) {
            outw(ATA_DATA, buffer[s * 256 + i]);
        }
        ata_delay400();
    }
    outb(ATA_CMD, ATA_CMD_FLUSH);
    ata_delay400();
    err = ata_wait_bsy();
    if (err == ATA_OK) err = ata_check_error();
    asm volatile("sti");
    return err;
}