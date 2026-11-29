/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Bounded SM712 model for the 8089B text-Setup path, QEMU 10.0.13.
 * Register semantics: LynxEM+ databook v1.3, SCR17/18 and VPR00/0C/10.
 * BAR layout: Linux sm712fb.c. PMON VPR values: sm893 hardware report.
 * Fixed 1024x600 panel; no timing/PLL, acceleration, overlay or migration.
 * pmon-profile is an explicit firmware handoff fixture, NOT chip power-on.
 */
#include "qemu/osdep.h"
#include "qemu/module.h"
#include "qemu/units.h"
#include "qemu/log.h"
#include "hw/pci/pci_device.h"
#include "hw/qdev-properties.h"
#include "migration/vmstate.h"
#include "ui/console.h"
#include "ui/pixel_ops.h"
#include "vga_int.h"

#define TYPE_SM712_8089B "sm712-8089b"
OBJECT_DECLARE_SIMPLE_TYPE(SM712State, SM712_8089B)
#define VRAM_BYTES (4 * MiB)
#define BAR_BYTES (16 * MiB)
#define VPR_BASE 0x40c000
#define IO_BASE 0x700000
#define PANEL_W 1024
#define PANEL_H 600

struct SM712State {
    PCIDevice parent;
    VGACommonState vga;
    MemoryRegion bar, linear, vpr_region, mmio_ports, ports, ports_lo, ports_hi, legacy;
    uint32_t vpr[32];
    uint8_t seq_index;
    uint8_t ext_seq[256];
    bool pmon_profile;
};

static bool mem_enabled(SM712State *s)
{
    return pci_get_word(s->parent.config + PCI_COMMAND) & PCI_COMMAND_MEMORY;
}

static uint64_t sm712_port_read(void *opaque, hwaddr off, unsigned size)
{
    SM712State *s = opaque;
    unsigned port = off + 0x3b0;
    if (port == 0x3c4) {
        return s->seq_index;
    }
    if (port == 0x3c5 && s->seq_index > 4) {
        return s->ext_seq[s->seq_index];
    }
    return vga_ioport_read(&s->vga, port);
}

static void sm712_port_write(void *opaque, hwaddr off, uint64_t value,
                             unsigned size)
{
    SM712State *s = opaque;
    unsigned port = off + 0x3b0;
    if (port == 0x3c4) {
        s->seq_index = value;
        if (value > 4) {
            return;
        }
    } else if (port == 0x3c5 && s->seq_index > 4) {
        /* Only SCR17/18 are implemented. Unknown extended registers must
         * not silently look like working mode-setting/acceleration logic. */
        if (s->seq_index == 0x17 || s->seq_index == 0x18) {
            s->ext_seq[s->seq_index] = value;
        } else {
            qemu_log_mask(LOG_UNIMP, "SM712: unimplemented SR%02x write\n",
                          s->seq_index);
        }
        return;
    }
    vga_ioport_write(&s->vga, port, value);
}

static const MemoryRegionOps sm712_port_ops = {
    .read = sm712_port_read, .write = sm712_port_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
    .impl = { .min_access_size = 1, .max_access_size = 1 },
};

static bool mmio_enabled(SM712State *s)
{
    return (s->ext_seq[0x17] & 2) && (s->ext_seq[0x18] & 1);
}

static uint64_t sm712_mmio_port_read(void *opaque, hwaddr off, unsigned size)
{
    SM712State *s = opaque;
    return mmio_enabled(s) ? sm712_port_read(s, off, size) : 0xff;
}

static void sm712_mmio_port_write(void *opaque, hwaddr off, uint64_t val,
                                  unsigned size)
{
    SM712State *s = opaque;
    if (mmio_enabled(s)) {
        sm712_port_write(s, off, val, size);
    }
}

static const MemoryRegionOps sm712_mmio_port_ops = {
    .read = sm712_mmio_port_read, .write = sm712_mmio_port_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
    .impl = { .min_access_size = 1, .max_access_size = 1 },
};

static uint64_t sm712_linear_read(void *opaque, hwaddr off, unsigned size)
{
    SM712State *s = opaque;
    uint64_t val = 0;
    if (!(s->ext_seq[0x18] & 1)) {
        return UINT64_MAX;
    }
    for (unsigned i = 0; i < size; ++i) {
        val |= (uint64_t)s->vga.vram_ptr[off + i] << (i * 8);
    }
    return val;
}

static void sm712_linear_write(void *opaque, hwaddr off, uint64_t val,
                               unsigned size)
{
    SM712State *s = opaque;
    if (!(s->ext_seq[0x18] & 1)) {
        return;
    }
    for (unsigned i = 0; i < size; ++i) {
        s->vga.vram_ptr[off + i] = val >> (i * 8);
    }
    memory_region_set_dirty(&s->vga.vram, off, size);
}

