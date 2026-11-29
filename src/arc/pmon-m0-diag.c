/* Resident Hardware Watchdog & SM712 On-Screen Freeze/Crash Overlay (NT8089B.ELF).
 *
 * Hooks CPU IP7 (CP0 Count/Compare Timer, IRQL 28 = CLOCK2_LEVEL, above all device ISRs
 * and DISPATCH_LEVEL spinlocks) + KeBugCheckEx + Bonito IRQ storm breaker.
 * Draws strictly within the top 54 scanlines of SM712 KSEG1 VRAM (0xb4000000, < 112 KiB),
 * honoring the 2 MiB SM712 VRAM mapping ceiling on real Yeeloong 8089B.
 */
#include "pmon-m0-diag.h"

#define DIAG_TEXT __attribute__((section(".pde.text")))
#define DIAG_RO   __attribute__((section(".rodata")))

#define BONITO_INTPOL_R  (*(const volatile uint32_t *)(uintptr_t)0xbfe0012cu)
#define BONITO_INTEN_R   (*(const volatile uint32_t *)(uintptr_t)0xbfe00138u)
#define BONITO_INTISR_R  (*(const volatile uint32_t *)(uintptr_t)0xbfe0013cu)
#define IO_KSEG1         0xbfd00000u

extern uint32_t m3_same_color_cnt;
extern uint32_t m3_diff_color_cnt;

uint32_t m0_orig_ip7_handler;
uint32_t m0_bugcheck_resume;
static uint32_t m0_shared_ec_spinlock __attribute__((aligned(8)));

