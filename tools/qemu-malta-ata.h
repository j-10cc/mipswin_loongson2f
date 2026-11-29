#ifndef LOONGSON_QEMU_MALTA_ATA_H
#define LOONGSON_QEMU_MALTA_ATA_H

#define MALTA_ATA_SECTOR_SIZE 512u

#include <stdbool.h>
#include <stdint.h>

/* The test runner enters the guest directly, leaving GT64120 at its reset mapping. */
#if defined(QEMU_FULOONG)
#define ATA_PCI_IO_KSEG1 UINT32_C(0xbfd00000)
#elif !defined(ATA_PCI_IO_KSEG1)
#define ATA_PCI_IO_KSEG1 UINT32_C(0xb0000000)
#endif

enum {
    ATA_DATA = 0x1f0,
    ATA_SECTOR_COUNT = 0x1f2,
    ATA_LBA_LOW = 0x1f3,
    ATA_LBA_MID = 0x1f4,
    ATA_LBA_HIGH = 0x1f5,
    ATA_DEVICE = 0x1f6,
    ATA_COMMAND = 0x1f7,
    ATA_ALT_STATUS_CONTROL = 0x3f6,

    ATA_STATUS_ERR = 0x01,
    ATA_STATUS_DRQ = 0x08,
    ATA_STATUS_DF = 0x20,
    ATA_STATUS_DRDY = 0x40,
    ATA_STATUS_BSY = 0x80,
    ATA_CONTROL_NIEN = 0x02,
    ATA_DEVICE_MASTER_LBA = 0xe0,
    ATA_READ_SECTORS = 0x20,
    ATA_LBA28_MAX = 0x0fffffff,
    ATA_POLL_LIMIT = 1000000,
};

static inline __attribute__((always_inline)) void malta_ata_write_port(unsigned int port, uint8_t value)
{
    *(volatile uint8_t *)(uintptr_t)(ATA_PCI_IO_KSEG1 + port) = value;
}

static inline __attribute__((always_inline)) uint8_t malta_ata_status(void)
{
    return *(const volatile uint8_t *)(uintptr_t)(ATA_PCI_IO_KSEG1 + ATA_ALT_STATUS_CONTROL);
}

static inline __attribute__((always_inline)) void malta_ata_settle(void)
{
    for (unsigned int i = 0; i < 4; ++i)
        (void)malta_ata_status();
}

static inline __attribute__((always_inline)) bool malta_ata_wait(uint8_t set, uint8_t clear, bool command_in_progress)
{
    for (unsigned int i = 0; i < ATA_POLL_LIMIT; ++i) {
        uint8_t status = malta_ata_status();
        if (status == UINT8_MAX)
            return false;
        if (status & ATA_STATUS_BSY)
            continue;
        if (command_in_progress && (status & (ATA_STATUS_ERR | ATA_STATUS_DF)))
            return false;
        if ((status & (set | clear)) == set)
            return true;
    }
    return false;
}

static inline __attribute__((always_inline)) bool
malta_ata_read_primary_drive(unsigned int drive, uint32_t lba, uint8_t *sector)
{
    if (!sector || drive > 1 || lba > ATA_LBA28_MAX)
        return false;

    if (!malta_ata_wait(0, ATA_STATUS_DRQ, false))
        return false;

    malta_ata_write_port(ATA_ALT_STATUS_CONTROL, ATA_CONTROL_NIEN);
    malta_ata_write_port(ATA_DEVICE, (uint8_t)(ATA_DEVICE_MASTER_LBA | drive << 4 | (lba >> 24)));
    malta_ata_settle();
    if (!malta_ata_wait(ATA_STATUS_DRDY, ATA_STATUS_DRQ, false))
        return false;

    malta_ata_write_port(ATA_SECTOR_COUNT, 1);
    malta_ata_write_port(ATA_LBA_LOW, (uint8_t)lba);
    malta_ata_write_port(ATA_LBA_MID, (uint8_t)(lba >> 8));
    malta_ata_write_port(ATA_LBA_HIGH, (uint8_t)(lba >> 16));
    malta_ata_write_port(ATA_COMMAND, ATA_READ_SECTORS);
    malta_ata_settle();
    if (!malta_ata_wait(ATA_STATUS_DRQ, 0, true))
        return false;

    const volatile uint16_t *data = (const volatile uint16_t *)(uintptr_t)(ATA_PCI_IO_KSEG1 + ATA_DATA);
    for (unsigned int i = 0; i < MALTA_ATA_SECTOR_SIZE; i += 2) {
        uint16_t word = *data;
        sector[i] = (uint8_t)word;
        sector[i + 1] = (uint8_t)(word >> 8);
    }

    return malta_ata_wait(ATA_STATUS_DRDY, ATA_STATUS_DRQ, true);
}

static inline __attribute__((always_inline)) bool
malta_ata_read_primary(uint32_t lba, uint8_t *sector)
{
    return malta_ata_read_primary_drive(0, lba, sector);
}

#endif
