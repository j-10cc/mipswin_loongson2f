/* NT 4.0 MIPS Shared Cross-Driver ENE KB3310B EC Transaction Serializer
 * Shared by YLPOWER.SYS (caller_id=1) and RTL8187B.SYS (caller_id=2) without
 * cross-driver DLL load dependencies and without touching NT 3.51 nt-toolchain.
 *
 * Strictly Partitioned Resident Page Layout (physical page 0x002ff000, 4 KiB):
 *   - [0x000..0x1ff) KSEG1 0xa02ff000 : M0_DIAG_BLOCK (watchdog & CS5536 handoff)
 *   - [0x200..0x23f) KSEG1 0xa02ff200 : NT4_EC_SHARED_DIAG (64 B read-only EC telemetry)
 *   - [0x300..0x7ff) KSEG1 0xa02ff300 : Reserved (used ONLY in #ifdef NT4_TEST_INJECT builds)
 *   - [0x800..0x83f) KSEG0 0x802ff800 : Dedicated 64 B cache line for shared KSPIN_LOCK
 *                                       (NEVER accessed via KSEG1 anywhere in boot/drivers!)
 */
#ifndef NT4_EC_LOCK_H
#define NT4_EC_LOCK_H

#include <stdint.h>

#define NT4_EC_SHARED_MAGIC     0x45434C4Bu /* 'ECLK' */
#define NT4_EC_DIAG_PHYS_OFF    0x0200u
#define NT4_EC_SIM_PHYS_OFF     0x0300u
#define NT4_EC_LOCK_PHYS_OFF    0x0800u

#define NT4_EC_DIAG_KSEG1_ADDR  (0xa02ff000u + NT4_EC_DIAG_PHYS_OFF)
#define NT4_EC_SIM_KSEG1_ADDR   (0xa02ff000u + NT4_EC_SIM_PHYS_OFF)
#define NT4_EC_LOCK_KSEG0_ADDR  (0x802ff000u + NT4_EC_LOCK_PHYS_OFF)

#define NT4_EC_CALLER_YLPWR     1u
#define NT4_EC_CALLER_WIFI      2u

typedef struct {
    volatile uint32_t magic;
    volatile uint32_t in_tx;
    volatile uint32_t shadow_idx_hi;
    volatile uint32_t shadow_idx_lo;
    volatile uint32_t ylpwr_tx_count;
    volatile uint32_t wifi_tx_count;
    volatile uint32_t reentrancy_violations;
    volatile uint32_t pair_mismatch_count;
    volatile uint32_t irql_reject_count;
    volatile uint32_t last_addr;
    volatile uint32_t last_val;
    volatile uint32_t reserved[5]; /* Exact 64-byte (0x40) cache-line-aligned block */
} NT4_EC_SHARED_DIAG;

typedef char nt4_ec_diag_sz_assert[(sizeof(NT4_EC_SHARED_DIAG) == 0x40u) ? 1 : -1];
typedef char nt4_ec_diag_no_overlap[(NT4_EC_DIAG_PHYS_OFF + sizeof(NT4_EC_SHARED_DIAG) <= NT4_EC_SIM_PHYS_OFF) ? 1 : -1];
typedef char nt4_ec_lock_line_align[((NT4_EC_LOCK_PHYS_OFF & 0x3fu) == 0u && NT4_EC_LOCK_PHYS_OFF >= 0x0800u) ? 1 : -1];

#ifdef NT4_TEST_INJECT
typedef struct {
    volatile uint32_t sim_enable;
    volatile uint32_t test_stall_us;
    volatile uint32_t pad[14];         /* 64 B header at 0x0300..0x033f */
    volatile uint8_t  sim_regs[0x400]; /* 1024 B shadow at 0x0340..0x073f (< 0x0800!) */
} NT4_EC_SIM_BLOCK;

typedef char nt4_ec_sim_no_overlap[(NT4_EC_SIM_PHYS_OFF + sizeof(NT4_EC_SIM_BLOCK) <= NT4_EC_LOCK_PHYS_OFF) ? 1 : -1];
#define NT4_EC_SIM ((NT4_EC_SIM_BLOCK *)(uintptr_t)NT4_EC_SIM_KSEG1_ADDR)
#define NT4_EC_IS_SIM_ACTIVE() (NT4_EC_SIM->sim_enable != 0u)
#else
#define NT4_EC_IS_SIM_ACTIVE() 0u
#endif

