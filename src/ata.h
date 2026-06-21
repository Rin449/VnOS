#ifndef ATA_H
#define ATA_H


#define ATA_OK           0
#define ATA_ERR_TIMEOUT -1
#define ATA_ERR_NODEV   -2
#define ATA_ERR_DRIVE   -3
#define ATA_ERR_LBA     -4
#define ATA_ERR_RANGE   -5

int ata_read_sectors (unsigned int lba, unsigned int count,
                      unsigned short* buffer);

int ata_write_sectors(unsigned int lba, unsigned int count,
                      const unsigned short* buffer);

static inline int ata_read_sector (unsigned int lba, unsigned short* buf)
    { return ata_read_sectors (lba, 1, buf); }
static inline int ata_write_sector(unsigned int lba, unsigned short* buf)
    { return ata_write_sectors(lba, 1, (const unsigned short*)buf); }

#endif /* ATA_H */