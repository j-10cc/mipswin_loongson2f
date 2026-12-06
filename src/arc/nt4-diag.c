/* Resident Hardware Watchdog & SM712 On-Screen Freeze/Crash Overlay for NT 4.0 (NT4-8089B.ELF).
 * Adapted to NT 4.0 MIPS 64-bit KTRAP_FRAME offsets:
 *   Fir (EPC) = +0x1f4, Psr (SR) = +0x1f8, SP = +0x1c8, RA = +0x1d8, OldIrql = +0x24c.
 */
#include "pmon-m0-diag.h"
#include "nt4-kernel-offsets-generated.h"

#define DIAG_TEXT __attribute__((section(".pde.text")))
#define DIAG_RO   __attribute__((section(".rodata")))

#define BONITO_INTPOL_R  (*(const volatile uint32_t *)(uintptr_t)0xbfe0012cu)
#define BONITO_INTEN_R   (*(const volatile uint32_t *)(uintptr_t)0xbfe00138u)
#define BONITO_INTISR_R  (*(const volatile uint32_t *)(uintptr_t)0xbfe0013cu)
#define IO_KSEG1         0xbfd00000u

extern uint32_t m0_boot_mode;
extern uint32_t m3_same_color_cnt;
extern uint32_t m3_diff_color_cnt;

uint32_t m0_orig_ip7_handler;
uint32_t m0_bugcheck_resume;

static const uint8_t DIAG_RO diag_font[64][7] = {
    [0]  = {0,0,0,0,0,0,0},
    [1]  = {4,4,4,4,4,0,4},
    [8]  = {2,4,8,8,8,4,2},
    [9]  = {8,4,2,2,2,4,8},
    [11] = {0,4,4,31,4,4,0},
    [12] = {0,0,0,0,0,4,8},
    [13] = {0,0,0,31,0,0,0},
    [14] = {0,0,0,0,0,0,4},
    [15] = {1,2,2,4,8,8,16},
    [16] = {14,17,19,21,25,17,14},
    [17] = {4,12,4,4,4,4,14},
    [18] = {14,17,1,2,4,8,31},
    [19] = {30,1,1,14,1,1,30},
    [20] = {2,6,10,18,31,2,2},
    [21] = {31,16,16,30,1,1,30},
    [22] = {14,16,16,30,17,17,14},
    [23] = {31,1,2,4,8,8,8},
    [24] = {14,17,17,14,17,17,14},
    [25] = {14,17,17,15,1,1,14},
    [26] = {0,4,4,0,4,4,0},
    [29] = {0,0,31,0,31,0,0},
    [31] = {14,17,1,2,4,0,4},
    [33] = {14,17,17,31,17,17,17},
    [34] = {30,17,17,30,17,17,30},
    [35] = {14,17,16,16,16,17,14},
    [36] = {30,17,17,17,17,17,30},
    [37] = {31,16,16,30,16,16,31},
    [38] = {31,16,16,30,16,16,16},
    [39] = {14,17,16,23,17,17,15},
    [40] = {17,17,17,31,17,17,17},
    [41] = {14,4,4,4,4,4,14},
    [42] = {7,2,2,2,2,18,12},
    [43] = {17,18,20,24,20,18,17},
    [44] = {16,16,16,16,16,16,31},
    [45] = {17,27,21,21,17,17,17},
    [46] = {17,25,21,19,17,17,17},
    [47] = {14,17,17,17,17,17,14},
    [48] = {30,17,17,30,16,16,16},
    [49] = {14,17,17,17,21,18,13},
    [50] = {30,17,17,30,20,18,17},
    [51] = {15,16,16,14,1,1,30},
    [52] = {31,4,4,4,4,4,4},
    [53] = {17,17,17,17,17,17,14},
    [54] = {17,17,17,17,17,10,4},
    [55] = {17,17,17,21,21,27,17},
    [56] = {17,17,10,4,10,17,17},
    [57] = {17,17,10,4,4,4,4},
    [58] = {31,1,2,4,8,16,31},
    [59] = {14,8,8,8,8,8,14},
    [61] = {14,2,2,2,2,2,14},
    [63] = {0,0,0,0,0,0,31},
};

DIAG_TEXT static inline uint8_t diag_inb(uint32_t port)
{
    return *(const volatile uint8_t *)(uintptr_t)(IO_KSEG1 + port);
}

DIAG_TEXT static inline void diag_outb(uint32_t port, uint8_t val)
{
    *(volatile uint8_t *)(uintptr_t)(IO_KSEG1 + port) = val;
    __asm__ volatile("sync" ::: "memory");
}

