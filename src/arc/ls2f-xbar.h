#ifndef LS2F_XBAR_H
#define LS2F_XBAR_H

#include <stdbool.h>
#include <stdint.h>

/* Loongson-2F (STLS2F01 UM0447 §9 / Datasheet §2.1.6) CPU-to-DDR Crossbar Window
 * validation & WIN3 configuration state machine.
 * Shared directly between src/arc/pmon-m0-boot.c and G2.6 host fault-injection tests. */

struct ls2f_xbar_win {
    uint64_t base;
    uint64_t mask;
    uint64_t mmap;
};

struct ls2f_xbar_ops {
    uint64_t (*read_u64)(uint32_t phys_lo);
    void     (*write_u64)(uint32_t phys_lo, uint64_t val);
    bool     (*probe_multipoint)(uint32_t base_lo, uint32_t size_mb);
};

/* Unreachable 40-bit parking address outside 36-bit MIPS PA space [0, 64 GiB).
 * Loongson-2F Datasheet §2.1.6 crossbar implements 40-bit PA (bits [39:20]; bits [63:40] read as 0
 * on real silicon). Used instead of MASK=0 (which matches ALL addresses) while transitioning WIN3. */
#define LS2F_XBAR_PARK_BASE 0x000000F000000000ULL
#define LS2F_XBAR_PARK_MASK 0x000000FFF0000000ULL

static inline bool ls2f_win_is_unused(const struct ls2f_xbar_win *w)
{
    return (w->base == 0ULL && w->mask == 0ULL && w->mmap == 0ULL);
}

/* Validate contiguous 1 MiB..4 GiB crossbar masks across 32-bit, 40-bit (real Loongson-2F silicon,
 * bits [63:40] == 0 -> hi == 0x000000ff), and 64-bit sign-extended emulator encodings (hi == 0xffffffff). */
static inline bool ls2f_valid_xbar_mask(uint64_t mask, uint64_t *inv_out)
{
    if (mask == 0ULL || (mask & 0xfffffULL) != 0ULL)
        return false;
    const uint32_t hi = (uint32_t)(mask >> 32);
    if (hi != 0xffffffffu && hi != 0x000000ffu && hi != 0x00000000u)
        return false;
    const uint32_t lo = (uint32_t)(mask & 0xffffffffULL);
    const uint32_t inv_lo = ~lo;
    if ((inv_lo & (inv_lo + 1u)) != 0u)
        return false;
    *inv_out = (uint64_t)inv_lo;
    return true;
}

/* Strict Loongson-2F Datasheet §2.1.6 single-MiB crossbar resolution:
 *  - Scans ALL 4 windows WIN0..WIN3; rejects any multi-window overlap/conflict (hits != 1).
 *  - Only strictly all-zero (BASE=0, MASK=0, MMAP=0) slots are treated as unused.
 *  - Non-zero MMAP with MASK=0, BASE=0 is treated as an active catch-all window (conflicts!).
 *  - Window hit:  (PA & MASK) == BASE
 *  - Output addr: (PA & ~MASK) | (MMAP & ~0xFFFFFULL)
 *  - Rejects non-contiguous masks, unaligned BASE, overlapping MMAP bits in ~MASK,
 *    and non-DDR target ports. */
static inline bool ls2f_resolve_ddr_1mb(const struct ls2f_xbar_win wins[4],
                                        uint64_t pa, uint64_t *ddr_out)
{
    unsigned hits = 0u;
    unsigned hit_w = 4u;
    for (unsigned w = 0u; w < 4u; ++w) {
        if (ls2f_win_is_unused(&wins[w]))
            continue;
        if ((pa & wins[w].mask) == wins[w].base) {
            ++hits;
            hit_w = w;
        }
    }
    if (hits != 1u || hit_w >= 4u)
        return false;

    uint64_t inv = 0ULL;
    if (!ls2f_valid_xbar_mask(wins[hit_w].mask, &inv))
        return false;
    const uint64_t base = wins[hit_w].base;
    const uint64_t mmap = wins[hit_w].mmap;
    if ((base & 0xfffffULL) != 0ULL || (base & inv) != 0ULL)
        return false;
    if ((mmap & 3ULL) != 0ULL)
        return false;
    const uint64_t mmap_hi = mmap & ~0xfffffULL;
    if ((mmap_hi & inv) != 0ULL)
        return false;
    *ddr_out = (pa & inv) | mmap_hi;
    return true;
}