/* Compact 5x7 uppercase/hex/symbol font (ASCII 32..95) */
static const uint8_t DIAG_RO diag_font[64][7] = {
    [0]  = {0,0,0,0,0,0,0},                         /* ' ' */
    [1]  = {4,4,4,4,4,0,4},                         /* '!' */
    [8]  = {2,4,8,8,8,4,2},                         /* '(' */
    [9]  = {8,4,2,2,2,4,8},                         /* ')' */
    [11] = {0,4,4,31,4,4,0},                        /* '+' */
    [12] = {0,0,0,0,0,4,8},                         /* ',' */
    [13] = {0,0,0,31,0,0,0},                        /* '-' */
    [14] = {0,0,0,0,0,0,4},                         /* '.' */
    [15] = {1,2,2,4,8,8,16},                        /* '/' */
    [16] = {14,17,19,21,25,17,14},                  /* '0' */
    [17] = {4,12,4,4,4,4,14},                       /* '1' */
    [18] = {14,17,1,2,4,8,31},                      /* '2' */
    [19] = {30,1,1,14,1,1,30},                      /* '3' */
    [20] = {2,6,10,18,31,2,2},                      /* '4' */
    [21] = {31,16,16,30,1,1,30},                    /* '5' */
    [22] = {14,16,16,30,17,17,14},                  /* '6' */
    [23] = {31,1,2,4,8,8,8},                        /* '7' */
    [24] = {14,17,17,14,17,17,14},                  /* '8' */
    [25] = {14,17,17,15,1,1,14},                    /* '9' */
    [26] = {0,4,4,0,4,4,0},                         /* ':' */
    [29] = {0,0,31,0,31,0,0},                       /* '=' */
    [31] = {14,17,1,2,4,0,4},                       /* '?' */
    [33] = {14,17,17,31,17,17,17},                  /* 'A' */
    [34] = {30,17,17,30,17,17,30},                  /* 'B' */
    [35] = {14,17,16,16,16,17,14},                  /* 'C' */
    [36] = {30,17,17,17,17,17,30},                  /* 'D' */
    [37] = {31,16,16,30,16,16,31},                  /* 'E' */
    [38] = {31,16,16,30,16,16,16},                  /* 'F' */
    [39] = {14,17,16,23,17,17,15},                  /* 'G' */
    [40] = {17,17,17,31,17,17,17},                  /* 'H' */
    [41] = {14,4,4,4,4,4,14},                       /* 'I' */
    [42] = {7,2,2,2,2,18,12},                       /* 'J' */
    [43] = {17,18,20,24,20,18,17},                  /* 'K' */
    [44] = {16,16,16,16,16,16,31},                  /* 'L' */
    [45] = {17,27,21,21,17,17,17},                  /* 'M' */
    [46] = {17,25,21,19,17,17,17},                  /* 'N' */
    [47] = {14,17,17,17,17,17,14},                  /* 'O' */
    [48] = {30,17,17,30,16,16,16},                  /* 'P' */
    [49] = {14,17,17,17,21,18,13},                  /* 'Q' */
    [50] = {30,17,17,30,20,18,17},                  /* 'R' */
    [51] = {15,16,16,14,1,1,30},                    /* 'S' */
    [52] = {31,4,4,4,4,4,4},                        /* 'T' */
    [53] = {17,17,17,17,17,17,14},                  /* 'U' */
    [54] = {17,17,17,17,17,10,4},                   /* 'V' */
    [55] = {17,17,17,21,21,27,17},                  /* 'W' */
    [56] = {17,17,10,4,10,17,17},                   /* 'X' */
    [57] = {17,17,10,4,4,4,4},                      /* 'Y' */
    [58] = {31,1,2,4,8,16,31},                      /* 'Z' */
    [59] = {14,8,8,8,8,8,14},                       /* '[' */
    [61] = {14,2,2,2,2,2,14},                       /* ']' */
    [63] = {0,0,0,0,0,0,31},                        /* '_' */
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
    if (d->nt_base && va >= d->nt_base && va < d->nt_base + 0x110000u) {
        pen_puts(p, "NT+");
        pen_hex(p, va - d->nt_base, 5u);
    } else if (d->hal_base && va >= d->hal_base && va < d->hal_base + 0x20000u) {
        pen_puts(p, "HAL+");
        pen_hex(p, va - d->hal_base, 4u);
    } else if (d->usb_base && d->usb_size && va >= d->usb_base && va < d->usb_base + d->usb_size) {
        pen_puts(p, "USB+");
        pen_hex(p, va - d->usb_base, 4u);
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

DIAG_TEXT static void m0_diag_clear_banner(void)
{
    M0_DIAG_BLOCK *d = M0_DIAG;
    volatile uint16_t *vram = (volatile uint16_t *)(uintptr_t)d->sm712_vram_kseg1;
    if (!vram) return;
    /* Repaint top 52 scanlines with standard NT teal desktop background (RGB565 0x0410) */
    for (uint32_t i = 0u; i < 52u * 1024u; ++i)
        vram[i] = 0x0410u;
    __asm__ volatile("sync" ::: "memory");
}

DIAG_TEXT static void m0_diag_draw_banner(uint32_t reason)
{
    M0_DIAG_BLOCK *d = M0_DIAG;
    volatile uint16_t *vram = (volatile uint16_t *)(uintptr_t)d->sm712_vram_kseg1;
    if (!vram) return;

    /* Header bar (lines 0..11) dark red 0x9000, body (lines 12..51) dark navy 0x0008, border 51 white */
    for (uint32_t y = 0u; y < 52u; ++y) {
        uint16_t c = (y < 11u) ? 0x9000u : ((y == 51u) ? 0xffffu : 0x0008u);
        volatile uint16_t *row = vram + y * 1024u;
        for (uint32_t x = 0u; x < 1024u; ++x)
            row[x] = c;
    }

    /* Read live PIC ISR / IMR safely */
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

    /* Row 0: Title + Reason + Watchdog / Tick / M3 counters */
    p.x = 8u; p.y = 2u; p.fg = 0xffe0u; p.bg = 0x9000u;
    pen_puts(&p, "NT8089B ELF DIAG [");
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

    /* Row 1: EPC + RA + SP + SR */
    p.x = 8u; p.y = 13u; p.fg = 0xffffu; p.bg = 0x0008u;
    pen_puts(&p, "EPC="); pen_addr_mod(&p, d->freeze_epc);
    pen_puts(&p, " RA="); pen_addr_mod(&p, d->freeze_ra);
    pen_puts(&p, " SP="); pen_hex(&p, d->freeze_sp, 8u);
    pen_puts(&p, " SR="); pen_hex(&p, d->freeze_sr, 8u);

    /* Row 2: Cause / BadVAddr / Bonito / 8259 PIC */
    p.x = 8u; p.y = 22u; p.fg = 0x07ffu; p.bg = 0x0008u;
    pen_puts(&p, "CAUSE="); pen_hex(&p, d->freeze_cause, 8u);
    pen_puts(&p, " BADV="); pen_hex(&p, d->freeze_badvaddr, 8u);
    pen_puts(&p, " BONITO_ISR="); pen_hex(&p, BONITO_INTISR_R, 8u);
    pen_puts(&p, " EN=");  pen_hex(&p, BONITO_INTEN_R, 8u);
    pen_puts(&p, " POL="); pen_hex(&p, BONITO_INTPOL_R, 8u);
    pen_puts(&p, " PIC="); pen_hex(&p, pic_isr, 4u);
    pen_putc(&p, '/');     pen_hex(&p, pic_imr, 4u);

    /* Row 3: IRQ dispatch counts + HAL & USB8089 live breadcrumbs */
    p.x = 8u; p.y = 31u; p.fg = 0x07e0u; p.bg = 0x0008u;
    pen_puts(&p, "IP6=");       pen_hex(&p, d->ip6_irqs, 6u);
    pen_puts(&p, " IP2=");      pen_hex(&p, d->ip2_irqs, 6u);
    pen_puts(&p, " VEC=");      pen_hex(&p, d->last_irq_vec, 2u);
    pen_puts(&p, " HAL_OP=");   pen_hex(&p, d->hal_breadcrumb, 8u);
    pen_puts(&p, " USB_STG=");  pen_hex(&p, d->usb_stage, 8u);
    pen_puts(&p, " USB_DET=");  pen_hex(&p, d->usb_detail, 8u);
    pen_puts(&p, " USB_ERR=");  pen_hex(&p, d->usb_last_err, 8u);

    /* Row 4: BugCheck / Storm / Live EPC trace */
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
    uint8_t *raw = (uint8_t *)(uintptr_t)M0_DIAG_KSEG1_ADDR;
    for (uint32_t i = 0u; i < sizeof(M0_DIAG_BLOCK); ++i)
        raw[i] = 0u;
    M0_DIAG->magic            = M0_DIAG_MAGIC;
    M0_DIAG->version          = M0_DIAG_VERSION;
    M0_DIAG->sm712_vram_kseg1 = 0xb4000000u;
    m0_shared_ec_spinlock     = 0u;
    M0_DIAG->ec_lock_kseg0    = (uint32_t)(uintptr_t)&m0_shared_ec_spinlock;
    __asm__ volatile("sync" ::: "memory");
}

DIAG_TEXT void m0_diag_set_bases(uint32_t nt_base, uint32_t hal_base)
{
    M0_DIAG->nt_base  = nt_base;
    M0_DIAG->hal_base = hal_base;
    __asm__ volatile("sync" ::: "memory");
}

/* Invoked every ~10ms on CPU IP7 (CLOCK2_LEVEL = 28) with $s8 = KTRAP_FRAME */
DIAG_TEXT void m0_diag_on_ip7(const uint32_t *trap)
{
    M0_DIAG_BLOCK *d = M0_DIAG;
    if (d->magic != M0_DIAG_MAGIC)
        return;

    uint32_t ticks = d->ip7_ticks + 1u;
    d->ip7_ticks = ticks;

    uint32_t epc  = trap ? trap[0xbcu / 4u] : 0u;
    uint32_t sp   = trap ? trap[0xa8u / 4u] : 0u;
    uint32_t sr   = trap ? trap[0xc0u / 4u] : 0u;
    uint32_t ra   = trap ? trap[0x11cu / 4u] : 0u;
    /* KiInterruptException saves the interrupted OldIrql at KTRAP_FRAME+0x114 before raising
     * KPCR->CurrentIrql (0xfffff509) to CLOCK2_LEVEL (8). Read OldIrql from trap+0x114! */
    uint8_t  irql = trap ? *((const uint8_t *)trap + 0x114u)
                         : *(const volatile uint8_t *)(uintptr_t)0xfffff509u;
    /* Exclude normal NT KiIdleLoop (NT+0x958b8..0x95928) & HalProcessorIdle (RA == NT+0x958b8),
     * which genuinely idle at DISPATCH_LEVEL (IRQL 2) when no thread is ready. */
    uint32_t is_idle = (d->nt_base != 0u) && (irql == 2u) &&
                       ((epc >= d->nt_base + 0x958b8u && epc <= d->nt_base + 0x95928u) ||
                        (ra == d->nt_base + 0x958b8u));

    d->last_epc  = epc;
    d->last_ra   = ra;
    d->last_sp   = sp;
    d->last_sr   = sr;
    d->last_irql = irql;

    /* Handle user/USB hotkey on-demand banner request or clear */
    uint32_t trig = d->manual_trigger;
    if (trig != 0u) {
        d->manual_trigger = 0u;
        if (trig == 2u) {
            d->freeze_latched = 0u;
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

    /* High-IRQL / SpinLock / DPC / ISR Livelock Watchdog:
     * If stuck at IRQL >= 2 outside KiIdleLoop for 350 consecutive IP7 ticks (~3.5s), latch & draw! */
    if (irql >= 2u && !is_idle) {
        uint32_t st = d->high_irql_streak + 1u;
        d->high_irql_streak = st;
        if (st > d->max_irql_streak)
            d->max_irql_streak = st;

        /* If keyboard IRQ 1 (IRQL 3) is masked for >= 0.5s, allow F12 (0x58) / ScrollLock (0x46) on PS/2 */
        if (irql >= 3u && st >= 50u && (diag_inb(0x64u) & 1u)) {
            uint8_t sc = diag_inb(0x60u);
            if (sc == 0x58u || sc == 0x46u)
                st = 350u;
        }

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
}

DIAG_TEXT void m0_diag_on_bugcheck(uint32_t code, uint32_t p1, uint32_t p2, uint32_t p3,
                                   uint32_t ra, uint32_t sp)
{
    M0_DIAG_BLOCK *d = M0_DIAG;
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