typedef struct {
    volatile uint16_t *vram;
    uint32_t x;
    uint32_t y;
    uint16_t fg;
    uint16_t bg;
} DIAG_PEN;

DIAG_TEXT static void pen_putc(DIAG_PEN *p, char ch)
{
    if (ch >= 'a' && ch <= 'z')
        ch = (char)(ch - 32);
    if ((uint8_t)ch < 32u || (uint8_t)ch > 95u)
        ch = '?';
    if (p->x + 6u > 1020u)
        return;
    const uint8_t *g = diag_font[(uint8_t)ch - 32u];
    for (uint32_t dy = 0u; dy < 8u; ++dy) {
        volatile uint16_t *row = p->vram + (p->y + dy) * 1024u + p->x;
        uint8_t bits = (dy < 7u) ? g[dy] : 0u;
        for (uint32_t dx = 0u; dx < 6u; ++dx)
            row[dx] = (dx < 5u && (bits & (16u >> dx))) ? p->fg : p->bg;
    }
    p->x += 6u;
}

DIAG_TEXT static void pen_puts(DIAG_PEN *p, const char *s)
{
    while (*s)
        pen_putc(p, *s++);
}

DIAG_TEXT static void pen_hex(DIAG_PEN *p, uint32_t val, uint32_t digits)
{
    for (uint32_t i = 0u; i < digits; ++i) {
        uint32_t nib = (val >> ((digits - 1u - i) * 4u)) & 15u;
        pen_putc(p, (char)(nib < 10u ? ('0' + nib) : ('A' + nib - 10u)));
    }
}

DIAG_TEXT static void pen_addr_mod(DIAG_PEN *p, uint32_t va)
{
    M0_DIAG_BLOCK *d = M0_DIAG;
    pen_hex(p, va, 8u);
    pen_putc(p, '(');
    if (d->nt_base && va >= d->nt_base && va < d->nt_base + 0x140000u) {
        pen_puts(p, "NT+");
        pen_hex(p, va - d->nt_base, 5u);
    } else if (d->hal_base && va >= d->hal_base && va < d->hal_base + 0x20000u) {
        pen_puts(p, "HAL+");
        pen_hex(p, va - d->hal_base, 4u);
    } else if (d->usb_base && d->usb_size && va >= d->usb_base && va < d->usb_base + d->usb_size) {
        pen_puts(p, "USB+");
        pen_hex(p, va - d->usb_base, 4u);
    } else if (va >= 0xde000000u && va < 0xde200000u) {
        pen_puts(p, "W32K+");
        pen_hex(p, va - 0xde000000u, 5u);
    } else if (va >= 0x80200000u && va < 0x80300000u) {
        pen_puts(p, "ELF+");
        pen_hex(p, va - 0x80200000u, 5u);
    } else if (va < 0x80000000u) {
        pen_puts(p, "USER");
    } else {
        pen_puts(p, "KDRV");
    }
    pen_putc(p, ')');
}

/* Lightweight 1-row live telemetry HUD in top-right corner (x=620..1016, y=2..9).
 * Updated at ~6.25 Hz in Mode 1 GUI so low-IRQL hangs vs hard bus lockups vs i8042 OBF/IBF
 * wedges are immediately distinguishable on real hardware without touching port 0x60! */
DIAG_TEXT static void m0_diag_draw_hud(uint32_t ticks, uint32_t epc, uint32_t ra, uint8_t irql)
{
    M0_DIAG_BLOCK *d = M0_DIAG;
    volatile uint16_t *vram = (volatile uint16_t *)(uintptr_t)d->sm712_vram_kseg1;
    if (!vram)
        return;

    const uint8_t st64 = diag_inb(0x64u);
    DIAG_PEN p;
    p.vram = vram;
    p.x = 620u;
    p.y = 2u;
    p.fg = 0x07ffu;
    p.bg = 0x0008u;

    pen_puts(&p, "HB:");  pen_hex(&p, ticks & 0xffffu, 4u);
    pen_puts(&p, " I2:"); pen_hex(&p, d->ip2_irqs & 0xffffu, 4u);
    pen_puts(&p, " V:");  pen_hex(&p, d->last_irq_vec & 0xffu, 2u);
    pen_puts(&p, " QL:"); pen_hex(&p, irql & 0xfu, 1u);
    pen_puts(&p, " 64:"); pen_hex(&p, st64, 2u);
    pen_puts(&p, " H:");  pen_hex(&p, d->hal_breadcrumb, 8u);
    pen_puts(&p, " RA:"); pen_hex(&p, ra, 8u);
    pen_puts(&p, " PC:"); pen_hex(&p, epc, 8u);
    __asm__ volatile("sync" ::: "memory");
}

