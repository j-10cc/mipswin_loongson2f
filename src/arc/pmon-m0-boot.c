/* M0 Unified Bootloader (NT8089B.ELF):
 * Combines:
 *   Mode 1 (OS / Phase 2 / Desktop): Proven R17 UP NTOSKRNL.EXE + HAL8089B.DLL
 *     (Global CCA=2, 64-slot JTLB, KUSEG 4 KiB fix, early HAL IP3 mask at +0x4a0,
 *      first-boot FRAMEBUF.DLL + Services\sm712 self-heal, KB3310B EC reboot).
 *   Mode 2 (Text Setup): Proven R13 MP NTKRNLMP.EXE + HAL8089B.DLL
 *     (Global CCA=2, 64-slot JTLB, KUSEG 4 KiB fix, SPDDLANG 16-bpp fix,
 *      ATDISK write/partition unlocked, i8042 AUX/PS2 mouse, KB3310B EC reboot).
 */
#include "pmon-native.h"
#include "pmon-console.h"
#include "arc.h"
#include "fat.h"
#include "file.h"
#include "qemu-ide.h"
#include "pmon_handoff.h"
#include "pmon-boot-r14-framebuf.h"
#include "pmon-m0-diag.h"

#define PMON_SAFE_NOP 0x00200825u

extern int arc_qemu_main(void);
extern uint32_t m0_boot_mode;
extern uint32_t m3_cache_mode;
extern uint32_t m3_tlb_resume;
extern uint32_t m3_pfn_uncached[2048];
extern void m3_reclaim_pfn_if_unmapped(uint32_t page_frame);
extern void m3_tlb_refill_80000024(void);
extern void m3_tlb_refill_800001c8(void);
extern void m3_tlb_wi_common(void);
extern void m3_tlb_wr_common(void);
extern void m3_hal_sweep_dcache(void);
extern void m3_hal_sweep_icache(void);
extern void m3_hal_flush_io_buffers(void);
extern void m3_hal_change_color_page(void);
extern void m3_hal_flush_dcache_page(void);
extern void m0_os_kernel_handoff(void);
extern void m0_setup_kernel_handoff(void);
extern void r14_nt_2f_dispatch(void);
extern void m0_mp_2f_dispatch(void);
extern void r14_sync_only(void);
extern void pmon_clean_refill_install(void);
extern void pmon_native_general_vector(void);
extern void pmon_native_general_restore_k1(void);
extern void pmon_native_general_cause(void);
extern void pmon_native_refill_save_pte(void);
extern void pmon_native_refill_load_pte(void);
extern void pmon_native_refill_clear_general(void);
extern void pmon_native_refill_clear_fast(void);
extern void pmon_native_refill_clear_nested(void);
extern void pmon_native_flush_random_tlb(void);
extern void pmon_native_flush_range_tlb(void);
extern void pmon_native_tlb_refill_80000034(void);
extern void pmon_native_tlb_refill_800001c8(void);
extern void r14_refill_save_pte(void);
extern void r14_tlb_refill_80000024(void);
extern void r14_refill_clear_fast(void);
extern void r14_clear_large_pages(void);
extern void r14_clean_ip3(void);
extern void r17_hal_clean_ip3(void);
extern uint32_t m2_hal_get_bus_data(uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t);
extern uint32_t m2_hal_get_bus_data_by_offset(uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t, uint32_t);
extern uint32_t m2_hal_set_bus_data(uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t);
extern uint32_t m2_hal_set_bus_data_by_offset(uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t, uint32_t);
extern uint32_t m2_hal_translate_bus_address(uint32_t, uint32_t, uint64_t, uint32_t *, uint64_t *);
extern uint32_t m2_hal_get_interrupt_vector(uint32_t, uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t *);
extern uint32_t m2_hal_enable_irq(uint32_t, uint32_t, uint32_t);
extern void m2_hal_disable_irq(uint32_t, uint32_t);
extern void m2_init_cs5536_usb_cache(void);
extern void m0_bugcheck_tramp(void);
extern uint32_t m0_bugcheck_resume;
extern void pmon_clean_ip3(void);
extern void r14_phase1_sm712_tramp(void);
extern void pmon_text_query(uint32_t *, uint32_t *, uint32_t *, uint32_t *);
extern void pmon_text_acquire(void (*)(void));
extern void pmon_text_set(uint32_t, uint32_t);

static uint32_t arc_boot_status[174];
volatile uint32_t *pmon_native_report(void) { return arc_boot_status; }
uint32_t clean_tlb_slots;
uint32_t r14_large_page_resume;
uint32_t r14_nt_base;
uint32_t r14_rtl_append_unicode;
uint32_t r17_hal_irq_resume;

/* Dynamic TLB normalization trampolines (10 sites x 18 words, resident in KSEG0). */
static uint32_t m0_tlb_trampolines[10][18] __attribute__((aligned(32)));

static uint32_t peek_word(uint32_t address) { return *(volatile uint32_t *)(uintptr_t)address; }
/* P2-03: Overflow-safe span validation strictly inside ARC_FREE_MEMORY [0x80300000, 0x8FF00000)
 * (above resident firmware permanent [0x80000000, 0x80300000) and below 1 MiB PMON reserve). */
static bool boot_ram_range(uint32_t address, uint32_t length)
{
    return !(address & 3u) && length > 0u &&
           address >= 0x80300000u && address < 0x8ff00000u &&
           length <= (0x8ff00000u - address);
}

static uint32_t m0_highmem_checksum(uint32_t magic, uint32_t ver, uint32_t sz,
                                    uint32_t mem_mb, uint32_t hi_mb,
                                    uint32_t base_lo, uint32_t base_hi)
{
    uint32_t h = 0x811c9dc5u;
    const uint32_t w[7] = { magic, ver, sz, mem_mb, hi_mb, base_lo, base_hi };
    for (unsigned i = 0u; i < 7u; ++i) {
        h ^= w[i];
        h = (h << 5) | (h >> 27);
        h += 0x9e3779b9u;
    }
    return h;
}

/* P1-01: Loongson-2F CPU-to-DDR Crossbar address window verification (PA 0x3FF00000).
 * Reads a 64-bit register via 64-bit XKPHYS uncached (0x9000_0000_0000_0000 | phys_lo)
 * using two 32-bit lw ops with CP0.Status.KX temporarily enabled. */
struct ls2f_xbar_win {
    uint64_t base;
    uint64_t mask;
    uint64_t mmap;
};

static uint64_t ls2f_read_xbar_u64(uint32_t phys_lo)
{
    uint32_t lo = 0u, hi = 0u;
    uint32_t sr_old = 0u, sr_new = 0u, xk_reg = 0u;
    __asm__ volatile(
        ".set push\n\t"
        ".set noreorder\n\t"
        ".set noat\n\t"
        "mfc0   %[old], $12\n\t"
        "ori    %[nw], %[old], 0x81\n\t"      /* Set KX=1, IE=1 */
        "xori   %[nw], %[nw], 0x01\n\t"       /* Clear IE=0 during XKPHYS access */
        "mtc0   %[nw], $12\n\t"
        "or     $at, $at, $zero\n\t"
        "or     $at, $at, $zero\n\t"
        "lui    %[xk], 0x9000\n\t"
        "dsll32 %[xk], %[xk], 0\n\t"
        "dsll32 %[lo], %[pa], 0\n\t"
        "dsrl32 %[lo], %[lo], 0\n\t"
        "or     %[xk], %[xk], %[lo]\n\t"
        "lw     %[lo], 0(%[xk])\n\t"
        "lw     %[hi], 4(%[xk])\n\t"
        "mtc0   %[old], $12\n\t"
        "or     $at, $at, $zero\n\t"
        "or     $at, $at, $zero\n\t"
        ".set pop\n\t"
        : [lo] "=&r"(lo), [hi] "=&r"(hi), [old] "=&r"(sr_old),
          [nw] "=&r"(sr_new), [xk] "=&r"(xk_reg)
        : [pa] "r"(phys_lo)
        : "memory");
    return ((uint64_t)hi << 32) | (uint64_t)lo;
}

