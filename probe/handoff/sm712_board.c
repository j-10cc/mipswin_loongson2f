#include "sm712_board.h"
#include "pmon_pci.h"

#define BONITO 0xbfe00000u
#define BONITO_ID 0x0000104au
#define SM712_TAG 0x00004000u
#define SM712_ID 0x0712126fu
#define VPR_OFFSET 0x0040c000u
#define PCI_WINDOW_BYTES 0x04000000u
#define PCI_WINDOW_CPU 0xb0000000u

static __attribute__((noinline, noclone)) uint32_t video_mmio_read32(uint32_t address)
{
    return *(const volatile uint32_t *)(uintptr_t)address;
}

uint32_t sm712_read_mode(struct sm712_mode *mode)
{
    if (!pmon_pci_known_firmware())
        return 2;

    mode->bridge_id = video_mmio_read32(BONITO);
    mode->pcimap = *(const volatile uint32_t *)(uintptr_t)(BONITO + 0x110u);
    mode->display_id = pmon_pci_read32(SM712_TAG, 0);
    mode->matches = (mode->bridge_id == BONITO_ID ? 1u : 0u) |
                    (mode->display_id == SM712_ID ? 2u : 0u);
    if (mode->matches != 3u)
        return 3;
    mode->command = pmon_pci_read32(SM712_TAG, 4);
    mode->raw_bar = pmon_pci_read32(SM712_TAG, 0x10);
    const uint32_t bar = mode->raw_bar & 0xfffffff0u;
    if (!(mode->command & 2u) || (mode->raw_bar & 7u) || (bar & 0x00ffffffu) || bar == 0)
        return 4;

    const uint32_t pci_window = bar / PCI_WINDOW_BYTES;
    uint32_t base = 0;
    for (unsigned i = 0; i < 3; ++i) {
        if (((mode->pcimap >> (i * 6u)) & 0x3fu) != pci_window)
            continue;
        if (base != 0)
            return 5;
        base = PCI_WINDOW_CPU + i * PCI_WINDOW_BYTES + bar % PCI_WINDOW_BYTES;
    }
    if (base == 0)
        return 5;

    mode->base = base;
    const uint32_t vpr = base + VPR_OFFSET;
    mode->vpr = vpr;
    mode->format = video_mmio_read32(vpr);
    mode->start = video_mmio_read32(vpr + 0x0cu);
    mode->pitch = video_mmio_read32(vpr + 0x10u);
    mode->graphics = video_mmio_read32(vpr + 0x40u);
    const uint32_t stride = (mode->pitch & 0xffffu) * 8u;
    if (mode->format == UINT32_MAX || mode->start == UINT32_MAX || mode->pitch == UINT32_MAX ||
        mode->graphics == UINT32_MAX || !stride)
        return 6;
    mode->stride = stride;
    return 0;
}

bool sm712_matches_pmon_mode(const struct sm712_mode *mode)
{
    return (mode->raw_bar & 0xfffffff0u) == 0x04000000u && mode->base == 0xb4000000u &&
           mode->format == 0x00020000u && mode->start == 0 && mode->pitch == 0x01020100u &&
           mode->graphics == 0;
}
