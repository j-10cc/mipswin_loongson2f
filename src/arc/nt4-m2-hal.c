/* M2 HAL extensions for Lemote Yeeloong 8089B (Bonito64 + CS5536).
 * Hooked in RAM by NT8089B.ELF so both installed systems and fresh installs get:
 *   1. Bonito PCI config READ + WRITE (Bus 0 devices 0..20, excluding CS5536 dev 14)
 *   2. HalTranslateBusAddress for Internal (0), Isa (1), Eisa (2), and PCIBus (5)
 *   3. HalGetInterruptVector / Enable / Disable for XT-PIC IRQs 0..15 AND Bonito PCI IRQs 32..63
 *   4. Unified IP2 dispatcher handling BOTH CS5536 XT-PIC (BONITO_INT0) and Bonito PCI IRQs
 *      (e.g. bonito_irq 37 = bit 5 for RTL8139 Ethernet, bonito_irq 39 = bit 7 for NEC USB).
 */
#include <stdbool.h>
#include <stdint.h>
#include "../probe/handoff/pmon_pci.h"
#include "pmon-m0-diag.h"

#define BONITO_PCI_COMMAND (*(volatile uint32_t *)(uintptr_t)0xbfe00004u)
#define BONITO_PCIMAP      (*(volatile uint32_t *)(uintptr_t)0xbfe00110u)
#define BONITO_PCI_MAP     (*(volatile uint32_t *)(uintptr_t)0xbfe00118u)
#define BONITO_INTEDGE     (*(volatile uint32_t *)(uintptr_t)0xbfe00124u)
#define BONITO_INTSTEER    (*(volatile uint32_t *)(uintptr_t)0xbfe00128u)
#define BONITO_INTPOL      (*(volatile uint32_t *)(uintptr_t)0xbfe0012cu)
#define BONITO_INTENSET    (*(volatile uint32_t *)(uintptr_t)0xbfe00130u)
#define BONITO_INTENCLR    (*(volatile uint32_t *)(uintptr_t)0xbfe00134u)
#define BONITO_INTEN       (*(volatile uint32_t *)(uintptr_t)0xbfe00138u)
#define BONITO_INTISR      (*(volatile uint32_t *)(uintptr_t)0xbfe0013cu)

#define BONITO_INT0        0x00000800u
#define PCI_ABORT_MASK     0x30000000u
#define IO_KSEG1_BASE      0xbfd00000u
#define IO_PHYS_BASE       0x1fd00000u

#define ISA_VECTOR_BASE    32u
#define BONITO_VECTOR_BASE 64u
#define ISA_IRQL           3u
#define M2_TEXT            __attribute__((section(".pde.text")))

static inline uint8_t io_inb(uint32_t port)
{
    return *(const volatile uint8_t *)(uintptr_t)(IO_KSEG1_BASE + port);
}

static inline void io_outb(uint32_t port, uint8_t val)
{
    *(volatile uint8_t *)(uintptr_t)(IO_KSEG1_BASE + port) = val;
    __asm__ volatile("sync" ::: "memory");
}

static inline uint32_t bonito_cfg_read32(uint32_t address)
{
    const uint32_t cmd = BONITO_PCI_COMMAND & 0xffffu;
    BONITO_PCI_COMMAND = cmd | PCI_ABORT_MASK;
    BONITO_PCI_MAP = address >> 16;
    (void)BONITO_PCI_MAP;
    __asm__ volatile("sync" ::: "memory");
    const uint32_t data = *(const volatile uint32_t *)(uintptr_t)(0xbfe80000u | (address & 0xffffu));
    if (!(BONITO_PCI_COMMAND & PCI_ABORT_MASK))
        return data;
    BONITO_PCI_COMMAND = cmd | PCI_ABORT_MASK;
    return 0xffffffffu;
}

static inline void bonito_cfg_write32(uint32_t address, uint32_t data)
{
    const uint32_t cmd = BONITO_PCI_COMMAND & 0xffffu;
    BONITO_PCI_COMMAND = cmd | PCI_ABORT_MASK;
    BONITO_PCI_MAP = address >> 16;
    (void)BONITO_PCI_MAP;
    __asm__ volatile("sync" ::: "memory");
    *(volatile uint32_t *)(uintptr_t)(0xbfe80000u | (address & 0xffffu)) = data;
    __asm__ volatile("sync" ::: "memory");
    if (BONITO_PCI_COMMAND & PCI_ABORT_MASK)
        BONITO_PCI_COMMAND = cmd | PCI_ABORT_MASK;
}