static void ls2f_write_xbar_u64(uint32_t phys_lo, uint64_t val)
{
    const uint32_t lo = (uint32_t)(val & 0xffffffffULL);
    const uint32_t hi = (uint32_t)(val >> 32);
    uint32_t sr_old = 0u, sr_new = 0u, xk_reg = 0u, tmp = 0u;
    __asm__ volatile(
        ".set push\n\t"
        ".set noreorder\n\t"
        ".set noat\n\t"
        "mfc0   %[old], $12\n\t"
        "ori    %[nw], %[old], 0x81\n\t"
        "xori   %[nw], %[nw], 0x01\n\t"
        "mtc0   %[nw], $12\n\t"
        "or     $at, $at, $zero\n\t"
        "or     $at, $at, $zero\n\t"
        "lui    %[xk], 0x9000\n\t"
        "dsll32 %[xk], %[xk], 0\n\t"
        "dsll32 %[tmp], %[pa], 0\n\t"
        "dsrl32 %[tmp], %[tmp], 0\n\t"
        "or     %[xk], %[xk], %[tmp]\n\t"
        "sw     %[lo], 0(%[xk])\n\t"
        "sw     %[hi], 4(%[xk])\n\t"
        "sync\n\t"
        "mtc0   %[old], $12\n\t"
        "or     $at, $at, $zero\n\t"
        "or     $at, $at, $zero\n\t"
        ".set pop\n\t"
        : [old] "=&r"(sr_old), [nw] "=&r"(sr_new),
          [xk] "=&r"(xk_reg), [tmp] "=&r"(tmp)
        : [pa] "r"(phys_lo), [lo] "r"(lo), [hi] "r"(hi)
        : "memory");
}

static uint32_t ls2f_xkphys_read_u32(uint32_t phys_lo)
{
    uint32_t val = 0u, sr_old = 0u, sr_new = 0u, xk_reg = 0u, tmp = 0u;
    __asm__ volatile(
        ".set push\n\t"
        ".set noreorder\n\t"
        ".set noat\n\t"
        "mfc0   %[old], $12\n\t"
        "ori    %[nw], %[old], 0x81\n\t"
        "xori   %[nw], %[nw], 0x01\n\t"
        "mtc0   %[nw], $12\n\t"
        "or     $at, $at, $zero\n\t"
        "or     $at, $at, $zero\n\t"
        "lui    %[xk], 0x9000\n\t"
        "dsll32 %[xk], %[xk], 0\n\t"
        "dsll32 %[tmp], %[pa], 0\n\t"
        "dsrl32 %[tmp], %[tmp], 0\n\t"
        "or     %[xk], %[xk], %[tmp]\n\t"
        "lw     %[val], 0(%[xk])\n\t"
        "mtc0   %[old], $12\n\t"
        "or     $at, $at, $zero\n\t"
        "or     $at, $at, $zero\n\t"
        ".set pop\n\t"
        : [val] "=&r"(val), [old] "=&r"(sr_old), [nw] "=&r"(sr_new),
          [xk] "=&r"(xk_reg), [tmp] "=&r"(tmp)
        : [pa] "r"(phys_lo)
        : "memory");
    return val;
}

static void ls2f_xkphys_write_u32(uint32_t phys_lo, uint32_t val)
{
    uint32_t sr_old = 0u, sr_new = 0u, xk_reg = 0u, tmp = 0u;
    __asm__ volatile(
        ".set push\n\t"
        ".set noreorder\n\t"
        ".set noat\n\t"
        "mfc0   %[old], $12\n\t"
        "ori    %[nw], %[old], 0x81\n\t"
        "xori   %[nw], %[nw], 0x01\n\t"
        "mtc0   %[nw], $12\n\t"
        "or     $at, $at, $zero\n\t"
        "or     $at, $at, $zero\n\t"
        "lui    %[xk], 0x9000\n\t"
        "dsll32 %[xk], %[xk], 0\n\t"
        "dsll32 %[tmp], %[pa], 0\n\t"
        "dsrl32 %[tmp], %[tmp], 0\n\t"
        "or     %[xk], %[xk], %[tmp]\n\t"
        "sw     %[val], 0(%[xk])\n\t"
        "sync\n\t"
        "mtc0   %[old], $12\n\t"
        "or     $at, $at, $zero\n\t"
        "or     $at, $at, $zero\n\t"
        ".set pop\n\t"
        : [old] "=&r"(sr_old), [nw] "=&r"(sr_new),
          [xk] "=&r"(xk_reg), [tmp] "=&r"(tmp)
        : [pa] "r"(phys_lo), [val] "r"(val)
        : "memory");
}

/* Simultaneous non-destructive 3-point probe (first, mid, last page) with dual complement
 * patterns to detect unbacked bus, internal holes, and address-line aliasing/wrap. */
static bool ls2f_probe_highmem_multipoint(uint32_t base_lo, uint32_t size_mb)
{
    if (size_mb < 3u || size_mb > 1792u)
        return false;
    const uint32_t addrs[3] = {
        base_lo,
        base_lo + ((size_mb >> 1) << 20),
        base_lo + (size_mb << 20) - 4096u
    };
    const uint32_t pats[3] = { 0x5a3c96e1u, 0x6b4da7f2u, 0x7c5eb803u };
    uint32_t orig[3];
    for (unsigned i = 0u; i < 3u; ++i)
        orig[i] = ls2f_xkphys_read_u32(addrs[i]);

    bool ok = true;
    for (unsigned i = 0u; i < 3u; ++i)
        ls2f_xkphys_write_u32(addrs[i], pats[i]);
    for (unsigned i = 0u; i < 3u; ++i) {
        if (ls2f_xkphys_read_u32(addrs[i]) != pats[i])
            ok = false;
    }
    if (ok) {
        for (unsigned i = 0u; i < 3u; ++i)
            ls2f_xkphys_write_u32(addrs[i], ~pats[i]);
        for (unsigned i = 0u; i < 3u; ++i) {
            if (ls2f_xkphys_read_u32(addrs[i]) != ~pats[i])
                ok = false;
        }
    }
    for (unsigned i = 3u; i > 0u; --i)
        ls2f_xkphys_write_u32(addrs[i - 1u], orig[i - 1u]);
    return ok;
}

/* Strict Loongson-2F Datasheet §2.1.6 single-MiB crossbar resolution:
 *  - Window hit:  (PA & MASK) == BASE  (in hardware priority order WIN0..WIN3)
 *  - Output addr: (PA & ~MASK) | (MMAP & ~0xFFFFFULL)
 *  - Rejects non-contiguous masks, unaligned BASE, overlapping MMAP bits in ~MASK,
 *    and non-DDR target ports. */
static bool ls2f_resolve_ddr_1mb(const struct ls2f_xbar_win wins[4],
                                 uint64_t pa, uint64_t *ddr_out)
{
    unsigned w = 0u;
    for (; w < 4u; ++w) {
        if (wins[w].mask != 0ULL && (pa & wins[w].mask) == wins[w].base)
            break;
    }
    if (w == 4u)
        return false;
    const uint64_t mask = wins[w].mask;
    const uint64_t base = wins[w].base;
    const uint64_t mmap = wins[w].mmap;
    const uint64_t inv  = ~mask;
    if ((mask & 0xfffffULL) != 0ULL || (inv & (inv + 1ULL)) != 0ULL)
        return false;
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
 *  - Low 256 MiB must resolve contiguously to DDR port 0 at [low_ddr_start, low_ddr_end).
 *  - High RAM must resolve contiguously to DDR port 0 in [0x10000000, 0x100000000),
 *    completely disjoint from the live low-RAM DDR range [low_ddr_start, low_ddr_end). */
static bool ls2f_verify_highmem_windows(const struct ls2f_xbar_win wins[4],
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
            return false; /* Cross-window alias with low 256 MiB RAM DDR range */
        if (m > 0u && ddr != prev_ddr + 0x100000ULL)
            return false;
        prev_ddr = ddr;
    }
    return true;
}