DIAG_TEXT static void m0_diag_clear_banner(void)
{
    M0_DIAG_BLOCK *d = M0_DIAG;
    volatile uint16_t *vram = (volatile uint16_t *)(uintptr_t)d->sm712_vram_kseg1;
    if (!vram)
        return;
    for (uint32_t i = 0u; i < 52u * 1024u; ++i)
        vram[i] = 0x0410u;
    __asm__ volatile("sync" ::: "memory");
}

DIAG_TEXT static void m0_diag_draw_banner(uint32_t reason)
{
    M0_DIAG_BLOCK *d = M0_DIAG;
    volatile uint16_t *vram = (volatile uint16_t *)(uintptr_t)d->sm712_vram_kseg1;
    if (!vram)
        return;

    for (uint32_t y = 0u; y < 52u; ++y) {
        uint16_t c = (y < 11u) ? 0x9000u : ((y == 51u) ? 0xffffu : 0x0008u);
        volatile uint16_t *row = vram + y * 1024u;
        for (uint32_t x = 0u; x < 1024u; ++x)
            row[x] = c;
    }

    diag_outb(0x20u, 0x0au);
    uint8_t pic_m_isr = diag_inb(0x20u);
    uint8_t pic_m_imr = diag_inb(0x21u);
    diag_outb(0xa0u, 0x0au);
    uint8_t pic_s_isr = diag_inb(0xa0u);
    uint8_t pic_s_imr = diag_inb(0xa1u);
    uint32_t pic_isr = ((uint32_t)pic_s_isr << 8) | pic_m_isr;
    uint32_t pic_imr = ((uint32_t)pic_s_imr << 8) | pic_m_imr;

    DIAG_PEN p;
    p.vram = vram;

    p.x = 8u; p.y = 2u; p.fg = 0xffe0u; p.bg = 0x9000u;
    pen_puts(&p, "NT4-8089B DIAG [");
    if (reason == M0_REASON_HIGH_IRQL)      pen_puts(&p, "WATCHDOG HIGH-IRQL HANG");
    else if (reason == M0_REASON_IRQ_STORM) pen_puts(&p, "BONITO PCI IRQ STORM");
    else if (reason == M0_REASON_BUGCHECK)  pen_puts(&p, "NT KERNEL BUGCHECK");
    else                                    pen_puts(&p, "LIVE SNAPSHOT");
    pen_puts(&p, "] IP7="); pen_hex(&p, d->ip7_ticks, 8u);
    pen_puts(&p, " IRQL="); pen_hex(&p, d->freeze_irql, 2u);
    pen_puts(&p, " STK=");  pen_hex(&p, d->high_irql_streak, 4u);
    pen_putc(&p, '/');      pen_hex(&p, d->max_irql_streak, 4u);
    pen_puts(&p, " M3=");   pen_hex(&p, m3_same_color_cnt, 6u);
    pen_putc(&p, '/');      pen_hex(&p, m3_diff_color_cnt, 5u);

    p.x = 8u; p.y = 13u; p.fg = 0xffffu; p.bg = 0x0008u;
    pen_puts(&p, "EPC="); pen_addr_mod(&p, d->freeze_epc);
    pen_puts(&p, " RA="); pen_addr_mod(&p, d->freeze_ra);
    pen_puts(&p, " SP="); pen_hex(&p, d->freeze_sp, 8u);
    pen_puts(&p, " SR="); pen_hex(&p, d->freeze_sr, 8u);

    p.x = 8u; p.y = 22u; p.fg = 0x07ffu; p.bg = 0x0008u;
    pen_puts(&p, "CAUSE="); pen_hex(&p, d->freeze_cause, 8u);
    pen_puts(&p, " BADV="); pen_hex(&p, d->freeze_badvaddr, 8u);
    pen_puts(&p, " BONITO_ISR="); pen_hex(&p, BONITO_INTISR_R, 8u);
    pen_puts(&p, " EN=");  pen_hex(&p, BONITO_INTEN_R, 8u);
    pen_puts(&p, " POL="); pen_hex(&p, BONITO_INTPOL_R, 8u);
    pen_puts(&p, " PIC="); pen_hex(&p, pic_isr, 4u);
    pen_putc(&p, '/');     pen_hex(&p, pic_imr, 4u);

    p.x = 8u; p.y = 31u; p.fg = 0x07e0u; p.bg = 0x0008u;
    pen_puts(&p, "IP6=");       pen_hex(&p, d->ip6_irqs, 6u);
    pen_puts(&p, " IP2=");      pen_hex(&p, d->ip2_irqs, 6u);
    pen_puts(&p, " VEC=");      pen_hex(&p, d->last_irq_vec, 2u);
    pen_puts(&p, " HAL_OP=");   pen_hex(&p, d->hal_breadcrumb, 8u);
    pen_puts(&p, " USB_STG=");  pen_hex(&p, d->usb_stage, 8u);
    pen_puts(&p, " USB_DET=");  pen_hex(&p, d->usb_detail, 8u);
    pen_puts(&p, " USB_ERR=");  pen_hex(&p, d->usb_last_err, 8u);

    p.x = 8u; p.y = 40u; p.fg = 0xffe0u; p.bg = 0x0008u;
    pen_puts(&p, "BUGCHK=");   pen_hex(&p, d->bugcheck_code, 8u);
    pen_putc(&p, '(');         pen_hex(&p, d->bugcheck_p1, 8u);
    pen_putc(&p, ',');         pen_hex(&p, d->bugcheck_p2, 8u);
    pen_putc(&p, ',');         pen_hex(&p, d->bugcheck_p3, 8u);
    pen_puts(&p, ") STORM=");  pen_hex(&p, d->storm_events, 4u);
    pen_puts(&p, "/BIT=");     pen_hex(&p, d->storm_last_bit, 2u);
    pen_puts(&p, " NOW_EPC="); pen_hex(&p, d->last_epc, 8u);

    __asm__ volatile("sync" ::: "memory");
}

