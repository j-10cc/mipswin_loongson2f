#ifndef NT351_ARC_QEMU_IDE_H
#define NT351_ARC_QEMU_IDE_H

#include <stdint.h>

#define ARC_QEMU_IDE_SECTOR_SIZE 512u

/* QEMU Malta primary IDE master. context is unused, and sector holds 512 bytes. */
uint32_t arc_ide_master_sectors(void);
int32_t arc_qemu_ide_read(void *context, uint32_t lba, uint8_t *sector);

#endif