static bool ls2f_win3_safe_to_reprogram(const struct ls2f_xbar_win *w3)
{
    if (w3->mask == 0ULL)
        return true;
    /* Only permit reprogramming WIN3 if it is already an 8089B 0x80000000 DDR window
     * (never touch low-RAM, PCI, or unrelated active high-address windows). */
    const uint64_t inv = ~w3->mask;
    if ((w3->mask & 0xfffffULL) != 0ULL || (inv & (inv + 1ULL)) != 0ULL)
        return false;
    if ((w3->base & inv) != 0ULL || w3->base != 0x80000000ULL)
        return false;
    return (w3->mmap & 3ULL) == 0ULL;
}

static void ls2f_read_all_xbar_wins(struct ls2f_xbar_win wins[4])
{
    for (unsigned i = 0u; i < 4u; ++i) {
        wins[i].base = ls2f_read_xbar_u64(0x3ff00000u + i * 8u);
        wins[i].mask = ls2f_read_xbar_u64(0x3ff00020u + i * 8u);
        wins[i].mmap = ls2f_read_xbar_u64(0x3ff00040u + i * 8u);
    }
}

/* Returns:
 *   1 = PMON window already valid & live (XBAR=OK)
 *   2 = programmed CPU_WIN3 & verified live (XBAR=SET)
 *   0 = unavailable / verification failed, WIN3 untouched or verified cleanly restored (XBAR=OFF)
 *   3 = WIN3 rollback readback mismatch (XBAR=ROLLBACK_FAIL; caller MUST abort boot) */
static uint32_t ls2f_ensure_highmem_window(uint32_t memsize_mb, uint32_t highmem_mb)
{
    struct ls2f_xbar_win wins[4];
    ls2f_read_all_xbar_wins(wins);
    if (ls2f_verify_highmem_windows(wins, 0x90000000ULL, highmem_mb) &&
        ls2f_probe_highmem_multipoint(0x90000000u, highmem_mb))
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

    /* Try DDR MMAP=0x80000000 (Linux mem.c) first, then MMAP=0x00000000 (DDR offset 0). */
    static const uint64_t k_mmaps[2] = { 0x80000000ULL, 0x00000000ULL };
    for (unsigned t = 0u; t < 2u; ++t) {
        ls2f_write_xbar_u64(0x3ff00038u, 0ULL);                /* Disable WIN3 first */
        ls2f_write_xbar_u64(0x3ff00018u, 0x80000000ULL);       /* CPU_WIN3_BASE */
        ls2f_write_xbar_u64(0x3ff00058u, k_mmaps[t]);          /* CPU_WIN3_MMAP (port 0 = DDR) */
        ls2f_write_xbar_u64(0x3ff00038u, win_mask);            /* CPU_WIN3_MASK */

        /* Read back all 4 crossbar windows, verify exact WIN3 programming & full range. */
        struct ls2f_xbar_win rb[4];
        ls2f_read_all_xbar_wins(rb);
        if (rb[3].base == 0x80000000ULL && rb[3].mask == win_mask && rb[3].mmap == k_mmaps[t] &&
            ls2f_verify_highmem_windows(rb, 0x90000000ULL, highmem_mb) &&
            ls2f_probe_highmem_multipoint(0x90000000u, highmem_mb))
            return 2u;
    }

    /* Restore original WIN3 and verify all three registers (BASE/MASK/MMAP) on readback. */
    ls2f_write_xbar_u64(0x3ff00038u, 0ULL);
    ls2f_write_xbar_u64(0x3ff00018u, wins[3].base);
    ls2f_write_xbar_u64(0x3ff00058u, wins[3].mmap);
    ls2f_write_xbar_u64(0x3ff00038u, wins[3].mask);
    const uint64_t rb_base = ls2f_read_xbar_u64(0x3ff00018u);
    const uint64_t rb_mask = ls2f_read_xbar_u64(0x3ff00038u);
    const uint64_t rb_mmap = ls2f_read_xbar_u64(0x3ff00058u);
    if (rb_base != wins[3].base || rb_mask != wins[3].mask || rb_mmap != wins[3].mmap)
        return 3u;
    return 0u;
}

void pmon_native_sweep_data(void)
{
    for (uint32_t index = 0x80000000u; index < 0x80020000u; index += 32u) {
        __asm__ volatile("cache 3,0(%0)\n\tcache 3,1(%0)\n\tcache 3,2(%0)\n\tcache 3,3(%0)"
                         :: "r"(index) : "memory");
    }
    __asm__ volatile("sync" ::: "memory");
}

void pmon_native_sweep_instruction(void)
{
    for (uint32_t index = 0x80000000u; index < 0x80004000u; index += 32u)
        __asm__ volatile("cache 0,0(%0)" :: "r"(index) : "memory");
    __asm__ volatile("sync" ::: "memory");
}

static void sync_native_code(volatile uint32_t *address, bool two_words)
{
    const bool crosses_line = two_words && ((uintptr_t)address & 31u) == 28u;
    __asm__ volatile("cache 0x15,0(%0)\n\tcache 0x17,0(%0)" :: "r"(address) : "memory");
    if (crosses_line)
        __asm__ volatile("cache 0x15,4(%0)\n\tcache 0x17,4(%0)" :: "r"(address) : "memory");
    __asm__ volatile("sync\n\tcache 0x00,0(%0)" :: "r"(address) : "memory");
    if (crosses_line)
        __asm__ volatile("cache 0x00,4(%0)" :: "r"(address) : "memory");
    __asm__ volatile("sync" ::: "memory");
}

static void set_native_vector(uint32_t address, uint32_t first, uint32_t second)
{
    volatile uint32_t *vector = (volatile uint32_t *)(uintptr_t)address;
    vector[0] = first;
    vector[1] = second;
    sync_native_code(vector, true);
}

static inline uint32_t m0_extract_color(uint32_t color_or_va)
{
    return ((color_or_va >= 16u) ? (color_or_va >> 12) : color_or_va) & 3u;
}

static void __attribute__((section(".pde.text"))) m0_flush_l1_color(uint32_t color)
{
    const uint32_t start = 0x80000000u | ((color & 3u) << 12);
    for (uint32_t va = start; va < start + 4096u; va += 32u) {
        __asm__ volatile(
            "cache 1,0(%0)\n\tcache 1,1(%0)\n\tcache 1,2(%0)\n\tcache 1,3(%0)"
            :: "r"(va) : "memory");
    }
    __asm__ volatile("sync" ::: "memory");
}

/* R01/RR01: Fast KSEG0 burst zeroing for clean same-color pages (99% of MmZeroPageThread on
 * desktop idle, avoiding 50M+ cache ops & KSEG1 bus stalls); full 4-color flush + JTLB-verified
 * bitmap reclaim + KSEG1 zeroing whenever the page had cross-color or uncached state. */
static void __attribute__((section(".pde.text")))
m0_zero_page(uint32_t new_color, uint32_t old_color, uint32_t page_frame)
{
    const uint32_t physical = page_frame << 12;
    if (m3_cache_mode && page_frame < 0x10000u) {
        const uint32_t pfn_c  = page_frame & 3u;
        const uint32_t oc     = m0_extract_color(old_color);
        const uint32_t nc     = m0_extract_color(new_color);
        const uint32_t is_unc = (m3_pfn_uncached[page_frame >> 5] >> (page_frame & 31u)) & 1u;
        if (!is_unc && oc == pfn_c && nc == pfn_c && page_frame != 0x02ffu) {
            volatile uint32_t *const k0_dst = (volatile uint32_t *)(uintptr_t)(0x80000000u | physical);
            for (unsigned i = 0; i < 4096u / sizeof(*k0_dst); ++i)
                k0_dst[i] = 0;
            __asm__ volatile("sync" ::: "memory");
            return;
        }
        m0_flush_l1_color(oc);
        if (nc != oc)
            m0_flush_l1_color(nc);
        const uint32_t k0_base = 0x80000000u | physical;
        for (uint32_t va = k0_base; va < k0_base + 4096u; va += 32u)
            __asm__ volatile("cache 0x15,0(%0)\n\tcache 0x17,0(%0)" :: "r"(va) : "memory");
        __asm__ volatile("sync" ::: "memory");
        if (is_unc)
            m3_reclaim_pfn_if_unmapped(page_frame);
    }
    volatile uint32_t *const dst = (volatile uint32_t *)(uintptr_t)(0xa0000000u | physical);
    for (unsigned i = 0; i < 4096u / sizeof(*dst); ++i)
        dst[i] = 0;
    __asm__ volatile("sync" ::: "memory");
}