DIAG_TEXT void m0_diag_early_init(void)
{
    typedef char m0_diag_layout_chk[(sizeof(M0_DIAG_BLOCK) <= 0x200u) ? 1 : -1];
    (void)sizeof(m0_diag_layout_chk);

    /* Clear KSEG1 [0x000..0x7ff) ONLY; keep [0x800..0xfff) exclusively KSEG0-accessed! */
    uint8_t *raw = (uint8_t *)(uintptr_t)M0_DIAG_KSEG1_ADDR;
    for (uint32_t i = 0u; i < 0x800u; ++i)
        raw[i] = 0u;
    uint32_t *lock_line = (uint32_t *)(uintptr_t)0x802ff800u; /* Dedicated 64B KSEG0 cache line */
    for (uint32_t w = 0u; w < 16u; ++w)
        lock_line[w] = 0u;
    *(volatile uint32_t *)(uintptr_t)0xa02ff200u = 0x45434C4Bu; /* 'ECLK' */
    M0_DIAG->magic            = M0_DIAG_MAGIC;
    M0_DIAG->version          = M0_DIAG_VERSION;
    M0_DIAG->sm712_vram_kseg1 = 0xb4000000u;
    __asm__ volatile("sync" ::: "memory");
}

DIAG_TEXT void m0_diag_set_bases(uint32_t nt_base, uint32_t hal_base)
{
    M0_DIAG->nt_base  = nt_base;
    M0_DIAG->hal_base = hal_base;
    __asm__ volatile("sync" ::: "memory");
}

