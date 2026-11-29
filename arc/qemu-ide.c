#include "arc.h"
#include "qemu-ide.h"
#include "../tools/qemu-malta-ata.h"

_Static_assert(ARC_QEMU_IDE_SECTOR_SIZE == MALTA_ATA_SECTOR_SIZE, "ATA sector size");

int32_t arc_qemu_ide_read(void *context, uint32_t lba, uint8_t *sector)
{
    if (!sector || lba > ATA_LBA28_MAX)
        return ARC_EINVAL;
    const bool okay = malta_ata_read_primary_drive((uintptr_t)context, lba, sector);
#ifdef ARC_PMON_NATIVE
    (void)*(const volatile uint8_t *)(uintptr_t)(ATA_PCI_IO_KSEG1 + ATA_COMMAND);
    malta_ata_write_port(ATA_ALT_STATUS_CONTROL, 0);
#endif
    return okay ? ARC_SUCCESS : ARC_EIO;
}

#ifdef ARC_PMON_SETUP
uint32_t arc_ide_master_sectors(void)
{
    uint32_t count = 0;
    if (!malta_ata_wait(0, ATA_STATUS_DRQ, false))
        return 0;
    malta_ata_write_port(ATA_ALT_STATUS_CONTROL, ATA_CONTROL_NIEN);
    malta_ata_write_port(ATA_DEVICE, ATA_DEVICE_MASTER_LBA);
    malta_ata_settle();
    malta_ata_write_port(ATA_COMMAND, 0xec); /* IDENTIFY DEVICE */
    malta_ata_settle();
    if (malta_ata_wait(ATA_STATUS_DRQ, 0, true)) {
        const volatile uint16_t *data = (void *)(uintptr_t)(ATA_PCI_IO_KSEG1 + ATA_DATA);
        for (unsigned i = 0; i < 256; ++i) {
            const uint32_t word = *data;
            if (i == 60) count = word;
            if (i == 61) count |= word << 16;
        }
        if (!malta_ata_wait(ATA_STATUS_DRDY, ATA_STATUS_DRQ, true))
            count = 0;
    }
    (void)*(const volatile uint8_t *)(uintptr_t)(ATA_PCI_IO_KSEG1 + ATA_COMMAND);
    malta_ata_write_port(ATA_ALT_STATUS_CONTROL, 0);
    return count <= ATA_LBA28_MAX + 1u ? count : ATA_LBA28_MAX + 1u;
}
#endif
