#ifndef LOONGSON_PMON_PCI_H
#define LOONGSON_PMON_PCI_H

#include <stdint.h>

uint32_t pmon_pci_read32(uint32_t tag, uint32_t offset);
int pmon_pci_known_firmware(void);

#endif