M2_TEXT void m2_init_cs5536_usb_cache(void)
{
    m0_diag_early_init();
    M0_DIAG->cs5536_valid[0] = 0u;
    M0_DIAG->cs5536_valid[1] = 0u;
    /* Quick check before hashing PMON ROM: QEMU leaves 0x80075090 zeroed. */
    if (*(const volatile uint32_t *)(uintptr_t)0x80075090u == 0u)
        return;
    if (!pmon_pci_known_firmware())
        return;
    /* Snapshot 00:0e.4 (CS5536 OHCI 1022:2094) and 00:0e.5 (CS5536 EHCI 1022:2095)
     * into M0_DIAG (FirmwarePermanent KSEG1 0xa02ff000) so USB8089.SYS can read them
     * directly while HalGetBusData keeps device==14 100% hidden as in M3. */
    for (uint32_t fn = 4u; fn <= 5u; ++fn) {
        const uint32_t idx = fn - 4u;
        const uint32_t tag = (14u << 11) | (fn << 8);
        const uint32_t id = pmon_pci_read32(tag, 0u);
        if ((id & 0xffffu) != 0x1022u)
            continue;
        for (uint32_t reg = 0u; reg < 64u; reg += 4u) {
            uint32_t w = (reg == 0u) ? id : pmon_pci_read32(tag, reg);
            if (reg == 0x3cu && ((w & 0xffu) == 0u || (w & 0xffu) == 0xffu))
                w = (w & ~0xffu) | 11u; /* CS5536 OHCI/EHCI share XT-PIC IRQ 11 */
            M0_DIAG->cs5536_cfg[idx][reg + 0u] = (uint8_t)(w & 0xffu);
            M0_DIAG->cs5536_cfg[idx][reg + 1u] = (uint8_t)((w >> 8) & 0xffu);
            M0_DIAG->cs5536_cfg[idx][reg + 2u] = (uint8_t)((w >> 16) & 0xffu);
            M0_DIAG->cs5536_cfg[idx][reg + 3u] = (uint8_t)((w >> 24) & 0xffu);
        }
        M0_DIAG->cs5536_valid[idx] = 1u;
    }
    __asm__ volatile("sync" ::: "memory");
}

M2_TEXT static uint32_t m2_pci_rw(uint32_t type, uint32_t bus, uint32_t slot,
                          uint8_t *buffer, uint32_t offset, uint32_t length, bool write)
{
    if (type != 4u || bus != 0u || slot > 255u || offset >= 256u || !length || !buffer)
        return 0u;
    if (length > 256u - offset)
        length = 256u - offset;

    const uint32_t device = slot & 31u;
    const uint32_t function = (slot >> 5) & 7u;
    /* Keep CS5536 (device 14) completely hidden from NT HalGetBusData (identical to M3) */
    if (device == 14u || device > 20u)
        return 0u;

    M0_DIAG->hal_breadcrumb = ((write ? 0x57u : 0x52u) << 24) |
                              ((slot & 0xffu) << 16) |
                              ((offset & 0xffu) << 8) |
                              (length & 0xffu);

    const uint32_t address = (1u << (device + 11u)) | (function << 8);
    uint32_t status;
    __asm__ volatile("mfc0 %0,$12" : "=r"(status));
    __asm__ volatile("mtc0 %0,$12\n\tnop\n\tnop\n\tnop" :: "r"(status & ~1u) : "memory");

    const uint32_t prev_map = BONITO_PCI_MAP;
    uint32_t data = bonito_cfg_read32(address);

    if ((data & 0xffffu) == 0xffffu) {
        const uint32_t avail = (!write && offset < 2u) ? (2u - offset) : 0u;
        if (length > avail)
            length = avail;
        for (uint32_t i = 0; i < length; ++i)
            buffer[i] = 0xffu;
    } else {
        uint32_t i = 0;
        while (i < length) {
            const uint32_t reg = (offset + i) & ~3u;
            data = bonito_cfg_read32(address | reg);
            if (write && reg == 4u)
                data &= 0xffffu; /* Do not accidentally clear W1C PCI Status bits. */
            for (uint32_t lane = (offset + i) & 3u; lane < 4u && i < length; ++lane, ++i) {
                const uint32_t shift = lane * 8u;
                if (write)
                    data = (data & ~(0xffu << shift)) | ((uint32_t)buffer[i] << shift);
                else
                    buffer[i] = (uint8_t)(data >> shift);
            }
            if (write)
                bonito_cfg_write32(address | reg, data);
        }
    }

    BONITO_PCI_MAP = prev_map;
    (void)BONITO_PCI_MAP;
    __asm__ volatile("sync" ::: "memory");
    __asm__ volatile("mtc0 %0,$12\n\tnop\n\tnop\n\tnop" :: "r"(status) : "memory");
    return length;
}