static const MemoryRegionOps sm712_linear_ops = {
    .read = sm712_linear_read, .write = sm712_linear_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 8, .unaligned = true },
    .impl = { .min_access_size = 1, .max_access_size = 8, .unaligned = true },
};

static bool legacy_enabled(SM712State *s, hwaddr off)
{
    if (!mem_enabled(s)) {
        return false;
    }
    if (s->ext_seq[0x18] & 1) {
        /* SCR18[5]: dual aperture only exposes A0000-AFFFF. */
        return !(s->ext_seq[0x18] & 0x20) && off < 0x10000;
    }
    return true;
}

static uint64_t sm712_legacy_read(void *opaque, hwaddr off, unsigned size)
{
    SM712State *s = opaque;
    if (!legacy_enabled(s, off)) {
        return 0xff;
    }
    if (s->ext_seq[0x18] & 0x10) {
        return s->vga.vram_ptr[off];
    }
    return vga_mem_ops.read(&s->vga, off, size);
}

static void sm712_legacy_write(void *opaque, hwaddr off, uint64_t val,
                               unsigned size)
{
    SM712State *s = opaque;
    if (!legacy_enabled(s, off)) {
        return;
    }
    if (s->ext_seq[0x18] & 0x10) {
        s->vga.vram_ptr[off] = val;
        memory_region_set_dirty(&s->vga.vram, off, 1);
    } else {
        vga_mem_ops.write(&s->vga, off, val, size);
    }
}

static const MemoryRegionOps sm712_legacy_ops = {
    .read = sm712_legacy_read, .write = sm712_legacy_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 4 },
    .impl = { .min_access_size = 1, .max_access_size = 1 },
};

static bool supported_vpr(hwaddr off)
{
    return off == 0 || off == 0xc || off == 0x10 || off == 0x40;
}

static uint64_t sm712_vpr_read(void *opaque, hwaddr off, unsigned size)
{
    SM712State *s = opaque;
    return mmio_enabled(s) && supported_vpr(off) ? s->vpr[off / 4] : UINT32_MAX;
}

static void sm712_vpr_write(void *opaque, hwaddr off, uint64_t val, unsigned size)
{
    SM712State *s = opaque;
    if (!mmio_enabled(s)) {
        return;
    }
    if (supported_vpr(off)) {
        s->vpr[off / 4] = val;
    } else {
        qemu_log_mask(LOG_UNIMP, "SM712: unimplemented VPR 0x%" HWADDR_PRIx "\n", off);
    }
}

static const MemoryRegionOps sm712_vpr_ops = {
    .read = sm712_vpr_read, .write = sm712_vpr_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 4, .max_access_size = 4 },
    .impl = { .min_access_size = 4, .max_access_size = 4 },
};

static void sm712_update(void *opaque)
{
    SM712State *s = opaque;
    DisplaySurface *surface = qemu_console_surface(s->vga.con);
    uint32_t start = (s->vpr[3] & 0x7ffff) * 8;
    uint32_t stride = (s->vpr[4] & 0x3ff) * 8;
    uint64_t end = (uint64_t)start + (PANEL_H - 1) * stride + PANEL_W * 2;
    bool valid = s->vpr[0] == 0x20000 && s->vpr[16] == 0 &&
                 (s->ext_seq[0x18] & 0x10) &&
                 stride >= PANEL_W * 2 && end <= VRAM_BYTES;
    /* Never keep a stale successful image after an unsupported mode write. */
    for (unsigned y = 0; y < PANEL_H; ++y) {
        uint32_t *dst = (uint32_t *)(surface_data(surface) + y * surface_stride(surface));
        for (unsigned x = 0; x < PANEL_W; ++x) {
            uint16_t pixel = valid ? lduw_le_p(s->vga.vram_ptr + start + y * stride + x * 2) : 0;
            unsigned r = pixel >> 11, g = (pixel >> 5) & 63, b = pixel & 31;
            dst[x] = rgb_to_pixel32((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2));
        }
    }
    if (valid) {
        s->vpr[3] &= ~0x80000; /* scanout has consumed the start address */
    }
    dpy_gfx_update_full(s->vga.con);
}

static const GraphicHwOps sm712_gfx_ops = { .gfx_update = sm712_update };