/* Verify BOTH low 256 MiB RAM [0, 0x10000000) and high RAM [cpu_base, cpu_base + size_mb):
 *  - Low 256 MiB must resolve unambiguously & contiguously to DDR port 0 [low_ddr_start, low_ddr_end).
 *  - High RAM must resolve unambiguously & contiguously to DDR port 0 in [0x10000000, 0x100000000),
 *    completely disjoint from the live low-RAM DDR range [low_ddr_start, low_ddr_end). */
static inline bool ls2f_verify_highmem_windows(const struct ls2f_xbar_win wins[4],
                                               uint64_t cpu_base, uint32_t size_mb)
{
    if (size_mb < 3u || size_mb > 1792u || (cpu_base & 0xfffffu) != 0u)
        return false;

    uint64_t low_ddr_start = 0ULL;
    uint64_t prev_low = 0ULL;
    for (uint32_t m = 0u; m < 256u; ++m) {
        uint64_t ddr = 0ULL;
        if (!ls2f_resolve_ddr_1mb(wins, (uint64_t)m << 20, &ddr))
            return false;
        if (m == 0u)
            low_ddr_start = ddr;
        else if (ddr != prev_low + 0x100000ULL)
            return false;
        prev_low = ddr;
    }
    const uint64_t low_ddr_end = low_ddr_start + 0x10000000ULL;
    if (low_ddr_end < low_ddr_start)
        return false;

    uint64_t prev_ddr = 0ULL;
    for (uint32_t m = 0u; m < size_mb; ++m) {
        const uint64_t pa = cpu_base + ((uint64_t)m << 20);
        uint64_t ddr = 0ULL;
        if (!ls2f_resolve_ddr_1mb(wins, pa, &ddr))
            return false;
        if (ddr < 0x10000000ULL || ddr >= 0x100000000ULL)
            return false;
        if (ddr >= low_ddr_start && ddr < low_ddr_end)
            return false;
        if (m > 0u && ddr != prev_ddr + 0x100000ULL)
            return false;
        prev_ddr = ddr;
    }

    /* Also verify that every active window covering any part of [cpu_base, cpu_base + size_mb)
     * has zero multi-window overlap across its ENTIRE decoded power-of-two span (including prefix/tail). */
    for (unsigned w = 0u; w < 4u; ++w) {
        if (ls2f_win_is_unused(&wins[w]) || wins[w].mask == 0ULL)
            continue;
        uint64_t inv = 0ULL;
        if (!ls2f_valid_xbar_mask(wins[w].mask, &inv))
            continue;
        const uint64_t w_base  = wins[w].base;
        const uint64_t w_bytes = inv + 1ULL;
        const uint64_t hi_end  = cpu_base + ((uint64_t)size_mb << 20);
        if (w_base < hi_end && (inv >= 0x100000000ULL || cpu_base < w_base + w_bytes)) {
            if (inv >= 0x100000000ULL)
                return false;
            const uint32_t w_mb = (uint32_t)(w_bytes >> 20);
            for (uint32_t m = 0u; m < w_mb; ++m) {
                uint64_t tmp_ddr = 0ULL;
                if (!ls2f_resolve_ddr_1mb(wins, w_base + ((uint64_t)m << 20), &tmp_ddr))
                    return false;
            }
        }
    }
    return true;
}

/* Permit reprogramming WIN3 ONLY if it is:
 *  (a) strictly all-zero (unused), OR
 *  (b) already a valid 8089B 0x80000000 DDR port-0 window (may carry valid DDR attr bits [19:2]), OR
 *  (c) the real Yeeloong 8089B PMON unused 1 MiB DDR reset placeholder at
 *      BASE=0xFFFFFFFF_F0000000 (or 0x...FFF00000), MASK=0x...FFF00000 (1 MiB), MMAP==0ULL (exact).
 * Never touch low-RAM, PCI, Local, non-zero-MMAP MASK=0, or unrelated active high windows. */