M2_TEXT uint32_t m2_hal_get_bus_data(uint32_t type, uint32_t bus, uint32_t slot, uint8_t *buf, uint32_t len)
{
    return m2_pci_rw(type, bus, slot, buf, 0u, len, false);
}

M2_TEXT uint32_t m2_hal_get_bus_data_by_offset(uint32_t type, uint32_t bus, uint32_t slot,
                                       uint8_t *buf, uint32_t offset, uint32_t len)
{
    return m2_pci_rw(type, bus, slot, buf, offset, len, false);
}

M2_TEXT uint32_t m2_hal_set_bus_data(uint32_t type, uint32_t bus, uint32_t slot, uint8_t *buf, uint32_t len)
{
    return m2_pci_rw(type, bus, slot, buf, 0u, len, true);
}

M2_TEXT uint32_t m2_hal_set_bus_data_by_offset(uint32_t type, uint32_t bus, uint32_t slot,
                                       uint8_t *buf, uint32_t offset, uint32_t len)
{
    return m2_pci_rw(type, bus, slot, buf, offset, len, true);
}

M2_TEXT static uint32_t translate_bonito_pci_mem(uint32_t pci_addr)
{
    /* Already a CPU physical address in Bonito PCI memory aperture 0x10000000..0x1bffffff. */
    if (pci_addr >= 0x10000000u && pci_addr < 0x1c000000u)
        return pci_addr;
    const uint32_t target_seg = pci_addr >> 26;
    uint32_t pcimap = BONITO_PCIMAP;
    for (uint32_t win = 0; win < 3u; ++win) {
        if ((pcimap & 0x3fu) == target_seg)
            return 0x10000000u + (win << 26) + (pci_addr & 0x03ffffffu);
        pcimap >>= 6;
    }
    return 0xffffffffu;
}

M2_TEXT uint32_t m2_hal_translate_bus_address(uint32_t iface, uint32_t bus, uint64_t bus_addr,
                                      uint32_t *addr_space, uint64_t *translated)
{
    const uint32_t lo = (uint32_t)bus_addr;
    const uint32_t hi = (uint32_t)(bus_addr >> 32);
    if (bus != 0u || hi != 0u || !addr_space || !translated)
        return 0u;
    if (iface > 2u && iface != 5u)
        return 0u;

    const uint32_t is_io = *addr_space;
    uint32_t phys = lo;

    /* NT VGA.SYS legacy Jazz VGA ports & aperture. */
    if (lo >= 0x600003b0u && lo < 0x600003e0u) {
        phys = IO_PHYS_BASE | (lo & 0xffffu);
    } else if ((lo >> 17) == 0x2005u) {
        /* 0x400a0000..0x400bffff -> PCI legacy 0xa0000 via Bonito window 0..2. */
        uint32_t mapped = translate_bonito_pci_mem(lo & 0x000fffffu);
        if (mapped == 0xffffffffu)
            return 0u;
        phys = mapped;
    } else if (is_io) {
        uint32_t port = lo;
        if (iface == 0u && (lo >> 16) == 0x6000u)
            port = lo & 0xffffu;
        if (port > 0xfffffu)
            return 0u;
        phys = IO_PHYS_BASE | port;
    } else if (iface == 5u) {
        uint32_t mapped = translate_bonito_pci_mem(lo);
        if (mapped == 0xffffffffu)
            return 0u;
        phys = mapped;
    }

    *addr_space = 0u;
    *translated = (uint64_t)phys;
    return 1u;
}

M2_TEXT uint32_t m2_hal_get_interrupt_vector(uint32_t iface, uint32_t bus, uint32_t level,
                                     uint32_t vector, uint8_t *irql, uint32_t *affinity)
{
    if (bus != 0u || !irql || !affinity)
        goto fail;

    if (iface == 0u) {
        *irql = (uint8_t)level;
        *affinity = 1u;
        return vector;
    }
    if (iface == 1u || iface == 2u) {
        if (level >= 16u || level == 2u)
            goto fail;
        *irql = (uint8_t)ISA_IRQL;
        *affinity = 1u;
        return ISA_VECTOR_BASE + level;
    }
    if (iface == 5u) {
        if (level < 16u && level != 2u) {
            *irql = (uint8_t)ISA_IRQL;
            *affinity = 1u;
            return ISA_VECTOR_BASE + level;
        }
        if (level >= 32u && level < 64u) {
            const uint32_t bit = level - 32u;
            if (bit == 11u) /* BONITO_INT0 is reserved for XT-PIC cascade. */
                goto fail;
            *irql = 6u;     /* Real Loongson-2F routes Bonito PCI IRQs to CPU IP6 (IRQL 6). */
            *affinity = 1u;
            return BONITO_VECTOR_BASE + bit;
        }
    }

fail:
    if (irql) *irql = 0u;
    if (affinity) *affinity = 0u;
    return 0u;
}