#define NT4_EC_DIAG      ((NT4_EC_SHARED_DIAG *)(uintptr_t)NT4_EC_DIAG_KSEG1_ADDR)
#define NT4_EC_SPINLOCK  ((uint32_t *)(uintptr_t)NT4_EC_LOCK_KSEG0_ADDR)
#define NT4_KPCR_IRQL    (*(const volatile uint8_t *)(uintptr_t)0xfffff509u)

extern void KeAcquireSpinLock(uint32_t *SpinLock, uint8_t *OldIrql);
extern void KeReleaseSpinLock(uint32_t *SpinLock, uint8_t NewIrql);
extern void KeStallExecutionProcessor(uint32_t Microseconds);

static inline void nt4_ec_ensure_init(void)
{
    NT4_EC_SHARED_DIAG *diag = NT4_EC_DIAG;
    if (diag->magic == NT4_EC_SHARED_MAGIC)
        return;

    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    uint32_t masked = sr & ~1u;
    __asm__ volatile("mtc0 %0,$12\n\tnop\n\tnop" :: "r"(masked) : "memory");
    if (diag->magic != NT4_EC_SHARED_MAGIC) {
        volatile uint8_t *p = (volatile uint8_t *)diag;
        for (uint32_t i = 0u; i < sizeof(NT4_EC_SHARED_DIAG); ++i)
            p[i] = 0u;
#ifdef NT4_TEST_INJECT
        volatile uint8_t *sp = (volatile uint8_t *)NT4_EC_SIM;
        for (uint32_t i = 0u; i < sizeof(NT4_EC_SIM_BLOCK); ++i)
            sp[i] = 0u;
#endif
        *NT4_EC_SPINLOCK = 0u;
        __asm__ volatile("sync" ::: "memory");
        diag->magic = NT4_EC_SHARED_MAGIC;
        __asm__ volatile("sync" ::: "memory");
    }
    __asm__ volatile("mtc0 %0,$12\n\tnop" :: "r"(sr) : "memory");
}

static inline uint8_t nt4_ec_read_locked_body(volatile uint8_t *ec_io, uint16_t addr, uint32_t caller_id)
{
    NT4_EC_SHARED_DIAG *diag = NT4_EC_DIAG;
    uint8_t hi = (uint8_t)(addr >> 8);
    uint8_t lo = (uint8_t)(addr & 0xffu);

    if (diag->in_tx != 0u)
        diag->reentrancy_violations++;
    diag->in_tx = caller_id;

    ec_io[1] = hi;
    diag->shadow_idx_hi = hi;
    __asm__ volatile("sync" ::: "memory");

    uint32_t extra = 0u;
#ifdef NT4_TEST_INJECT
    extra = NT4_EC_SIM->test_stall_us;
    if (extra > 50u) extra = 50u;
    if (extra != 0u)
        KeStallExecutionProcessor(extra);
#endif

    ec_io[2] = lo;
    diag->shadow_idx_lo = lo;
    __asm__ volatile("sync" ::: "memory");
    KeStallExecutionProcessor(3u + extra);

    if (diag->shadow_idx_hi != hi || diag->shadow_idx_lo != lo || diag->in_tx != caller_id)
        diag->pair_mismatch_count++;

    uint16_t eff_addr = (uint16_t)((diag->shadow_idx_hi << 8) | (diag->shadow_idx_lo & 0xffu));
    uint8_t val = ec_io[3];
#ifdef NT4_TEST_INJECT
    if (NT4_EC_SIM->sim_enable && eff_addr >= 0xF400u && eff_addr < 0xF800u)
        val = NT4_EC_SIM->sim_regs[eff_addr - 0xF400u];
#endif

    diag->last_addr = eff_addr;
    diag->last_val  = val;
    if (caller_id == NT4_EC_CALLER_YLPWR)
        diag->ylpwr_tx_count++;
    else
        diag->wifi_tx_count++;
    diag->in_tx = 0u;
    __asm__ volatile("sync" ::: "memory");
    return val;
}