static void m0_hal_display_string(const char *text)
{
    if (!text) return;
    uint32_t size = 0, written;
    while (size < 4096 && text[size]) ++size;
    (void)pmon_console_write(1, text, size, &written);
}

static void m0_hex(const char *prefix, uint32_t v)
{
    static const char hex[] = "0123456789ABCDEF";
    char buf[10];
    m0_hal_display_string(prefix);
    for (int i = 0; i < 8; ++i)
        buf[i] = hex[(v >> (28 - i * 4)) & 15u];
    buf[8] = ' ';
    buf[9] = 0;
    m0_hal_display_string(buf);
}

static int m0_fail(const char *tag, uint32_t a, uint32_t b)
{
    m0_hal_display_string("\r\nNT8089B FAIL ");
    m0_hal_display_string(tag);
    m0_hex(" A=", a);
    m0_hex("B=", b);
    m0_hal_display_string("\r\n");
    return 0;
}

static void m0_hal_return_to_firmware(uint32_t routine)
{
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    sr &= ~1u;
    __asm__ volatile("mtc0 %0,$12\n\tnop\n\tnop\n\tnop" :: "r"(sr) : "memory");

    /* HalHaltRoutine (0) or HalPowerDownRoutine (1): Yeeloong 8089B hardware power-off. */
    if (routine == 0u || routine == 1u) {
        /* yl2f89_shutdown: set Loongson-2F CPU GPIO0 low and configure as output. */
        *(volatile uint32_t *)(uintptr_t)0xbfe0011cu &= ~0x00000001u;
        __asm__ volatile("sync" ::: "memory");
        *(volatile uint32_t *)(uintptr_t)0xbfe00120u &= ~0x00000001u;
        __asm__ volatile("sync" ::: "memory");
    }

    /* HalRestartRoutine (2) or HalRebootRoutine (3): hardware reset. */
    if (routine == 2u || routine == 3u) {
        /* Lemote Yeeloong 8089B ENE KB3310B EC reset (REG_RESET = 0xF4EC). */
        *(volatile uint8_t *)(uintptr_t)0xbfd00381u = 0xf4u;
        *(volatile uint8_t *)(uintptr_t)0xbfd00382u = 0xecu;
        __asm__ volatile("sync" ::: "memory");
        *(volatile uint8_t *)(uintptr_t)0xbfd00383u = 0x01u;
        __asm__ volatile("sync" ::: "memory");
        /* QEMU fuloong2e fallback: i8042 reset pulse. */
        *(volatile uint8_t *)(uintptr_t)0xbfd00064u = 0xfeu;
        __asm__ volatile("sync" ::: "memory");
    }
    for (;;)
        __asm__ volatile("nop");
}

struct nt_unicode_string { uint16_t length; uint16_t max_length; const uint16_t *buffer; };
struct nt_object_attributes {
    uint32_t length; uint32_t root; const struct nt_unicode_string *name;
    uint32_t attributes; void *sd; void *sqos;
};
struct nt_io_status_block { int32_t status; uint32_t information; };

typedef int32_t (*zw_create_key_fn)(uint32_t *, uint32_t, const struct nt_object_attributes *,
                                    uint32_t, const struct nt_unicode_string *, uint32_t, uint32_t *);
typedef int32_t (*zw_set_value_key_fn)(uint32_t, const struct nt_unicode_string *, uint32_t,
                                       uint32_t, const void *, uint32_t);
typedef int32_t (*zw_create_file_fn)(uint32_t *, uint32_t, const struct nt_object_attributes *,
                                     struct nt_io_status_block *, void *, uint32_t, uint32_t,
                                     uint32_t, uint32_t, void *, uint32_t);
typedef int32_t (*zw_write_file_fn)(uint32_t, uint32_t, void *, void *, struct nt_io_status_block *,
                                    const void *, uint32_t, void *, void *);
typedef int32_t (*zw_close_fn)(uint32_t);
typedef int32_t (*zw_load_driver_fn)(const struct nt_unicode_string *);

static void init_ustr(struct nt_unicode_string *u, const uint16_t *s, uint16_t chars)
{
    u->length = (uint16_t)(chars * 2u);
    u->max_length = (uint16_t)((chars + 1u) * 2u);
    u->buffer = s;
}

void r14_ensure_sm712_display(void)
{
    static uint32_t ran;
    if (ran) return;
    ran = 1u;

    const uint32_t b = r14_nt_base;
    const zw_create_key_fn ZwCreateKey = (zw_create_key_fn)(uintptr_t)(b + 0x82b88u);
    const zw_set_value_key_fn ZwSetValueKey = (zw_set_value_key_fn)(uintptr_t)(b + 0x7a578u);
    const zw_create_file_fn ZwCreateFile = (zw_create_file_fn)(uintptr_t)(b + 0x82b90u);
    const zw_write_file_fn ZwWriteFile = (zw_write_file_fn)(uintptr_t)(b + 0x7a548u);
    const zw_close_fn ZwClose = (zw_close_fn)(uintptr_t)(b + 0x82bc8u);
    const zw_load_driver_fn ZwLoadDriver = (zw_load_driver_fn)(uintptr_t)(b + 0x7e9c8u);

    static const uint16_t w_fb_path[] = u"\\SystemRoot\\System32\\framebuf.dll";
    static const uint16_t w_svc_path[] = u"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\sm712";
    static const uint16_t w_dev0[] = u"Device0";
    static const uint16_t w_type[] = u"Type";
    static const uint16_t w_start[] = u"Start";
    static const uint16_t w_err[] = u"ErrorControl";
    static const uint16_t w_group[] = u"Group";
    static const uint16_t w_video[] = u"Video";
    static const uint16_t w_vgac[] = u"VgaCompatible";
    static const uint16_t w_idd[] = u"InstalledDisplayDrivers";
    static const uint16_t w_fb_multi[] = { 'f','r','a','m','e','b','u','f',0,0 };

    struct nt_unicode_string u;
    init_ustr(&u, w_fb_path, (uint16_t)(sizeof(w_fb_path) / 2u - 1u));
    struct nt_object_attributes oa = { sizeof(oa), 0, &u, 0x40u, 0, 0 };
    struct nt_io_status_block iosb = { 0, 0 };
    uint32_t fh = 0;
    if (ZwCreateFile(&fh, 0x40100000u, &oa, &iosb, 0, 0x80u, 1u, 2u, 0x60u, 0, 0) >= 0) {
        (void)ZwWriteFile(fh, 0, 0, 0, &iosb, r14_framebuf_dll, sizeof(r14_framebuf_dll), 0, 0);
        (void)ZwClose(fh);
    }

    struct nt_unicode_string u_svc;
    init_ustr(&u_svc, w_svc_path, (uint16_t)(sizeof(w_svc_path) / 2u - 1u));
    struct nt_object_attributes oa_svc = { sizeof(oa_svc), 0, &u_svc, 0x40u, 0, 0 };
    uint32_t kh = 0, disp = 0;
    if (ZwCreateKey(&kh, 0x000f003fu, &oa_svc, 0, 0, 0, &disp) >= 0) {
        uint32_t one = 1u, zero = 0u;
        struct nt_unicode_string vn;
        init_ustr(&vn, w_type, 4); (void)ZwSetValueKey(kh, &vn, 0, 4u, &one, 4u);
        init_ustr(&vn, w_start, 5); (void)ZwSetValueKey(kh, &vn, 0, 4u, &one, 4u);
        init_ustr(&vn, w_err, 12); (void)ZwSetValueKey(kh, &vn, 0, 4u, &zero, 4u);
        init_ustr(&vn, w_group, 5); (void)ZwSetValueKey(kh, &vn, 0, 1u, w_video, sizeof(w_video));

        struct nt_unicode_string u_d0;
        init_ustr(&u_d0, w_dev0, 7);
        struct nt_object_attributes oa_d0 = { sizeof(oa_d0), kh, &u_d0, 0x40u, 0, 0 };
        uint32_t d0h = 0;
        if (ZwCreateKey(&d0h, 0x000f003fu, &oa_d0, 0, 0, 0, &disp) >= 0) {
            init_ustr(&vn, w_vgac, 13); (void)ZwSetValueKey(d0h, &vn, 0, 4u, &zero, 4u);
            init_ustr(&vn, w_idd, 23); (void)ZwSetValueKey(d0h, &vn, 0, 7u, w_fb_multi, sizeof(w_fb_multi));
            (void)ZwClose(d0h);
        }
        (void)ZwClose(kh);
    }

    (void)ZwLoadDriver(&u_svc);
}

