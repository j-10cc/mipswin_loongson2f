/* Resident Hardware Watchdog & SM712 Freeze/Crash Black-Box Diagnostics (NT8089B.ELF).
 * Lives permanently in KSEG0 (.pde.text) with uncached state in ARC FirmwarePermanent
 * physical page 0x002ff000 (KSEG1 0xa02ff000), shared with USB8089.SYS and USBCTL.EXE.
 */
#ifndef PMON_M0_DIAG_H
#define PMON_M0_DIAG_H

#include <stdint.h>

#define M0_DIAG_MAGIC       0x44494147u /* 'DIAG' */
#define M0_DIAG_VERSION     0x00010001u
#define M0_DIAG_KSEG1_ADDR  0xa02ff000u

#define M0_HMEM_MAGIC       0x484d454du /* 'HMEM' */
#define M0_HMEM_VERSION     0x00010000u
#define M0_HMEM_FLAG_VALID  0x00000001u

#define M0_REASON_NONE      0u
#define M0_REASON_HIGH_IRQL 1u
#define M0_REASON_IRQ_STORM 2u
#define M0_REASON_BUGCHECK  3u
#define M0_REASON_MANUAL    4u

typedef struct {
    volatile uint32_t magic;
    volatile uint32_t version;
    volatile uint32_t nt_base;
    volatile uint32_t hal_base;
    volatile uint32_t usb_base;
    volatile uint32_t usb_size;
    volatile uint32_t sm712_vram_kseg1;
    volatile uint32_t ip7_ticks;
    volatile uint32_t ip6_irqs;
    volatile uint32_t ip2_irqs;
    volatile uint32_t last_irq_vec;
    volatile uint32_t storm_events;
    volatile uint32_t storm_last_bit;
    volatile uint32_t high_irql_streak;
    volatile uint32_t max_irql_streak;
    volatile uint32_t last_epc;
    volatile uint32_t last_ra;
    volatile uint32_t last_sp;
    volatile uint32_t last_sr;
    volatile uint32_t last_irql;
    volatile uint32_t hal_breadcrumb;
    volatile uint32_t usb_stage;
    volatile uint32_t usb_detail;
    volatile uint32_t usb_last_err;
    volatile uint32_t freeze_latched;
    volatile uint32_t freeze_epc;
    volatile uint32_t freeze_ra;
    volatile uint32_t freeze_sp;
    volatile uint32_t freeze_sr;
    volatile uint32_t freeze_cause;
    volatile uint32_t freeze_badvaddr;
    volatile uint32_t freeze_irql;
    volatile uint32_t bugcheck_code;
    volatile uint32_t bugcheck_p1;
    volatile uint32_t bugcheck_p2;
    volatile uint32_t bugcheck_p3;
    volatile uint32_t manual_trigger;  /* Set to 1 by USB8089/USBCTL to draw/refresh, 2 to clear */
    volatile uint32_t cs5536_valid[2]; /* 0 = 00:0e.4 OHCI, 1 = 00:0e.5 EHCI */
    uint8_t           cs5536_cfg[2][64];
    /* PMON-reported physical memory geometry (populated & signed by NT48089B.ELF before ARC boot) */
    volatile uint32_t memsize_mb;       /* +0x11c: Low RAM in MiB (256 at PA 0x00000000) */
    volatile uint32_t highmem_mb;       /* +0x120: High RAM in MiB (>256 MiB, 0 if none) */
    volatile uint32_t highmem_base_lo;  /* +0x124: High RAM physical base low 32 bits (0x90000000) */
    volatile uint32_t highmem_base_hi;  /* +0x128: High RAM physical base high 32 bits (0) */
    volatile uint32_t highmem_magic;    /* +0x12c: M0_HMEM_MAGIC ('HMEM') */
    volatile uint32_t highmem_version;  /* +0x130: M0_HMEM_VERSION (0x00010000) */
    volatile uint32_t highmem_flags;    /* +0x134: M0_HMEM_FLAG_VALID when validated */
    volatile uint32_t highmem_checksum; /* +0x138: Integrity checksum over HMEM fields */
} M0_DIAG_BLOCK;

static inline uint32_t m0_hmem_checksum(uint32_t magic, uint32_t ver, uint32_t flags,
                                        uint32_t low_mb, uint32_t high_mb,
                                        uint32_t base_lo, uint32_t base_hi)
{
    return (magic ^ ver ^ flags ^ low_mb ^ high_mb ^ base_lo ^ base_hi) + 0x9e3779b9u;
}

/* Verified Loongson-2F DDR2 high-memory sizes (>256 MiB, strictly inside [0x90000000, 0x100000000)):
 * 256 (512 MiB), 512 (768 MiB), 768 (1 GiB 8089B), 1280 (1.5 GiB), 1792 (2 GiB max). */
static inline int m0_is_valid_loongson2f_highmem(uint32_t mb)
{
    return mb == 256u || mb == 512u || mb == 768u || mb == 1280u || mb == 1792u;
}

#define M0_DIAG ((M0_DIAG_BLOCK *)(uintptr_t)M0_DIAG_KSEG1_ADDR)

void m0_diag_early_init(void);
void m0_diag_set_bases(uint32_t nt_base, uint32_t hal_base);
void m0_diag_on_ip7(const uint32_t *trap_frame);
void m0_diag_on_bugcheck(uint32_t code, uint32_t p1, uint32_t p2, uint32_t p3, uint32_t ra, uint32_t sp);
void m0_diag_record_storm(uint32_t bit);

#endif /* PMON_M0_DIAG_H */