static void sm712_reset(Object *obj, ResetType type)
{
    SM712State *s = SM712_8089B(obj);
    vga_common_reset(&s->vga);
    memset(s->vpr, 0, sizeof(s->vpr));
    memset(s->ext_seq, 0, sizeof(s->ext_seq));
    s->seq_index = 0;
    if (s->pmon_profile) {
        /* Observed PMON VPR/BAR values. SCR17/18 are explicit fixture
         * assumptions: MMIO enabled, packed-pixel dual aperture. The board
         * reports did not capture these two registers. */
        s->ext_seq[0x17] = 2;
        s->ext_seq[0x18] = 0x11;
        s->vpr[0] = 0x20000;
        s->vpr[4] = 0x01020100;
    }
}

static void sm712_reset_exit(Object *obj, ResetType type)
{
    SM712State *s = SM712_8089B(obj);
    if (s->pmon_profile) {
        /* Bus reset clears PCI BARs in its hold phase. Firmware provisioning
         * belongs after that phase, not inside the chip reset callback. */
        pci_default_write_config(&s->parent, PCI_BASE_ADDRESS_0, 0x04000000, 4);
        pci_default_write_config(&s->parent, PCI_COMMAND, 7, 2);
    }
}

static void sm712_realize(PCIDevice *dev, Error **errp)
{
    SM712State *s = SM712_8089B(dev);
    Object *obj = OBJECT(dev);
    s->vga.vram_size_mb = 4;
    if (!vga_common_init(&s->vga, obj, errp)) {
        return;
    }
    /* Do not call vga_init(): it installs Bochs VBE ports and a chain4
     * alias that would bypass the SM712 aperture gates. */
    s->vga.con = graphic_console_init(DEVICE(dev), 0, &sm712_gfx_ops, s);
    qemu_console_resize(s->vga.con, PANEL_W, PANEL_H);
    memory_region_init(&s->bar, obj, "sm712.bar0", BAR_BYTES);
    memory_region_init_io(&s->linear, obj, &sm712_linear_ops, s, "sm712.lfb", VRAM_BYTES);
    memory_region_add_subregion(&s->bar, 0, &s->linear);
    memory_region_init_io(&s->vpr_region, obj, &sm712_vpr_ops, s, "sm712.vpr", 0x80);
    memory_region_add_subregion(&s->bar, VPR_BASE, &s->vpr_region);
    memory_region_init_io(&s->mmio_ports, obj, &sm712_mmio_port_ops, s, "sm712.mmio-ports", 0x30);
    memory_region_add_subregion(&s->bar, IO_BASE + 0x3b0, &s->mmio_ports);
    memory_region_init_io(&s->ports, obj, &sm712_port_ops, s, "sm712.ports", 0x30);
    memory_region_init_alias(&s->ports_lo, obj, "sm712.ports-lo", &s->ports, 0, 0xc);
    memory_region_init_alias(&s->ports_hi, obj, "sm712.ports-hi", &s->ports, 0x10, 0x20);
    memory_region_init_io(&s->legacy, obj, &sm712_legacy_ops, s, "sm712.legacy", 0x20000);
    pci_register_vga(dev, &s->legacy, &s->ports_lo, &s->ports_hi);
    pci_register_bar(dev, 0, PCI_BASE_ADDRESS_SPACE_MEMORY, &s->bar);
    pci_set_byte(dev->config + PCI_INTERRUPT_PIN, 1);
}

static const Property sm712_properties[] = {
    DEFINE_PROP_BOOL("pmon-profile", SM712State, pmon_profile, false),
};
static const VMStateDescription sm712_vmstate = {
    .name = TYPE_SM712_8089B, .unmigratable = true,
};
static void sm712_class_init(ObjectClass *klass, void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    PCIDeviceClass *pc = PCI_DEVICE_CLASS(klass);
    ResettableClass *rc = RESETTABLE_CLASS(klass);
    pc->realize = sm712_realize;
    pc->vendor_id = 0x126f;
    pc->device_id = 0x0712;
    pc->class_id = PCI_CLASS_DISPLAY_VGA;
    dc->desc = "SM712 fixed-panel 8089B development model (bounded register subset)";
    dc->vmsd = &sm712_vmstate;
    rc->phases.hold = sm712_reset;
    rc->phases.exit = sm712_reset_exit;
    device_class_set_props(dc, sm712_properties);
    set_bit(DEVICE_CATEGORY_DISPLAY, dc->categories);
}
static const TypeInfo sm712_info = {
    .name = TYPE_SM712_8089B, .parent = TYPE_PCI_DEVICE,
    .instance_size = sizeof(SM712State), .class_init = sm712_class_init,
    .interfaces = (InterfaceInfo[]) { { INTERFACE_CONVENTIONAL_PCI_DEVICE }, { } },
};
static void sm712_register_types(void) { type_register_static(&sm712_info); }
type_init(sm712_register_types)