static uint32_t emit_tlb_trampoline(unsigned slot, uint32_t op_word, uint32_t resume_va)
{
    volatile uint32_t *t = m0_tlb_trampolines[slot];
    const uint32_t slot_addr = (uint32_t)(uintptr_t)&m3_tlb_resume;
    const uint32_t slot_hi = (slot_addr + 0x8000u) >> 16;
    const uint32_t slot_lo = slot_addr & 0xffffu;
    const uint32_t target = (op_word == 0x42000006u)
        ? (uint32_t)(uintptr_t)m3_tlb_wr_common
        : (uint32_t)(uintptr_t)m3_tlb_wi_common;
    t[0] = 0x3c1a0000u | (slot_hi & 0xffffu);               /* lui  $k0, %hi(m3_tlb_resume) */
    t[1] = 0x3c1b0000u | ((resume_va >> 16) & 0xffffu);     /* lui  $k1, (resume_va >> 16) */
    t[2] = 0x377b0000u | (resume_va & 0xffffu);             /* ori  $k1, $k1, (resume_va & 0xffff) */
    t[3] = 0xaf5b0000u | slot_lo;                           /* sw   $k1, %lo(m3_tlb_resume)($k0) */
    t[4] = 0x08000000u | ((target >> 2) & 0x03ffffffu);     /* j    m3_tlb_wi_common / wr_common */
    t[5] = PMON_SAFE_NOP;
    for (uint32_t a = (uintptr_t)t; a < (uintptr_t)(t + 6); a += 32u)
        __asm__ volatile("cache 0x15,0(%0)\n\tcache 0x17,0(%0)\n\tsync\n\tcache 0x00,0(%0)" :: "r"(a) : "memory");
    __asm__ volatile("sync" ::: "memory");
    return (uint32_t)(uintptr_t)t;
}

static __attribute__((noipa)) uint32_t pmon_native_tlb_high_index(void)
{
    uint32_t wired;
    __asm__ volatile("mfc0 %0,$6\n\tnop" : "=r"(wired));
    uint32_t highest = 0;
    for (unsigned attempt = 0; attempt < 128; ++attempt) {
        uint32_t random;
        __asm__ volatile("mtc0 %1,$6\n\tnop\n\tnop\n\tmfc0 %0,$1"
                         : "=r"(random) : "r"(wired) : "memory");
        random &= 63u;
        if (random > highest) highest = random;
        if (highest >= 48u) break;
    }
    return highest;
}