static uint32_t m2_bonito_enabled_mask;
static uint32_t m2_pci_storm_cnt;
static uint32_t m2_pci_storm_bit;
static uint32_t m2_pci_storm_last_cp0;
static uint32_t m2_pci_storm_last_epc;

M2_TEXT static uint32_t m2_set_irq(uint32_t vector, int enabled)
{
    if (vector >= ISA_VECTOR_BASE && vector < ISA_VECTOR_BASE + 16u) {
        const uint32_t irq = vector - ISA_VECTOR_BASE;
        if (irq == 2u)
            return 0u;
        if (enabled && *(const volatile uint32_t *)(uintptr_t)0xbfe00010u != 0u) {
            if (irq == 1u) {
                /* Force i8042 KBD IRQ 1 edge-triggered in CS5536 ELCR1 (0x4d0 bit 1 = 0). */
                io_outb(0x4d0u, (uint8_t)(io_inb(0x4d0u) & ~(1u << 1)));
            } else if (irq == 11u) {
                /* Ensure 8259 ELCR2 marks CS5536 shared USB IRQ 11 level-triggered on real 8089B. */
                io_outb(0x4d1u, (uint8_t)(io_inb(0x4d1u) | (1u << 3)));
            } else if (irq == 12u) {
                /* Force i8042 AUX/Sentelic IRQ 12 edge-triggered in CS5536 ELCR2 (0x4d1 bit 4 = 0). */
                io_outb(0x4d1u, (uint8_t)(io_inb(0x4d1u) & ~(1u << 4)));
            }
        }
        const uint32_t port = (irq < 8u ? 0x20u : 0xa0u) + 1u;
        const uint8_t bit = (uint8_t)(1u << (irq & 7u));
        const uint8_t mask = io_inb(port);
        io_outb(port, enabled ? (uint8_t)(mask & ~bit) : (uint8_t)(mask | bit));
        return 1u;
    }
    if (vector >= BONITO_VECTOR_BASE && vector < BONITO_VECTOR_BASE + 32u) {
        const uint32_t b = vector - BONITO_VECTOR_BASE;
        const uint32_t bit = 1u << b;
        if (bit == BONITO_INT0)
            return 0u;
        if (enabled) {
            /* Clear any stray PMON-enabled Bonito bits not owned by NT or XT-PIC. */
            BONITO_INTENCLR = ~(BONITO_INT0 | m2_bonito_enabled_mask);
            BONITO_INTENCLR = bit;
            BONITO_INTEDGE &= ~bit;
            BONITO_INTSTEER &= ~bit;
            /* Deterministic polarity: real Yeeloong 8089B (BONITO_PCIBASE0 != 0) uses standard
             * active-low PCI INT# (INTPOL=0); QEMU fuloong2e (PCIBASE0 == 0) uses active-high.
             * Avoids false inversion when a plugged-in USB controller already asserts INT# at boot! */
            const uint32_t dma_base = *(const volatile uint32_t *)(uintptr_t)0xbfe00010u;
            if (dma_base == 0u)
                BONITO_INTPOL |= bit;
            else
                BONITO_INTPOL &= ~bit;
            __asm__ volatile("sync" ::: "memory");
            m2_pci_storm_cnt = 0u;
            m2_bonito_enabled_mask |= bit;
            BONITO_INTENSET = bit;
            __asm__ volatile("sync" ::: "memory");
        } else {
            m2_bonito_enabled_mask &= ~bit;
            BONITO_INTENCLR = bit;
            __asm__ volatile("sync" ::: "memory");
        }
        return 1u;
    }
    return 0u;
}

M2_TEXT uint32_t m2_hal_enable_irq(uint32_t vector, uint32_t irql, uint32_t mode)
{
    (void)irql;
    (void)mode;
    return m2_set_irq(vector, 1);
}

M2_TEXT void m2_hal_disable_irq(uint32_t vector, uint32_t irql)
{
    (void)irql;
    (void)m2_set_irq(vector, 0);
}