static inline uint8_t nt4_ec_tx_read8(volatile uint8_t *ec_io, uint16_t addr, uint32_t caller_id)
{
    if (!ec_io)
        return 0xffu;
    nt4_ec_ensure_init();
    if (NT4_KPCR_IRQL > 2u /* DISPATCH_LEVEL */) {
        NT4_EC_DIAG->irql_reject_count++;
        return 0xffu;
    }
    uint8_t old_irql = 0u;
    KeAcquireSpinLock(NT4_EC_SPINLOCK, &old_irql);
    uint8_t val = nt4_ec_read_locked_body(ec_io, addr, caller_id);
    KeReleaseSpinLock(NT4_EC_SPINLOCK, old_irql);
    return val;
}

static inline uint16_t nt4_ec_tx_read16(volatile uint8_t *ec_io, uint16_t addr_hi, uint32_t caller_id)
{
    if (!ec_io)
        return 0xffffu;
    nt4_ec_ensure_init();
    if (NT4_KPCR_IRQL > 2u /* DISPATCH_LEVEL */) {
        NT4_EC_DIAG->irql_reject_count++;
        return 0xffffu;
    }
    uint8_t old_irql = 0u;
    KeAcquireSpinLock(NT4_EC_SPINLOCK, &old_irql);
    uint16_t hi = nt4_ec_read_locked_body(ec_io, addr_hi, caller_id);
    uint16_t lo = nt4_ec_read_locked_body(ec_io, (uint16_t)(addr_hi + 1u), caller_id);
    KeReleaseSpinLock(NT4_EC_SPINLOCK, old_irql);
    return (uint16_t)((hi << 8) | lo);
}

static inline void nt4_ec_tx_write8(volatile uint8_t *ec_io, uint16_t addr, uint8_t val, uint32_t caller_id)
{
    if (!ec_io)
        return;
    nt4_ec_ensure_init();
    if (NT4_KPCR_IRQL > 2u /* DISPATCH_LEVEL */) {
        NT4_EC_DIAG->irql_reject_count++;
        return;
    }

    uint8_t old_irql = 0u;
    KeAcquireSpinLock(NT4_EC_SPINLOCK, &old_irql);

    NT4_EC_SHARED_DIAG *diag = NT4_EC_DIAG;
    uint8_t hi = (uint8_t)(addr >> 8);
    uint8_t lo = (uint8_t)(addr & 0xffu);

    if (diag->in_tx != 0u)
        diag->reentrancy_violations++;
    diag->in_tx = caller_id;

    ec_io[1] = hi;
    diag->shadow_idx_hi = hi;
    __asm__ volatile("sync" ::: "memory");

#ifdef NT4_TEST_INJECT
    uint32_t extra = NT4_EC_SIM->test_stall_us;
    if (extra > 50u) extra = 50u;
    if (extra != 0u)
        KeStallExecutionProcessor(extra);
#endif

    ec_io[2] = lo;
    diag->shadow_idx_lo = lo;
    __asm__ volatile("sync" ::: "memory");

#ifdef NT4_TEST_INJECT
    if (extra != 0u)
        KeStallExecutionProcessor(extra);
#endif

    if (diag->shadow_idx_hi != hi || diag->shadow_idx_lo != lo || diag->in_tx != caller_id)
        diag->pair_mismatch_count++;

    uint16_t eff_addr = (uint16_t)((diag->shadow_idx_hi << 8) | (diag->shadow_idx_lo & 0xffu));
    ec_io[3] = val;
#ifdef NT4_TEST_INJECT
    if (NT4_EC_SIM->sim_enable && eff_addr >= 0xF400u && eff_addr < 0xF800u)
        NT4_EC_SIM->sim_regs[eff_addr - 0xF400u] = val;
#endif
    __asm__ volatile("sync" ::: "memory");
    KeStallExecutionProcessor(3u);

    diag->last_addr = eff_addr;
    diag->last_val  = val;
    if (caller_id == NT4_EC_CALLER_YLPWR)
        diag->ylpwr_tx_count++;
    else
        diag->wifi_tx_count++;
    diag->in_tx = 0u;
    __asm__ volatile("sync" ::: "memory");

    KeReleaseSpinLock(NT4_EC_SPINLOCK, old_irql);
}

#endif /* NT4_EC_LOCK_H */
