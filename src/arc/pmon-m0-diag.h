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
    volatile uint32_t ec_lock_kseg0;   /* +0x11C: KSEG0 KSPIN_LOCK* shared by YLPOWER & RTL8187B */
    /* Versioned high-memory handoff sub-record (P1-01: independent magic/version/size/checksum) */
    volatile uint32_t highmem_magic;   /* +0x120: 'HMEM' = 0x484D454D */
    volatile uint32_t highmem_ver;     /* +0x124: 1 */
    volatile uint32_t highmem_size;    /* +0x128: 32 (8 words) */
    volatile uint32_t memsize_mb;      /* +0x12C: Low RAM in MiB (256 at PA 0x00000000) */
    volatile uint32_t highmem_mb;      /* +0x130: High RAM in MiB (>256 MiB, 0 if none) */
    volatile uint32_t highmem_base_lo; /* +0x134: High RAM physical base low 32 bits (0x90000000) */
    volatile uint32_t highmem_base_hi; /* +0x138: High RAM physical base high 32 bits (0) */
    volatile uint32_t highmem_csum;    /* +0x13C: integrity checksum over words +0x120..+0x138 */
} M0_DIAG_BLOCK;

#define M0_HIGHMEM_MAGIC 0x484D454Du
#define M0_HIGHMEM_VER   1u
#define M0_HIGHMEM_SIZE  32u

#define M0_DIAG ((M0_DIAG_BLOCK *)(uintptr_t)M0_DIAG_KSEG1_ADDR)

void m0_diag_early_init(void);
void m0_diag_set_bases(uint32_t nt_base, uint32_t hal_base);
void m0_diag_on_ip7(const uint32_t *trap_frame);
void m0_diag_on_bugcheck(uint32_t code, uint32_t p1, uint32_t p2, uint32_t p3, uint32_t ra, uint32_t sp);
void m0_diag_record_storm(uint32_t bit);

#endif /* PMON_M0_DIAG_H */