/* Returns index into KPCR->InterruptRoutine[32 + idx]:
 *   0..15  -> XT-PIC IRQ 0..15 (vectors 32..47)
 *   32..63 -> Bonito IRQ bit 0..31 (vectors 64..95)
 *   -1     -> no pending interrupt.
 */
/* Returns Bonito PCI IRQ index 32..63 (vectors 64..95), or -1 if none pending.
 * Called directly by m2_ip6_dispatch (real Loongson-2F IP6) and as fallback by m2_pic_pending (QEMU IP2). */
M2_TEXT int m2_bonito_pci_pending(void)
{
    const uint32_t pci_pending = (BONITO_INTISR & BONITO_INTEN) & m2_bonito_enabled_mask;
    if (!pci_pending)
        return -1;
    for (unsigned b = 0; b < 32u; ++b) {
        const uint32_t bit = 1u << b;
        if (pci_pending & bit) {
            uint32_t now_cp0;
            __asm__ volatile("mfc0 %0,$9" : "=r"(now_cp0));
            const uint32_t delta_cp0 = now_cp0 - m2_pci_storm_last_cp0;
            m2_pci_storm_last_cp0 = now_cp0;
            const uint32_t cur_epc = M0_DIAG->last_epc;
            /* R14: Never flip BONITO_INTPOL at runtime. Only count as an unhandled level-IRQ
             * storm when the exact same line re-fires within < 40 us (16000 CP0 Count ticks)
             * with zero foreground EPC progress across 16384 back-to-back re-entries. */
            if (m2_pci_storm_bit == b && delta_cp0 < 16000u && cur_epc == m2_pci_storm_last_epc) {
                m2_pci_storm_cnt++;
                if (m2_pci_storm_cnt >= 16384u) {
                    m2_pci_storm_cnt = 0u;
                    m2_bonito_enabled_mask &= ~bit;
                    BONITO_INTENCLR = bit;
                    __asm__ volatile("sync" ::: "memory");
                    m0_diag_record_storm(b);
                    return -1;
                }
            } else {
                m2_pci_storm_bit      = b;
                m2_pci_storm_last_epc = cur_epc;
                m2_pci_storm_cnt      = 1u;
            }
            M0_DIAG->ip6_irqs = M0_DIAG->ip6_irqs + 1u;
            M0_DIAG->last_irq_vec = 32u + b;
            return (int)(32u + b);
        }
    }
    return -1;
}

M2_TEXT static int m2_select_isa_irq(unsigned irq)
{
    m2_pci_storm_cnt = 0u;
    M0_DIAG->ip2_irqs = M0_DIAG->ip2_irqs + 1u;
    M0_DIAG->last_irq_vec = irq;
    return (int)irq;
}

M2_TEXT int m2_pic_pending(void)
{
    const uint32_t pending = BONITO_INTISR & BONITO_INTEN;
    if (!pending)
        return -1;

    if (pending & BONITO_INT0) {
        io_outb(0x20u, 0x0au);
        const uint8_t master = io_inb(0x20u) & (uint8_t)~io_inb(0x21u);
        uint8_t slave = 0u;
        if (master & 0x04u) {
            io_outb(0xa0u, 0x0au);
            slave = io_inb(0xa0u) & (uint8_t)~io_inb(0xa1u);
        }

        /* Shared i8042 port 0x60: if BOTH IRQ 1 (KBD) and IRQ 12 (AUX mouse) are pending,
         * check 0x64 AUX_OBF (0x20) so the ISR that actually owns the head byte runs first! */
        if ((master & 0x02u) && (slave & 0x10u)) {
            const uint8_t st64 = io_inb(0x64u);
            if ((st64 & 0x21u) == 0x21u)
                return m2_select_isa_irq(12u);
            if ((st64 & 0x21u) == 0x01u)
                return m2_select_isa_irq(1u);
        }

        for (unsigned line = 0; line < 8u; ++line) {
            if (!(master & (1u << line)))
                continue;
            if (line != 2u)
                return m2_select_isa_irq(line);
            for (unsigned input = 0; input < 8u; ++input) {
                if (slave & (1u << input))
                    return m2_select_isa_irq(input + 8u);
            }
        }
    }

    return m2_bonito_pci_pending();
}

M2_TEXT void m2_pic_eoi(unsigned idx)
{
    if (idx < 16u) {
        if (idx >= 8u) {
            io_outb(0xa0u, (uint8_t)(0x60u | (idx - 8u)));
            idx = 2u;
        }
        io_outb(0x20u, (uint8_t)(0x60u | idx));
    }
}