static inline bool ls2f_win3_safe_to_reprogram(const struct ls2f_xbar_win *w3)
{
    if (ls2f_win_is_unused(w3))
        return true;
    uint64_t inv = 0ULL;
    if (!ls2f_valid_xbar_mask(w3->mask, &inv))
        return false;
    if ((w3->base & inv) != 0ULL)
        return false;
    if (w3->base == 0x80000000ULL)
        return (w3->mmap & 3ULL) == 0ULL;
    const uint32_t b_hi = (uint32_t)(w3->base >> 32);
    const uint32_t b_lo = (uint32_t)(w3->base & 0xffffffffULL);
    return ((b_lo == 0xf0000000u || b_lo == 0xfff00000u) &&
            (b_hi == 0xffffffffu || b_hi == 0x000000ffu || b_hi == 0u) &&
            inv == 0x000fffffULL && w3->mmap == 0ULL);
}

static inline void ls2f_read_all_xbar_wins_ops(const struct ls2f_xbar_ops *ops,
                                               struct ls2f_xbar_win wins[4])
{
    for (unsigned i = 0u; i < 4u; ++i) {
        wins[i].base = ops->read_u64(0x3ff00000u + i * 8u);
        wins[i].mask = ops->read_u64(0x3ff00020u + i * 8u);
        wins[i].mmap = ops->read_u64(0x3ff00040u + i * 8u);
    }
}

/* Verify that every 1 MiB across an entire newly-programmed window [win_base, win_base + win_bytes)
 * (including any prefix before 0x90000000 and rounded-up power-of-two tail) resolves uniquely to
 * DDR port 0 with zero overlap/conflict against WIN0..WIN2. */
static inline bool ls2f_verify_full_win_decode(const struct ls2f_xbar_win wins[4],
                                               uint64_t win_base, uint64_t win_bytes)
{
    if (win_bytes == 0ULL || win_bytes > 0x100000000ULL || (win_bytes & 0xfffffULL) != 0ULL)
        return false;
    const uint32_t win_mb = (uint32_t)(win_bytes >> 20);
    for (uint32_t m = 0u; m < win_mb; ++m) {
        uint64_t ddr = 0ULL;
        if (!ls2f_resolve_ddr_1mb(wins, win_base + ((uint64_t)m << 20), &ddr))
            return false;
    }
    return true;
}

/* Returns:
 *   1 = PMON window already valid & live (XBAR=OK)
 *   2 = programmed CPU_WIN3 & verified live (XBAR=SET)
 *   0 = unavailable / verification failed, WIN3 untouched or verified cleanly restored (XBAR=OFF)
 *   3 = WIN3 rollback readback mismatch (XBAR=ROLLBACK_FAIL; caller MUST abort boot with diagnostic) */