DIAG_TEXT void m0_diag_on_ip7(const uint32_t *trap)
{
    M0_DIAG_BLOCK *d = M0_DIAG;
    if (d->magic != M0_DIAG_MAGIC)
        return;

    uint32_t ticks = d->ip7_ticks + 1u;
    d->ip7_ticks = ticks;

    uint32_t epc  = trap ? trap[NT4_TRAP_FIR / 4u] : 0u;
    uint32_t sp   = trap ? trap[NT4_TRAP_SP  / 4u] : 0u;
    uint32_t sr   = trap ? trap[NT4_TRAP_PSR / 4u] : 0u;
    uint32_t ra   = trap ? trap[NT4_TRAP_RA  / 4u] : 0u;
    uint8_t  irql = trap ? *((const uint8_t *)trap + NT4_TRAP_OLDIRQL)
                         : *(const volatile uint8_t *)(uintptr_t)0xfffff509u;

    const uint32_t idle_lo = (m0_boot_mode == 1u) ? NT4_UP_IDLE_START_RVA : NT4_MP_IDLE_START_RVA;
    const uint32_t idle_hi = (m0_boot_mode == 1u) ? NT4_UP_IDLE_END_RVA   : NT4_MP_IDLE_END_RVA;
    uint32_t is_idle = (d->nt_base != 0u) && (irql == 2u) &&
                       ((epc >= d->nt_base + idle_lo && epc <= d->nt_base + idle_hi) ||
                        (ra >= d->nt_base + idle_lo && ra <= d->nt_base + idle_hi));

    d->last_epc  = epc;
    d->last_ra   = ra;
    d->last_sp   = sp;
    d->last_sr   = sr;
    d->last_irql = irql;

    static uint32_t hud_enabled;
    uint32_t trig = d->manual_trigger;
    if (trig != 0u) {
        d->manual_trigger = 0u;
        if (trig == 2u) {
            d->freeze_latched = 0u;
            hud_enabled = 0u;
            m0_diag_clear_banner();
        } else if (trig == 3u) {
            hud_enabled ^= 1u;
            if (!hud_enabled)
                m0_diag_clear_banner();
        } else {
            uint32_t cause, badv;
            __asm__ volatile("mfc0 %0,$13\n\tmfc0 %1,$8" : "=r"(cause), "=r"(badv));
            d->freeze_epc      = epc;
            d->freeze_ra       = ra;
            d->freeze_sp       = sp;
            d->freeze_sr       = sr;
            d->freeze_cause    = cause;
            d->freeze_badvaddr = badv;
            d->freeze_irql     = irql;
            m0_diag_draw_banner(M0_REASON_MANUAL);
        }
    }

    if (irql >= 2u && !is_idle) {
        uint32_t st = d->high_irql_streak + 1u;
        d->high_irql_streak = st;
        if (st > d->max_irql_streak)
            d->max_irql_streak = st;

        if (st == 350u || (st > 350u && ((st - 350u) % 100u) == 0u)) {
            uint32_t cause, badv;
            __asm__ volatile("mfc0 %0,$13\n\tmfc0 %1,$8" : "=r"(cause), "=r"(badv));
            if (!d->freeze_latched) {
                d->freeze_latched  = M0_REASON_HIGH_IRQL;
                d->freeze_epc      = epc;
                d->freeze_ra       = ra;
                d->freeze_sp       = sp;
                d->freeze_sr       = sr;
                d->freeze_cause    = cause;
                d->freeze_badvaddr = badv;
                d->freeze_irql     = irql;
            }
            m0_diag_draw_banner(d->freeze_latched);
        }
    } else {
        d->high_irql_streak = 0u;
    }

    if (hud_enabled && m0_boot_mode == 1u && !d->freeze_latched && ticks >= 0x380u && (ticks & 15u) == 0u)
        m0_diag_draw_hud(ticks, epc, ra, irql);
}

DIAG_TEXT void m0_diag_on_bugcheck(uint32_t code, uint32_t p1, uint32_t p2, uint32_t p3,
                                   uint32_t ra, uint32_t sp)
{
    static uint32_t bugcheck_latched;
    M0_DIAG_BLOCK *d = M0_DIAG;
    if (!bugcheck_latched) {
        bugcheck_latched = 1u;
        uint32_t sr, cause, badv;
        __asm__ volatile("mfc0 %0,$12\n\tmfc0 %1,$13\n\tmfc0 %2,$8" : "=r"(sr), "=r"(cause), "=r"(badv));
        d->bugcheck_code   = code;
        d->bugcheck_p1     = p1;
        d->bugcheck_p2     = p2;
        d->bugcheck_p3     = p3;
        d->freeze_latched  = M0_REASON_BUGCHECK;
        d->freeze_epc      = ra;
        d->freeze_ra       = ra;
        d->freeze_sp       = sp;
        d->freeze_sr       = sr;
        d->freeze_cause    = cause;
        d->freeze_badvaddr = badv;
        d->freeze_irql     = *(const volatile uint8_t *)(uintptr_t)0xfffff509u;
    }
    m0_diag_draw_banner(M0_REASON_BUGCHECK);
}

DIAG_TEXT void m0_diag_record_storm(uint32_t bit)
{
    M0_DIAG_BLOCK *d = M0_DIAG;
    d->storm_events   = d->storm_events + 1u;
    d->storm_last_bit = bit;
    d->freeze_epc     = d->last_epc;
    d->freeze_ra      = d->last_ra;
    d->freeze_sp      = d->last_sp;
    d->freeze_sr      = d->last_sr;
    d->freeze_irql    = d->last_irql;
    m0_diag_draw_banner(M0_REASON_IRQ_STORM);
}