int pmon_native_choose_hal_refill(void)
{
    if (peek_word(0x8000020cu) != 0x401b8800u)
        return m0_fail("H20C", peek_word(0x8000020cu), 0x401b8800u);

    const bool is_up = (m0_boot_mode == 1u);
    const struct {
        uint32_t address;
        void (*target)(void);
        uint32_t first, second;
    } refills[10] = {
        {is_up ? 0x80000024u : 0x80000034u,
         is_up ? m3_tlb_refill_80000024 : pmon_native_tlb_refill_80000034, 0x42000006u, 0},
        {0x800001c8u, is_up ? m3_tlb_refill_800001c8 : pmon_native_tlb_refill_800001c8, 0x42000006u, 0},
        {is_up ? 0x8000000cu : 0x8000001cu,
         is_up ? r14_refill_save_pte : pmon_native_refill_save_pte, 0x409ae000u, 0x8f5b0000u},
        {0x800001f0u, pmon_native_refill_load_pte, 0x401ae000u, 0x001bdd82u},
        {is_up ? 0x8000002cu : 0x8000003cu,
         is_up ? r14_refill_clear_fast : pmon_native_refill_clear_fast, 0, 0x4080e000u},
        {0x800001d0u, pmon_native_refill_clear_nested, 0, 0x4080e000u},
        {0x80000180u, pmon_native_general_vector, 0x401a6800u, 0x409b8800u},
        {0x80000204u, pmon_native_general_restore_k1, 0x101a0002u, 0},
        {0x80000210u, pmon_native_refill_clear_general, 0x401a7000u, 0x4080e000u},
        {0x80000234u, pmon_native_general_cause, 0x400f6800u, 0x40986000u},
    };
    for (unsigned i = 0; i < 10u; ++i) {
        const volatile uint32_t *site = (const volatile uint32_t *)(uintptr_t)refills[i].address;
        if (site[0] != refills[i].first || site[1] != refills[i].second)
            return m0_fail("HREF", refills[i].address, site[0]);
    }
    for (unsigned i = 0; i < 10u; ++i) {
        set_native_vector(refills[i].address,
                          0x08000000u | (((uintptr_t)refills[i].target >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
    }
    return 1;
}

/* B01: Verify HAL.DLL PE header + 100% of all 26 patch RVAs read-only BEFORE any write. */
static int __attribute__((section(".pde.text"))) verify_common_hal(uint32_t hal_base)
{
    if (*(const volatile uint16_t *)(uintptr_t)hal_base != 0x5a4du)
        return m0_fail("HLMZ", hal_base, *(const volatile uint16_t *)(uintptr_t)hal_base);
    const uint32_t pe_off = peek_word(hal_base + 0x3cu);
    if (pe_off < 0x40u || pe_off > 0x200u || (pe_off & 3u))
        return m0_fail("HLPO", pe_off, hal_base);
    const uint32_t *pe = (const uint32_t *)(uintptr_t)(hal_base + pe_off);
    if (pe[0] != 0x00004550u || (pe[1] & 0xffffu) != 0x0166u || pe[2] != 0x00000000u ||
        pe[10] != 0x000002c4u || pe[20] < 0x2e00u || pe[20] > 0x4000u || pe[22] != 0x00007e00u)
        return m0_fail("HLPE", pe[22], pe[20]);

    static const struct { uint16_t rva; uint32_t w0, w1; } hal_sites[26] = {
        {0x02d4u, 0x04110027u, 0x00000000u},
        {0x02f8u, 0x240b0030u, 0xad0a0000u},
        {0x04a0u, 0x1000051eu, 0x00000000u},
        {0x0514u, 0x3c088000u, 0x3c098001u},
        {0x0538u, 0x3c088000u, 0x3c098001u},
        {0x055cu, 0x1000ffedu, 0x00000000u},
        {0x0564u, 0x1000fff4u, 0x00000000u},
        {0x056cu, 0x3c088000u, 0x3c098001u},
        {0x0590u, 0x1000ffe0u, 0x00000000u},
        {0x05a0u, 0x00064300u, 0x3c098000u},
        {0x0b14u, 0x8fa80010u, 0x8fa90014u},
        {0x0bfcu, 0x8fa80010u, 0x8fa90014u},
        {0x0c70u, 0x2484ffe0u, 0x10000374u},
        {0x0c7cu, 0x2484ffe0u, 0x10000371u},
        {0x0d40u, 0x03e00008u, 0x00000000u},
        {0x0d48u, 0x24080050u, 0xac880000u},
        {0x0d64u, 0x40086000u, 0x2409fffeu},
        {0x0d88u, 0x03e00008u, 0x00000000u},
        {0x1510u, 0x24030004u, 0x1483003bu},
        {0x16c8u, 0x24030004u, 0x10830003u},
        {0x18e0u, 0x03e00008u, 0x00001025u},
        {0x18e8u, 0x03e00008u, 0x00001025u},
        {0x1d60u, 0x10000023u, 0x341a000fu},
        {0x1d78u, 0x1000001du, 0x341a001cu},
        {0x1d80u, 0x1000001bu, 0x341a001du},
        {0x1d98u, 0x10000015u, 0x341a0026u},
    };
    for (unsigned i = 0; i < 26u; ++i) {
        const uint32_t addr = hal_base + hal_sites[i].rva;
        if (peek_word(addr) != hal_sites[i].w0 || peek_word(addr + 4u) != hal_sites[i].w1)
            return m0_fail("HALSIG", addr, peek_word(addr));
    }
    return 1;
}

static void __attribute__((section(".pde.text"))) hook_common_hal(uint32_t hal_base)
{
    const uint32_t sync_jump = 0x08000000u | (((uintptr_t)r14_sync_only >> 2) & 0x03ffffffu);
    set_native_vector(hal_base + 0x2d4u,
                      0x0c000000u | (((uintptr_t)pmon_clean_refill_install >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    if (m3_cache_mode) {
        set_native_vector(hal_base + 0x514u,
                          0x08000000u | (((uintptr_t)m3_hal_sweep_dcache >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x538u,
                          0x08000000u | (((uintptr_t)m3_hal_sweep_icache >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x55cu,
                          0x08000000u | (((uintptr_t)m3_hal_sweep_dcache >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x564u,
                          0x08000000u | (((uintptr_t)m3_hal_sweep_icache >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x56cu,
                          0x08000000u | (((uintptr_t)m3_hal_change_color_page >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x590u,
                          0x08000000u | (((uintptr_t)m3_hal_flush_io_buffers >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x1d60u,
                          0x08000000u | (((uintptr_t)m3_hal_flush_dcache_page >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x1d78u,
                          0x08000000u | (((uintptr_t)m3_hal_flush_dcache_page >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x1d80u,
                          0x08000000u | (((uintptr_t)m3_hal_sweep_icache >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
    } else {
        set_native_vector(hal_base + 0x514u, sync_jump, PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x56cu, sync_jump, PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x590u, sync_jump, PMON_SAFE_NOP);
    }
    set_native_vector(hal_base + 0x5a0u,
                      0x08000000u | (((uintptr_t)m0_zero_page >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xd40u,
                      0x08000000u | (((uintptr_t)pmon_text_acquire >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xd48u,
                      0x08000000u | (((uintptr_t)pmon_text_query >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0x1d98u,
                      0x08000000u | (((uintptr_t)pmon_text_set >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xd88u,
                      0x08000000u | (((uintptr_t)m0_hal_display_string >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    r17_hal_irq_resume = hal_base + 0x191cu;
    set_native_vector(hal_base + 0x4a0u,
                      0x08000000u | (((uintptr_t)r17_hal_clean_ip3 >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xd64u,
                      0x08000000u | (((uintptr_t)m0_hal_return_to_firmware >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    /* M2 HAL PCI config (R/W) + PCIBus address translation + Bonito PCI IRQ support. */
    set_native_vector(hal_base + 0x1510u,
                      0x08000000u | (((uintptr_t)m2_hal_get_bus_data >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0x16c8u,
                      0x08000000u | (((uintptr_t)m2_hal_get_bus_data_by_offset >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0x18e0u,
                      0x08000000u | (((uintptr_t)m2_hal_set_bus_data >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0x18e8u,
                      0x08000000u | (((uintptr_t)m2_hal_set_bus_data_by_offset >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xb14u,
                      0x08000000u | (((uintptr_t)m2_hal_translate_bus_address >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xbfcu,
                      0x08000000u | (((uintptr_t)m2_hal_get_interrupt_vector >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xc70u,
                      0x08000000u | (((uintptr_t)m2_hal_enable_irq >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xc7cu,
                      0x08000000u | (((uintptr_t)m2_hal_disable_irq >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
}

/* Mode 1: UP NTOSKRNL.EXE (Phase 2 GUI Setup & Installed Desktop). */
int __attribute__((section(".pde.text"))) m0_os_install(uint32_t block)
{
    /* Phase A: 100% read-only pre-flight checks BEFORE writing any patch word (B01). */
    uint32_t prid;
    __asm__ volatile("mfc0 %0,$15" : "=r"(prid));
    if (prid != 0x6303u) return m0_fail("PRID", prid, 0x6303u);

    if (!boot_ram_range(block, 0x40u)) return m0_fail("BLK", block, 0);
    uint32_t nt_node = peek_word(block);
    if (!boot_ram_range(nt_node, 0x20u)) return m0_fail("NTN", nt_node, 0);
    uint32_t hal_node = peek_word(nt_node);
    if (!boot_ram_range(hal_node, 0x20u)) return m0_fail("HLN", hal_node, 0);

    const uint32_t nt_base = peek_word(nt_node + 0x18u);
    const uint32_t hal_base = peek_word(hal_node + 0x18u);
    if (!boot_ram_range(nt_base, 0x280u) || !boot_ram_range(hal_base, 0x4000u))
        return m0_fail("BASE", nt_base, hal_base);

    if (*(const volatile uint16_t *)(uintptr_t)nt_base != 0x5a4du)
        return m0_fail("NTMZ", nt_base, *(const volatile uint16_t *)(uintptr_t)nt_base);
    const uint32_t pe_off = peek_word(nt_base + 0x3cu);
    if (pe_off < 0x40u || pe_off > 0x200u || (pe_off & 3u))
        return m0_fail("PEOFF", pe_off, nt_base);
    if (!boot_ram_range(nt_base + pe_off, 0x60u))
        return m0_fail("PERNG", nt_base, pe_off);
    const uint32_t *pe = (const uint32_t *)(uintptr_t)(nt_base + pe_off);
    if (pe[0] != 0x00004550u || (pe[1] & 0xffffu) != 0x0166u || pe[2] != 0x317668dau ||
        pe[10] != 0x86d68u || pe[20] != 0x103000u || pe[22] != 0x12228du)
        return m0_fail("PEHDR", pe[2], pe[20]);
    if (!boot_ram_range(nt_base, 0x103000u))
        return m0_fail("NTSPN", nt_base, 0x103000u);

    if (!verify_common_hal(hal_base))
        return 0;

    static const struct { uint32_t rva, op; } tlb_sites[] = {
        {0x95520u, 0x42000002u}, {0xa06e8u, 0x42000002u}, {0xa0720u, 0x42000002u},
        {0xa1418u, 0x42000002u}, {0xa1484u, 0x42000002u}, {0xafd8cu, 0x42000002u},
        {0xb24a4u, 0x42000002u}, {0xb3d74u, 0x42000002u}, {0xbe444u, 0x42000002u},
        {0xb3d88u, 0x42000006u},
    };
    for (unsigned i = 0; i < 10u; ++i) {
        if (peek_word(nt_base + tlb_sites[i].rva) != tlb_sites[i].op ||
            peek_word(nt_base + tlb_sites[i].rva + 4u) != 0u)
            return m0_fail("TLB", nt_base + tlb_sites[i].rva, peek_word(nt_base + tlb_sites[i].rva));
    }
    if (peek_word(nt_base + 0xc158cu) != 0x40083000u ||
        peek_word(nt_base + 0xc1590u) != 0x8f8b03f4u ||
        peek_word(nt_base + 0xc1594u) != 0x3c0c8000u ||
        peek_word(nt_base + 0xc1598u) != 0x3c012000u ||
        peek_word(nt_base + 0xf7210u) != 0x24080030u ||
        peek_word(nt_base + 0xf7214u) != 0xaf8803f4u ||
        peek_word(nt_base + 0xf7f38u) != 0x03e00008u ||
        peek_word(nt_base + 0xf7f3cu) != 0x27bd0050u ||
        peek_word(nt_base + 0x5e82cu) != 0x8faf008cu ||
        peek_word(nt_base + 0x5e830u) != 0x8fa5006cu ||
        peek_word(nt_base + 0xbd03cu) != 0x27bdfe20u ||
        peek_word(nt_base + 0xbd040u) != 0xafbf0024u)
        return m0_fail("NTSIG", nt_base, peek_word(nt_base + 0xf7f38u));

    static const struct { uint32_t rva, w0; } zw_sites[6] = {
        {0x82b88u, 0x24020018u}, {0x7a578u, 0x240200abu}, {0x82b90u, 0x24020016u},
        {0x7a548u, 0x240200c0u}, {0x82bc8u, 0x2402000eu}, {0x7e9c8u, 0x24020040u},
    };
    for (unsigned i = 0; i < 6u; ++i) {
        if (peek_word(nt_base + zw_sites[i].rva) != zw_sites[i].w0 ||
            peek_word(nt_base + zw_sites[i].rva + 4u) != 0x0000000cu)
            return m0_fail("ZWSIG", nt_base + zw_sites[i].rva, peek_word(nt_base + zw_sites[i].rva));
    }

    const uint32_t append_target = nt_base + 0x9c54cu;
    const uint32_t expected_jal = 0x0c000000u | ((append_target >> 2) & 0x03ffffffu);
    if (peek_word(nt_base + 0xf32b8u) != expected_jal ||
        peek_word(nt_base + 0xf32bcu) != 0x24840030u)
        return m0_fail("P1SIG", nt_base + 0xf32b8u, peek_word(nt_base + 0xf32b8u));

    static const uint32_t safe_nop_rvas[] = {
        0x076484u, 0x076488u, 0x07648cu, 0x0764a0u, 0x0764a4u, 0x076594u,
        0x08dec8u, 0x08deccu, 0x08ded0u, 0x08dee4u, 0x08dee8u, 0x08def0u, 0x08f130u,
        0x094b64u, 0x094b68u, 0x094b6cu, 0x094b80u, 0x094b84u, 0x094b8cu,
        0x099408u, 0x09940cu, 0x099410u, 0x099424u, 0x099428u, 0x0bcb40u,
        0x0f75f4u, 0x0f75f8u, 0x0f75fcu, 0x0f7618u, 0x0f761cu,
    };
    for (unsigned i = 0; i < sizeof(safe_nop_rvas) / sizeof(safe_nop_rvas[0]); ++i) {
        const uint32_t w = peek_word(nt_base + safe_nop_rvas[i]);
        if (w != 0u && w != PMON_SAFE_NOP)
            return m0_fail("NOPSIG", nt_base + safe_nop_rvas[i], w);
    }

    volatile uint32_t *ex_call = (volatile uint32_t *)(uintptr_t)(nt_base + 0xbb9ecu);
    const uint32_t ex_orig = 0x0c000000u | (((nt_base + 0xcc77cu) >> 2) & 0x03ffffffu);
    const uint32_t ex_repl = 0x0c000000u | (((uintptr_t)r14_nt_2f_dispatch >> 2) & 0x03ffffffu);
    if (ex_call[-1] != 0x03c03025u || ex_call[1] != 0xafa80010u ||
        (*ex_call != ex_orig && *ex_call != ex_repl))
        return m0_fail("EXCALL", *ex_call, ex_orig);

    /* Phase B: All pre-flight checks passed -> apply patches deterministically. */
    *ex_call = ex_repl;
    sync_native_code(ex_call, false);

    const uint32_t slots = pmon_native_tlb_high_index() >= 48u ? 64u : 48u;
    clean_tlb_slots = slots;
    if (slots == 64u) {
        volatile uint32_t *p1 = (volatile uint32_t *)(uintptr_t)(nt_base + 0xf7210u);
        volatile uint32_t *p2 = (volatile uint32_t *)(uintptr_t)(hal_base + 0x2f8u);
        *p1 = 0x24080040u; sync_native_code(p1, false);
        *p2 = 0x240b0040u; sync_native_code(p2, false);
    }

    for (unsigned i = 0; i < 10u; ++i) {
        const uint32_t site = nt_base + tlb_sites[i].rva;
        const uint32_t tramp = emit_tlb_trampoline(i, tlb_sites[i].op, site + 8u);
        set_native_vector(site, 0x08000000u | ((tramp >> 2) & 0x03ffffffu), PMON_SAFE_NOP);
    }
    set_native_vector(nt_base + 0xc158cu,
                      0x08000000u | (((uintptr_t)pmon_native_flush_random_tlb >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(nt_base + 0xc1594u,
                      0x08000000u | (((uintptr_t)pmon_native_flush_range_tlb >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);

    r14_nt_base = nt_base;
    r14_large_page_resume = nt_base + 0x5e834u;
    set_native_vector(nt_base + 0x5e82cu,
                      0x08000000u | (((uintptr_t)r14_clear_large_pages >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(nt_base + 0xf7f38u,
                      0x08000000u | (((uintptr_t)r14_clean_ip3 >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);

    for (unsigned i = 0; i < sizeof(safe_nop_rvas) / sizeof(safe_nop_rvas[0]); ++i) {
        volatile uint32_t *site = (volatile uint32_t *)(uintptr_t)(nt_base + safe_nop_rvas[i]);
        *site = PMON_SAFE_NOP;
        sync_native_code(site, false);
    }

    r14_rtl_append_unicode = append_target;
    volatile uint32_t *p1_call = (volatile uint32_t *)(uintptr_t)(nt_base + 0xf32b8u);
    *p1_call = 0x0c000000u | (((uintptr_t)r14_phase1_sm712_tramp >> 2) & 0x03ffffffu);
    sync_native_code(p1_call, false);

    hook_common_hal(hal_base);
    m0_diag_set_bases(nt_base, hal_base);
    m0_bugcheck_resume = nt_base + 0xbd044u;
    set_native_vector(nt_base + 0xbd03cu,
                      0x08000000u | (((uintptr_t)m0_bugcheck_tramp >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    return 1;
}

/* Mode 2: MP NTKRNLMP.EXE (Text Setup via SETUPLDR, proven R13 + EC reboot). */
int __attribute__((section(".pde.text"))) m0_setup_install(uint32_t block)
{
    /* Phase A: 100% read-only pre-flight checks BEFORE writing any patch word (B01). */
    uint32_t prid;
    __asm__ volatile("mfc0 %0,$15" : "=r"(prid));
    if (prid != 0x6303u) return m0_fail("SPRID", prid, 0x6303u);

    if (!boot_ram_range(block, 0x40u)) return m0_fail("SBLK", block, 0);
    const uint32_t nt_base = 0x80312000u;
    const uint32_t hal_base = 0x80418000u;
    if (!boot_ram_range(nt_base, 0x106000u) || !boot_ram_range(hal_base, 0x4000u))
        return m0_fail("SBASE", nt_base, hal_base);

    if (*(const volatile uint16_t *)(uintptr_t)nt_base != 0x5a4du)
        return m0_fail("SNTMZ", nt_base, *(const volatile uint16_t *)(uintptr_t)nt_base);
    const uint32_t pe_off = peek_word(nt_base + 0x3cu);
    if (pe_off < 0x40u || pe_off > 0x200u || (pe_off & 3u))
        return m0_fail("SPEO", pe_off, nt_base);
    const uint32_t *pe = (const uint32_t *)(uintptr_t)(nt_base + pe_off);
    if (pe[0] != 0x00004550u || (pe[1] & 0xffffu) != 0x0166u || pe[2] != 0x317668f0u ||
        pe[10] != 0x7ae58u || pe[20] != 0x106000u || pe[22] != 0x1231d2u)
        return m0_fail("SPEH", pe[2], pe[20]);

    if (!verify_common_hal(hal_base))
        return 0;

    static const struct { uint32_t va, op; } mp_tlb[] = {
        {0x803b53f8u, 0x42000002u}, {0x803c0c48u, 0x42000002u}, {0x803d322cu, 0x42000002u},
        {0x803d43ccu, 0x42000002u}, {0x803d4438u, 0x42000002u}, {0x803d5494u, 0x42000002u},
        {0x803b5430u, 0x42000002u}, {0x803bf228u, 0x42000002u}, {0x803c6ee0u, 0x42000002u},
        {0x803c6ef4u, 0x42000006u},
    };
    for (unsigned i = 0; i < 10u; ++i) {
        if (peek_word(mp_tlb[i].va) != mp_tlb[i].op || peek_word(mp_tlb[i].va + 4u) != 0u)
            return m0_fail("STLB", mp_tlb[i].va, peek_word(mp_tlb[i].va));
    }
    if (peek_word(0x803d0254u) != 0x40083000u || peek_word(0x803d025cu) != 0x3c0c8000u ||
        peek_word(0x8040baa0u) != 0x24080030u || peek_word(0x8040d1e8u) != 0x03e00008u ||
        peek_word(0x8040d1ecu) != 0x27bd0058u || peek_word(0x8036ed78u) != 0x8faf008cu ||
        peek_word(0x8036ed7cu) != 0x8fa5006cu || peek_word(0x8049a87cu) != 0x24840002u ||
        peek_word(0x8049a880u) != 0xac820000u)
        return m0_fail("SNTS", nt_base, peek_word(0x8049a87cu));

    static const uint32_t mp_safe_nops[] = {
        0x80388d64u, 0x80388d68u, 0x80388d6cu, 0x80388d80u, 0x80388d84u,
        0x80388e0cu, 0x804073c4u,
    };
    for (unsigned i = 0; i < sizeof(mp_safe_nops) / sizeof(mp_safe_nops[0]); ++i) {
        const uint32_t w = peek_word(mp_safe_nops[i]);
        if (w != 0u && w != PMON_SAFE_NOP)
            return m0_fail("SNOP", mp_safe_nops[i], w);
    }

    volatile uint32_t *ex_call = (volatile uint32_t *)(uintptr_t)0x803cf5acu;
    const uint32_t ex_orig = 0x0c000000u | ((0x803e03d8u >> 2) & 0x03ffffffu);
    const uint32_t ex_repl = 0x0c000000u | (((uintptr_t)m0_mp_2f_dispatch >> 2) & 0x03ffffffu);
    if (ex_call[-1] != 0x03c03025u || ex_call[1] != 0xafa80010u ||
        (*ex_call != ex_orig && *ex_call != ex_repl))
        return m0_fail("SEXC", *ex_call, ex_orig);

    /* Phase B: All pre-flight checks passed -> apply patches deterministically. */
    *ex_call = ex_repl;
    sync_native_code(ex_call, false);

    const uint32_t slots = pmon_native_tlb_high_index() >= 48u ? 64u : 48u;
    clean_tlb_slots = slots;
    if (slots == 64u) {
        volatile uint32_t *p1 = (volatile uint32_t *)(uintptr_t)0x8040baa0u;
        volatile uint32_t *p2 = (volatile uint32_t *)(uintptr_t)(hal_base + 0x2f8u);
        *p1 = 0x24080040u; sync_native_code(p1, false);
        *p2 = 0x240b0040u; sync_native_code(p2, false);
    }

    for (unsigned i = 0; i < 10u; ++i) {
        const uint32_t tramp = emit_tlb_trampoline(i, mp_tlb[i].op, mp_tlb[i].va + 8u);
        set_native_vector(mp_tlb[i].va, 0x08000000u | ((tramp >> 2) & 0x03ffffffu), PMON_SAFE_NOP);
    }
    set_native_vector(0x803d0254u,
                      0x08000000u | (((uintptr_t)pmon_native_flush_random_tlb >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(0x803d025cu,
                      0x08000000u | (((uintptr_t)pmon_native_flush_range_tlb >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(0x8040d1e8u,
                      0x08000000u | (((uintptr_t)pmon_clean_ip3 >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);

    r14_large_page_resume = 0x8036ed80u;
    set_native_vector(0x8036ed78u,
                      0x08000000u | (((uintptr_t)r14_clear_large_pages >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    /* Fix missing break in Microsoft's Chinese SPDDLANG.SYS 16-bpp switch. */
    set_native_vector(0x8049a87cu, 0x10000002u, 0x24840002u);

    for (unsigned i = 0; i < sizeof(mp_safe_nops) / sizeof(mp_safe_nops[0]); ++i) {
        volatile uint32_t *site = (volatile uint32_t *)(uintptr_t)mp_safe_nops[i];
        *site = PMON_SAFE_NOP;
        sync_native_code(site, false);
    }

    hook_common_hal(hal_base);
    m0_diag_set_bases(nt_base, hal_base);
    return 1;
}

int pmon_native_check_source(struct arc_fat_file_system *files)
{
    (void)files;
    return 0;
}

int32_t pmon_native_sector_read(void *context, uint32_t lba, uint8_t *sector)
{
    return arc_qemu_ide_read(context, lba, sector);
}

int pmon_native_status_at_load(uint32_t start, uint32_t end, uint32_t entry, uint32_t pages)
{
    (void)pages;
    if (m0_boot_mode == 1u) {
        volatile uint32_t *call = (volatile uint32_t *)(uintptr_t)0x80600bbcu;
        if (entry != 0x806001a0u || call[0] != 0x0320f809u || call[1] != 0u)
            return 0x16;
        call[0] = 0x0c000000u | (((uintptr_t)m0_os_kernel_handoff >> 2) & 0x03ffffffu);
        call[1] = PMON_SAFE_NOP;
    } else {
        volatile uint32_t *call = (volatile uint32_t *)(uintptr_t)0x806013c8u;
        if (entry != 0x80600420u || call[0] != 0x01c0f809u || call[1] != 0u)
            return 0x16;
        call[0] = 0x0c000000u | (((uintptr_t)m0_setup_kernel_handoff >> 2) & 0x03ffffffu);
        call[1] = PMON_SAFE_NOP;
    }
    for (uint32_t at = start; at < end; at += 32u)
        __asm__ volatile("cache 0x15,0(%0)" :: "r"(at) : "memory");
    __asm__ volatile("sync" ::: "memory");
    pmon_native_sweep_instruction();
    return 0;
}

static bool read_pmon_ram(void *context, uint32_t address, uint8_t *bytes, size_t length)
{
    (void)context;
    const volatile uint8_t *source = (const volatile uint8_t *)(uintptr_t)address;
    for (size_t i = 0; i < length; ++i)
        bytes[i] = source[i];
    return true;
}

void pmon_native_main(uint32_t envp, uint32_t firmware)
{
    static struct pmon_strings environment;
    static const struct pmon_memory memory = {0x0ff00000u, 0x10000000u, read_pmon_ram, 0};
    if (pmon_read_envp(&memory, envp, &environment) != PMON_OK)
        return;
    const int32_t memsize = pmon_environment_number(&environment, "memsize");
    if (memsize != 256)
        return;
    int32_t highmem = pmon_environment_number(&environment, "highmemsize");
    if (highmem < 0 || highmem > 3840)
        highmem = 0;
    uint32_t viewport;
    if (pmon_console_open(firmware, &viewport))
        return;
    m2_init_cs5536_usb_cache();
    /* P1-01 + Loongson-2F §2.1.6 Crossbar Hardening: On PRId=0x6303 + CS5536 boards, verify
     * both low 256 MiB and high RAM DDR disjointness, strictly gate CPU_WIN3 takeover, read back
     * all 4 crossbar windows, and confirm simultaneous 3-point probe before publishing. */
    uint32_t hm_mb = 0u;
    uint32_t hm_base = 0u;
    uint32_t xbar_rc = 0u;
    if (highmem >= 3 && highmem <= 1792) {
        uint32_t prid = 0u;
        __asm__ volatile("mfc0 %0,$15" : "=r"(prid));
        const bool cs5536_ok = (M0_DIAG->cs5536_valid[0] != 0u || M0_DIAG->cs5536_valid[1] != 0u);
        if (prid == 0x6303u && cs5536_ok) {
            xbar_rc = ls2f_ensure_highmem_window((uint32_t)memsize, (uint32_t)highmem);
            if (xbar_rc == 1u || xbar_rc == 2u) {
                hm_mb   = (uint32_t)highmem;
                hm_base = 0x90000000u;
            }
        }
    }
    M0_DIAG->highmem_magic   = M0_HIGHMEM_MAGIC;
    M0_DIAG->highmem_ver     = M0_HIGHMEM_VER;
    M0_DIAG->highmem_size    = M0_HIGHMEM_SIZE;
    M0_DIAG->memsize_mb      = (uint32_t)memsize;
    M0_DIAG->highmem_mb      = hm_mb;
    M0_DIAG->highmem_base_lo = hm_base;
    M0_DIAG->highmem_base_hi = 0u;
    M0_DIAG->highmem_csum    = m0_highmem_checksum(M0_HIGHMEM_MAGIC, M0_HIGHMEM_VER, M0_HIGHMEM_SIZE,
                                                   (uint32_t)memsize, hm_mb, hm_base, 0u);
    if (xbar_rc == 3u)
        return; /* WIN3 rollback readback mismatch: abort boot safely */
    (void)arc_qemu_main();
}
