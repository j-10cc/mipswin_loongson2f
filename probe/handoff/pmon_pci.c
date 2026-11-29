#include "pmon_pci.h"

int pmon_pci_known_firmware(void)
{
    /* Fingerprints of the GP setup, PCI reader, and CS5536 helpers/dispatch. */
    static const struct {
        uint32_t address, length, hash;
    } ranges[] = {
        {0x80010018u, 0x0008u, 0xadad7280u},
        {0x80075018u, 0x02b0u, 0x9e2899c7u},
        {0x800755c4u, 0x2ac8u, 0xe9105008u},
        {0x800a0ff8u, 0x0020u, 0x7d5c8940u},
    };
    for (uint32_t i = 0; i < sizeof(ranges) / sizeof(*ranges); ++i) {
        const volatile uint8_t *bytes = (const volatile uint8_t *)(uintptr_t)ranges[i].address;
        uint32_t hash = 0x811c9dc5u;
        for (uint32_t j = 0; j < ranges[i].length; ++j)
            hash = (hash ^ bytes[j]) * 0x01000193u;
        if (hash != ranges[i].hash)
            return 0;
    }
    return 1;
}