static inline uint32_t ls2f_ensure_highmem_window_ops(const struct ls2f_xbar_ops *ops,
                                                      uint32_t memsize_mb, uint32_t highmem_mb)
{
    struct ls2f_xbar_win wins[4];
    ls2f_read_all_xbar_wins_ops(ops, wins);
    if (ls2f_verify_highmem_windows(wins, 0x90000000ULL, highmem_mb) &&
        ops->probe_multipoint(0x90000000u, highmem_mb))
        return 1u;

    if (!ls2f_win3_safe_to_reprogram(&wins[3]))
        return 0u;

    /* Match Linux arch/mips/loongson2ef/common/mem.c: map CPU_WIN3 at 0x80000000
     * with smallest power-of-two size covering (memsize + highmem) MiB (max 2 GiB). */
    const uint64_t total_bytes = (uint64_t)(memsize_mb + highmem_mb) << 20;
    uint64_t win_bytes = 0x20000000ULL; /* 512 MiB min */
    while (win_bytes < total_bytes && win_bytes < 0x80000000ULL)
        win_bytes <<= 1;
    const uint64_t win_mask = ~(win_bytes - 1ULL);

    /* Try DDR MMAP=0x80000000 (Linux mem.c) first, then MMAP=0x00000000 (DDR offset 0).
     * Never write MASK=0 to "disable" WIN3; park at unreachable LS2F_XBAR_PARK_BASE instead.
     * Track touched_hw so pre-check rejections perform ZERO hardware MMIO writes. */
    static const uint64_t k_mmaps[2] = { 0x80000000ULL, 0x00000000ULL };
    bool touched_hw = false;
    for (unsigned t = 0u; t < 2u; ++t) {
        /* Pre-check BOTH highmem range AND entire decoded [0x80000000, +win_bytes) span */
        struct ls2f_xbar_win cand[4];
        for (unsigned c = 0u; c < 3u; ++c) {
            cand[c].base = wins[c].base;
            cand[c].mask = wins[c].mask;
            cand[c].mmap = wins[c].mmap;
        }
        cand[3].base = 0x80000000ULL;
        cand[3].mask = win_mask;
        cand[3].mmap = k_mmaps[t];
        if (!ls2f_verify_full_win_decode(cand, 0x80000000ULL, win_bytes) ||
            !ls2f_verify_highmem_windows(cand, 0x90000000ULL, highmem_mb))
            continue;

        touched_hw = true;
        ops->write_u64(0x3ff00018u, LS2F_XBAR_PARK_BASE);  /* Park WIN3 outside 36-bit PA */
        ops->write_u64(0x3ff00038u, LS2F_XBAR_PARK_MASK);
        ops->write_u64(0x3ff00058u, k_mmaps[t]);           /* CPU_WIN3_MMAP (port 0 = DDR) */
        ops->write_u64(0x3ff00018u, 0x80000000ULL);        /* CPU_WIN3_BASE */
        ops->write_u64(0x3ff00038u, win_mask);             /* CPU_WIN3_MASK */

        struct ls2f_xbar_win rb[4];
        ls2f_read_all_xbar_wins_ops(ops, rb);
        uint64_t rb_inv = 0ULL;
        if (rb[3].base == 0x80000000ULL &&
            ls2f_valid_xbar_mask(rb[3].mask, &rb_inv) &&
            (rb[3].mask & 0xffffffffULL) == (win_mask & 0xffffffffULL) &&
            (rb[3].mmap & ~0xfffffULL) == k_mmaps[t] && (rb[3].mmap & 3ULL) == 0ULL &&
            ls2f_verify_full_win_decode(rb, 0x80000000ULL, win_bytes) &&
            ls2f_verify_highmem_windows(rb, 0x90000000ULL, highmem_mb) &&
            ops->probe_multipoint(0x90000000u, highmem_mb))
            return 2u;
    }

    if (!touched_hw)
        return 0u;

    /* Restore original WIN3 cleanly with ZERO transient overlap on low 256 MiB [0, 0x10000000):
     *  - First park WIN3 outside 36-bit PA (BASE=0xF0_0000_0000, MASK=0xFF_F000_0000).
     *  - For an all-zero original slot: write MMAP=0, then MASK=0 while BASE is still PARK_BASE != 0
     *    (per §2.1.6 (PA & 0) == PARK_BASE is ALWAYS FALSE -> zero hits!), then clear BASE=0.
     *  - For a non-zero original slot (0x80000000 or PMON placeholder): write MMAP, BASE, MASK;
     *    BASE is never 0 so WIN3 never overlaps WIN0 at any intermediate MMIO write. */
    ops->write_u64(0x3ff00018u, LS2F_XBAR_PARK_BASE);
    ops->write_u64(0x3ff00038u, LS2F_XBAR_PARK_MASK);
    if (ls2f_win_is_unused(&wins[3])) {
        ops->write_u64(0x3ff00058u, 0ULL);
        ops->write_u64(0x3ff00038u, 0ULL);
        ops->write_u64(0x3ff00018u, 0ULL);
    } else {
        ops->write_u64(0x3ff00058u, wins[3].mmap);
        ops->write_u64(0x3ff00018u, wins[3].base);
        ops->write_u64(0x3ff00038u, wins[3].mask);
    }
    const uint64_t rb_base = ops->read_u64(0x3ff00018u);
    const uint64_t rb_mask = ops->read_u64(0x3ff00038u);
    const uint64_t rb_mmap = ops->read_u64(0x3ff00058u);
    if (rb_base != wins[3].base || rb_mask != wins[3].mask || rb_mmap != wins[3].mmap)
        return 3u;
    return 0u;
}

#endif /* LS2F_XBAR_H */
