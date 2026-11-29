/* M0 Unified Bootloader entry/vector assembly (NT8089B.ELF).
 * Supports BOTH Mode 1 (OSLOADER -> UP NTOSKRNL.EXE) and Mode 2 (SETUPLDR -> MP NTKRNLMP.EXE).
 */
#define pmon_clean_install m0_os_install
#include "pmon-uncached-r9-entry.S"
#undef pmon_clean_install

    .section .text,"ax",@progbits
    .set mips3
    .set noreorder

    /* UP NTOSKRNL.EXE UTLB refill vector (-0x10 shorter than MP). */
    .globl r14_refill_save_pte
r14_refill_save_pte:
    lui     $k1,%hi(clean_native_refill_pte)
    sw      $k0,%lo(clean_native_refill_pte)($k1)
    mfc0    $k0,$13
    sw      $k0,%lo(clean_native_refill_outer_cause)($k1)
    sync
    lw      $k0,%lo(clean_native_refill_pte)($k1)
    mfc0    $k1,$8
    lw      $k1,0($k0)
    j       0x80000014
    nop

    write_tlb_and_flush_itlb r14_tlb_refill_80000024, tlbwr, 0x8000002c
    clear_refill_pte r14_refill_clear_fast, 0x80000034

    .globl r14_sync_only
r14_sync_only:
    sync
    jr      $ra
    nop

    /* =========================================================================
     * M3: Loongson-2F Color-Aware TLB Normalization & 4-Way L1/L2 Cache Support
     *   - R15: Enforces PA < 256 MiB (and != M0_DIAG 0x002ff) BEFORE color/CCA checks
     *   - R01/RR02: Per-PFN coherency bitmap (m3_pfn_uncached) + 64-slot JTLB shootdown
     *               for BOTH cross-color CCA=3 AND explicit non-cached (CCA!=3) RAM PTEs
     * ========================================================================= */
    .macro m3_norm_elo reg, even_odd
    dmfc0   $k0, $\reg
    dsll32  $k0, $k0, 2             /* Clear EntryLo[63:30] (Loongson-2F PA[36] quirk) */
    dsrl32  $k0, $k0, 2
    andi    $k1, $k0, 0x02          /* Check V=1 (0x02); ignore invalid PTEs */
    beqz    $k1, 9f
    nop
    /* R15: Mandatory physical RAM bounds check BEFORE any CCA/color/mode branch!
     * (EntryLo >> 22) != 0 iff PFN >= 0x10000 (PA >= 256 MiB = MMIO/PCI/VRAM). */
    srl     $k1, $k0, 22
    bnez    $k1, 8f                 /* PA >= 256 MiB: force CCA=2, never touch bitmap/cache! */
    nop
    srl     $k1, $k0, 6             /* PFN (0..0xffff) */
    xori    $k1, $k1, 0x02ff
    beqz    $k1, 8f                 /* Resident M0_DIAG page (0x002ff000): always CCA=2 */
    nop
    lui     $k1, %hi(m3_cache_mode)
    lw      $k1, %lo(m3_cache_mode)($k1)
    beqz    $k1, 8f                 /* Mode 0 (Safe Uncached): force CCA=2, no flush */
    nop
    addiu   $k1, $k1, -2
    bnez    $k1, 74f                /* Mode 1 (M3.1 KSEG0 Only): flush KSEG0 alias + force CCA=2 */
    nop
    /* RR02: Valid RAM PFN in Mode 2. If requested CCA != 3 (e.g. explicit CCA=2 via
     * MmMapIoSpace(..., FALSE)), promote PFN in m3_pfn_uncached & shoot down JTLB once! */
    andi    $k1, $k0, 0x38
    xori    $k1, $k1, 0x18
    bnez    $k1, 71f
    nop
    /* Mode 2 (M3.2 Color-Aware, requested CCA==3): compare VA[13:12] vs PA[13:12] */
    dmfc0   $k1, $10                /* EntryHi */
    srl     $k1, $k1, 12
    andi    $k1, $k1, 2             /* VA[13] << 1 */
.if \even_odd
    ori     $k1, $k1, 1             /* EntryLo1 (odd page): VA[12] = 1 */
.endif
    srl     $k0, $k0, 6             /* PFN = PA[27:12] */
    andi    $k0, $k0, 3             /* PA[13:12] */
    bne     $k0, $k1, 7f            /* Mismatched color -> promote PFN to uncached + downgrade */
    nop
    /* Same color: verify PFN has not been promoted to uncached in m3_pfn_uncached */
    dmfc0   $k0, $\reg
    dsll32  $k0, $k0, 2
    dsrl32  $k0, $k0, 2
    srl     $k0, $k0, 6             /* PFN (0..0xffff) */
    srl     $k1, $k0, 5             /* word idx = PFN >> 5 */
    sll     $k1, $k1, 2
    lui     $k0, %hi(m3_pfn_uncached)
    addu    $k1, $k1, $k0
    lw      $k1, %lo(m3_pfn_uncached)($k1)
    dmfc0   $k0, $\reg
    srl     $k0, $k0, 6             /* shift = PFN & 31 */
    srlv    $k1, $k1, $k0
    andi    $k1, $k1, 1
    beqz    $k1, 6f                 /* Clean same-color PFN -> preserve CCA=3 (L1+L2 WB Cached!) */
    nop
    b       74f                     /* Previously promoted PFN -> flush KSEG0 + force CCA=2 */
    nop
71:
    /* Explicit non-cached RAM PTE: promote on 0->1 and flush KSEG0 once; skip 128-line flush if already promoted */
    lui     $k0, %hi(m3_save_ra)
    sw      $ra, %lo(m3_save_ra)($k0)
    dmfc0   $k0, $\reg
    dsll32  $k0, $k0, 2
    dsrl32  $k0, $k0, 2
    jal     m3_promote_pfn_uncached
    srl     $k0, $k0, 6             /* $k0 = target PFN; returns $k0 = 1 on 0->1, 0 if already set */
    lui     $k1, %hi(m3_save_ra)
    lw      $ra, %lo(m3_save_ra)($k1)
    beqz    $k0, 8f
    nop
    b       74f
    nop
7:
    /* Cross-color CCA=3 RAM PTE in Mode 2: promote PFN in m3_pfn_uncached + flush KSEG0 */
    lui     $k0, %hi(m3_save_ra)
    sw      $ra, %lo(m3_save_ra)($k0)
    dmfc0   $k0, $\reg
    dsll32  $k0, $k0, 2
    dsrl32  $k0, $k0, 2
    jal     m3_promote_pfn_uncached
    srl     $k0, $k0, 6             /* $k0 = target PFN */
    lui     $k0, %hi(m3_save_ra)
    lw      $ra, %lo(m3_save_ra)($k0)
74:
    /* Flush KSEG0 alias (L1-D 0x15 + L2 0x17) and force CCA=2 */
    lui     $k0, %hi(m3_diff_color_cnt)
    lw      $k1, %lo(m3_diff_color_cnt)($k0)
    addiu   $k1, $k1, 1
    sw      $k1, %lo(m3_diff_color_cnt)($k0)
    dmfc0   $k0, $\reg
    dsll32  $k0, $k0, 2
    dsrl32  $k0, $k0, 2
    srl     $k1, $k0, 6             /* PFN (< 0x10000) */
    sll     $k1, $k1, 12            /* PA */
    lui     $k0, 0x8000
    or      $k1, $k1, $k0           /* KSEG0 page base (4 KiB aligned) */
5:
    cache   0x15, 0($k1)            /* Hit Writeback Inv L1 D */
    cache   0x17, 0($k1)            /* Hit Writeback Inv L2 */
    addiu   $k1, $k1, 32
    andi    $k0, $k1, 0xfff
    bnez    $k0, 5b
    nop
    sync
8:
    dmfc0   $k0, $\reg
    dsll32  $k0, $k0, 2
    dsrl32  $k0, $k0, 2
    ori     $k0, $k0, 0x38
    xori    $k0, $k0, 0x28          /* Force EntryLo CCA[5:3] = 010b (CCA=2 Uncached) */
    b       9f
    nop
6:
    lui     $k0, %hi(m3_same_color_cnt)
    lw      $k1, %lo(m3_same_color_cnt)($k0)
    addiu   $k1, $k1, 1
    sw      $k1, %lo(m3_same_color_cnt)($k0)
    dmfc0   $k0, $\reg
    dsll32  $k0, $k0, 2
    dsrl32  $k0, $k0, 2
9:
    dmtc0   $k0, $\reg
    .endm

    /* Color-aware UTLB refill & dynamic TLB handlers live in .pde.text (KSEG0). */
    .pushsection .pde.text,"ax",@progbits

    /* R01 helper: $k0 = PFN (< 0x10000).
     * Marks PFN uncached in m3_pfn_uncached. On 0->1 transition, flushes all 4 ways of
     * PA[13:12] in L1 D-cache/I-cache and downgrades any live CCA=3 JTLB entry (and pending
     * sibling EntryLo0) for this PFN to CCA=2 while preserving full 64-bit GPRs & CP0 state. */
    .globl m3_promote_pfn_uncached
m3_promote_pfn_uncached:
    lui     $k1, %hi(m3_shootdown_save)
    addiu   $k1, $k1, %lo(m3_shootdown_save)
    sd      $t0, 0($k1)
    sd      $t1, 8($k1)
    sd      $t2, 16($k1)
    sd      $t3, 24($k1)
    mfc0    $t0, $12
    sw      $t0, 64($k1)
    li      $t1, -2
    and     $t1, $t0, $t1
    mtc0    $t1, $12
    nop
    nop
    srl     $t0, $k0, 5
    sll     $t0, $t0, 2
    lui     $t1, %hi(m3_pfn_uncached)
    addiu   $t1, $t1, %lo(m3_pfn_uncached)
    addu    $t0, $t0, $t1
    lw      $t2, 0($t0)
    li      $t3, 1
    sllv    $t3, $t3, $k0
    and     $t1, $t2, $t3
    bnez    $t1, .Lm3_shoot_fast_exit
    nop
    /* 0 -> 1 transition: mark PFN uncached in bitmap */
    or      $t2, $t2, $t3
    sw      $t2, 0($t0)
    sd      $t4, 32($k1)
    sd      $t5, 40($k1)
    sd      $t6, 48($k1)
    sd      $t7, 56($k1)
    /* Flush all 4 colors (16 KiB per way) in L1 D-cache (cache 1) + L1 I-cache (cache 0) */
    lui     $t0, 0x8000
    lui     $t1, 0x8000
    ori     $t1, $t1, 0x4000
1:
    cache   1, 0($t0)
    cache   1, 1($t0)
    cache   1, 2($t0)
    cache   1, 3($t0)
    cache   0, 0($t0)
    cache   0, 1($t0)
    cache   0, 2($t0)
    cache   0, 3($t0)
    addiu   $t0, $t0, 32
    bne     $t0, $t1, 1b
    nop
    sync
    /* Save caller CP0 TLB registers */
    mfc0    $t0, $0
    sw      $t0, 68($k1)
    mfc0    $t0, $5
    sw      $t0, 72($k1)
    dmfc0   $t0, $10
    sd      $t0, 80($k1)
    dmfc0   $t0, $2
    dsll32  $t1, $t0, 2
    dsrl32  $t1, $t1, 2
    andi    $t2, $t1, 0x3a
    xori    $t2, $t2, 0x1a
    bnez    $t2, 2f
    nop
    srl     $t2, $t1, 6
    bne     $t2, $k0, 2f
    nop
    ori     $t0, $t1, 8
    xori    $t0, $t0, 8             /* Downgrade sibling EntryLo0 if it maps the same PFN */
2:
    sd      $t0, 88($k1)
    dmfc0   $t0, $3
    sd      $t0, 96($k1)
    /* Scan all JTLB entries and downgrade any live CCA=3 alias for $k0 */
    lui     $t5, %hi(clean_tlb_slots)
    lw      $t5, %lo(clean_tlb_slots)($t5)
    move    $t4, $zero
3:
    sltu    $t6, $t4, $t5
    beqz    $t6, 7f
    nop
    mtc0    $t4, $0
    nop
    nop
    tlbr
    nop
    nop
    move    $t7, $zero
    dmfc0   $t0, $2
    dsll32  $t0, $t0, 2
    dsrl32  $t0, $t0, 2
    andi    $t1, $t0, 0x3a
    xori    $t1, $t1, 0x1a
    bnez    $t1, 4f
    nop
    srl     $t1, $t0, 6
    bne     $t1, $k0, 4f
    nop
    ori     $t0, $t0, 8
    xori    $t0, $t0, 8
    dmtc0   $t0, $2
    li      $t7, 1
4:
    dmfc0   $t0, $3
    dsll32  $t0, $t0, 2
    dsrl32  $t0, $t0, 2
    andi    $t1, $t0, 0x3a
    xori    $t1, $t1, 0x1a
    bnez    $t1, 5f
    nop
    srl     $t1, $t0, 6
    bne     $t1, $k0, 5f
    nop
    ori     $t0, $t0, 8
    xori    $t0, $t0, 8
    dmtc0   $t0, $3
    li      $t7, 1
5:
    beqz    $t7, 6f
    nop
    nop
    tlbwi
    nop
    nop
6:
    b       3b
    addiu   $t4, $t4, 1
7:
    li      $t0, 4
    mtc0    $t0, $22
    lw      $t0, 68($k1)
    mtc0    $t0, $0
    lw      $t0, 72($k1)
    mtc0    $t0, $5
    ld      $t0, 80($k1)
    dmtc0   $t0, $10
    ld      $t0, 88($k1)
    dmtc0   $t0, $2
    ld      $t0, 96($k1)
    dmtc0   $t0, $3
    sync
    ld      $t4, 32($k1)
    ld      $t5, 40($k1)
    ld      $t6, 48($k1)
    ld      $t7, 56($k1)
    b       .Lm3_shoot_restore
    li      $k0, 1
.Lm3_shoot_fast_exit:
    move    $k0, $zero
.Lm3_shoot_restore:
    lw      $t0, 64($k1)
    mtc0    $t0, $12
    nop
    ld      $t0, 0($k1)
    ld      $t1, 8($k1)
    ld      $t2, 16($k1)
    ld      $t3, 24($k1)
    jr      $ra
    nop

    /* Color-aware UTLB refill sites (UP 0x80000024, MP 0x80000034, nested 0x800001c8). */
    .globl m3_tlb_refill_80000024
m3_tlb_refill_80000024:
    m3_norm_elo 2, 0
    m3_norm_elo 3, 1
    tlbwr
    li      $k0, 4                  /* CP0 Diagnostic.DiagI */
    mtc0    $k0, $22
    j       0x8000002c
    nop

    .globl m3_tlb_refill_800001c8
m3_tlb_refill_800001c8:
    m3_norm_elo 2, 0
    m3_norm_elo 3, 1
    tlbwr
    li      $k0, 4                  /* CP0 Diagnostic.DiagI */
    mtc0    $k0, $22
    j       0x800001d0
    nop

    /* Shared color-aware handlers for dynamic NTOSKRNL tlbwi/tlbwr trampolines.
     * Mask CP0 Status.IE across handler and restore in `jr $k0` delay slot so no interrupt
     * can ever clobber $k0 / m3_tlb_resume if a caller enters with IE=1. */
    .globl m3_tlb_wi_common
m3_tlb_wi_common:
    mfc0    $k1, $12
    li      $k0, -2
    and     $k0, $k1, $k0
    mtc0    $k0, $12
    nop
    nop
    lui     $k0, %hi(m3_tlb_saved_sr)
    sw      $k1, %lo(m3_tlb_saved_sr)($k0)
    m3_norm_elo 2, 0
    m3_norm_elo 3, 1
    tlbwi
    li      $k0, 4
    mtc0    $k0, $22
    lui     $k1, %hi(m3_tlb_saved_sr)
    lw      $k1, %lo(m3_tlb_saved_sr)($k1)
    lui     $k0, %hi(m3_tlb_resume)
    lw      $k0, %lo(m3_tlb_resume)($k0)
    jr      $k0
    mtc0    $k1, $12

    .globl m3_tlb_wr_common
m3_tlb_wr_common:
    mfc0    $k1, $12
    li      $k0, -2
    and     $k0, $k1, $k0
    mtc0    $k0, $12
    nop
    nop
    lui     $k0, %hi(m3_tlb_saved_sr)
    sw      $k1, %lo(m3_tlb_saved_sr)($k0)
    m3_norm_elo 2, 0
    m3_norm_elo 3, 1
    tlbwr
    li      $k0, 4
    mtc0    $k0, $22
    lui     $k1, %hi(m3_tlb_saved_sr)
    lw      $k1, %lo(m3_tlb_saved_sr)($k1)
    lui     $k0, %hi(m3_tlb_resume)
    lw      $k0, %lo(m3_tlb_resume)($k0)
    jr      $k0
    mtc0    $k1, $12

    /* M3 Loongson-2F HAL Cache Primitives. */

    /* HalSweepDcache (+0x514) & HalSweepDcacheRange (+0x55c):
     * MUST flush 64 KiB 4-way Write-Back L1 D-cache (cache 1) FIRST, then 512 KiB 4-way L2 (cache 3)! */
    .globl m3_hal_sweep_dcache
m3_hal_sweep_dcache:
    lui     $t0, 0x8000
    lui     $t1, 0x8000
    ori     $t1, $t1, 0x4000
1:
    cache   1, 0($t0)
    cache   1, 1($t0)
    cache   1, 2($t0)
    cache   1, 3($t0)
    addiu   $t0, $t0, 32
    bne     $t0, $t1, 1b
    nop
    sync
    lui     $t0, 0x8000
    lui     $t1, 0x8002
2:
    cache   3, 0($t0)
    cache   3, 1($t0)
    cache   3, 2($t0)
    cache   3, 3($t0)
    addiu   $t0, $t0, 32
    bne     $t0, $t1, 2b
    nop
    sync
    jr      $ra
    nop

    /* HalSweepIcache (+0x538) & HalSweepIcacheRange (+0x564): 64 KiB 4-way L1 I + DiagI. */
    .globl m3_hal_sweep_icache
m3_hal_sweep_icache:
    lui     $t0, 0x8000
    lui     $t1, 0x8000
    ori     $t1, $t1, 0x4000
1:
    cache   0, 0($t0)
    cache   0, 1($t0)
    cache   0, 2($t0)
    cache   0, 3($t0)
    addiu   $t0, $t0, 32
    bne     $t0, $t1, 1b
    nop
    li      $t0, 4
    mtc0    $t0, $22
    sync
    jr      $ra
    nop

    /* HalFlushIoBuffers (+0x590): a0=Mdl, a1=ReadOperation, a2=DmaOperation.
     * Sweeps D+L2; if ReadOperation!=0 (PIO/DMA into RAM, e.g. code pages), also sweeps I-cache. */
    .globl m3_hal_flush_io_buffers
m3_hal_flush_io_buffers:
    addiu   $sp, $sp, -32
    sw      $ra, 28($sp)
    sw      $a1, 16($sp)
    jal     m3_hal_sweep_dcache
    nop
    lw      $a1, 16($sp)
    beqz    $a1, 1f
    nop
    jal     m3_hal_sweep_icache
    nop
1:
    lw      $ra, 28($sp)
    jr      $ra
    addiu   $sp, $sp, 32

    /* RR01 helper: a0 = PageFrame.
     * Clears m3_pfn_uncached[PageFrame] ONLY when PageFrame is a valid RAM page (< 0x10000,
     * != 0x02ff) AND zero valid (V=1) JTLB entries map PageFrame across all 64 JTLB slots. */
    .globl m3_reclaim_pfn_if_unmapped
m3_reclaim_pfn_if_unmapped:
    srl     $t0, $a0, 16
    bnez    $t0, .Lm3_reclaim_out
    nop
    xori    $t0, $a0, 0x02ff
    beqz    $t0, .Lm3_reclaim_out
    nop
    srl     $t0, $a0, 5
    sll     $t0, $t0, 2
    lui     $t1, %hi(m3_pfn_uncached)
    addiu   $t1, $t1, %lo(m3_pfn_uncached)
    addu    $t0, $t0, $t1
    lw      $t2, 0($t0)
    li      $t3, 1
    sllv    $t3, $t3, $a0
    and     $t1, $t2, $t3
    beqz    $t1, .Lm3_reclaim_out
    nop
    /* Flush all 4 L1 D-cache & I-cache colors before reclaiming cacheability */
    lui     $t6, 0x8000
    lui     $t7, 0x8000
    ori     $t7, $t7, 0x4000
1:
    cache   1, 0($t6)
    cache   1, 1($t6)
    cache   1, 2($t6)
    cache   1, 3($t6)
    cache   0, 0($t6)
    cache   0, 1($t6)
    cache   0, 2($t6)
    cache   0, 3($t6)
    addiu   $t6, $t6, 32
    bne     $t6, $t7, 1b
    nop
    li      $t6, 4
    mtc0    $t6, $22
    sync
    /* Disable interrupts and verify zero live JTLB entries map PageFrame */
    mfc0    $t4, $12
    li      $t5, -2
    and     $t5, $t4, $t5
    mtc0    $t5, $12
    nop
    nop
    lui     $t1, %hi(m3_shootdown_save)
    addiu   $t1, $t1, %lo(m3_shootdown_save)
    mfc0    $t6, $0
    sw      $t6, 68($t1)
    mfc0    $t6, $5
    sw      $t6, 72($t1)
    dmfc0   $t6, $10
    sd      $t6, 80($t1)
    dmfc0   $t6, $2
    sd      $t6, 88($t1)
    dmfc0   $t6, $3
    sd      $t6, 96($t1)
    lui     $t5, %hi(clean_tlb_slots)
    lw      $t5, %lo(clean_tlb_slots)($t5)
    move    $t7, $zero
    move    $t8, $zero              /* $t8 = 1 if any live JTLB mapping found */
2:
    sltu    $t9, $t7, $t5
    beqz    $t9, 5f
    nop
    mtc0    $t7, $0
    nop
    nop
    tlbr
    nop
    nop
    dmfc0   $t6, $2
    dsll32  $t6, $t6, 2
    dsrl32  $t6, $t6, 2
    andi    $t9, $t6, 2
    beqz    $t9, 3f
    nop
    srl     $t6, $t6, 6
    bne     $t6, $a0, 3f
    nop
    li      $t8, 1
    b       5f
    nop
3:
    dmfc0   $t6, $3
    dsll32  $t6, $t6, 2
    dsrl32  $t6, $t6, 2
    andi    $t9, $t6, 2
    beqz    $t9, 4f
    nop
    srl     $t6, $t6, 6
    bne     $t6, $a0, 4f
    nop
    li      $t8, 1
    b       5f
    nop
4:
    b       2b
    addiu   $t7, $t7, 1
5:
    lw      $t6, 68($t1)
    mtc0    $t6, $0
    lw      $t6, 72($t1)
    mtc0    $t6, $5
    ld      $t6, 80($t1)
    dmtc0   $t6, $10
    ld      $t6, 88($t1)
    dmtc0   $t6, $2
    ld      $t6, 96($t1)
    dmtc0   $t6, $3
    sync
    bnez    $t8, 6f                 /* Live alias still in JTLB -> keep m3_pfn_uncached=1! */
    nop
    lw      $t2, 0($t0)
    nor     $t3, $t3, $zero
    and     $t2, $t2, $t3
    sw      $t2, 0($t0)
6:
    mtc0    $t4, $12
    nop
.Lm3_reclaim_out:
    jr      $ra
    nop

    /* HalChangeColorPage (+0x56c): a0=NewColor, a1=OldColor, a2=PageFrame.
     * Supports both NT's VA color (c << 12) and raw index (0..3). Flushes OldColor in L1 D-cache
     * + KSEG0 PA in L1 D/L2, and tail-calls m3_reclaim_pfn_if_unmapped without touching $sp. */
    .globl m3_hal_change_color_page
m3_hal_change_color_page:
    sltiu   $t1, $a1, 16
    bnez    $t1, 10f
    move    $t0, $a1
    srl     $t0, $a1, 12
10:
    andi    $t0, $t0, 3
    sll     $t0, $t0, 12
    lui     $t1, 0x8000
    or      $t0, $t0, $t1
    addiu   $t1, $t0, 4096
1:
    cache   1, 0($t0)
    cache   1, 1($t0)
    cache   1, 2($t0)
    cache   1, 3($t0)
    addiu   $t0, $t0, 32
    bne     $t0, $t1, 1b
    nop
    sync
    srl     $t0, $a2, 16            /* Skip KSEG0 hit-flush if PFN >= 0x10000 */
    bnez    $t0, 3f
    nop
    sll     $t0, $a2, 12
    lui     $t1, 0x8000
    or      $t0, $t0, $t1
    addiu   $t1, $t0, 4096
2:
    cache   0x15, 0($t0)
    cache   0x17, 0($t0)
    addiu   $t0, $t0, 32
    bne     $t0, $t1, 2b
    nop
    sync
    j       m3_reclaim_pfn_if_unmapped
    move    $a0, $a2
3:
    jr      $ra
    nop

    /* HalFlushDcachePage (+0x1d60) & HalPurgeDcachePage (+0x1d78): a0=Color, a1=PageFrame, a2=Length.
     * RR01: Flushes L1 D-cache + KSEG0 L1/L2 across full Length WITHOUT modifying m3_pfn_uncached! */
    .globl m3_hal_flush_dcache_page
m3_hal_flush_dcache_page:
    sltiu   $t2, $a2, 4097
    beqz    $t2, .Lm3_flush_all_colors
    nop
    sltiu   $t1, $a0, 16
    bnez    $t1, 10f
    move    $t0, $a0
    srl     $t0, $a0, 12
10:
    andi    $t0, $t0, 3
    sll     $t0, $t0, 12
    lui     $t1, 0x8000
    or      $t0, $t0, $t1
    addiu   $t1, $t0, 4096
    b       1f
    nop
.Lm3_flush_all_colors:
    lui     $t0, 0x8000
    lui     $t1, 0x8000
    ori     $t1, $t1, 0x4000
1:
    cache   1, 0($t0)
    cache   1, 1($t0)
    cache   1, 2($t0)
    cache   1, 3($t0)
    addiu   $t0, $t0, 32
    bne     $t0, $t1, 1b
    nop
    sync
    srl     $t0, $a1, 16
    bnez    $t0, 3f
    nop
    sll     $t0, $a1, 12
    move    $t2, $a2
    bnez    $t2, 4f
    nop
    li      $t2, 4096
4:
    addiu   $t2, $t2, 31
    li      $t3, -32
    and     $t2, $t2, $t3
    lui     $t3, 0x1000             /* Clamp KSEG0 flush to PA < 256 MiB */
    subu    $t3, $t3, $t0
    sltu    $t4, $t3, $t2
    beqz    $t4, 5f
    nop
    move    $t2, $t3
5:
    beqz    $t2, 3f
    nop
    lui     $t1, 0x8000
    or      $t0, $t0, $t1
    addu    $t1, $t0, $t2
2:
    cache   0x15, 0($t0)
    cache   0x17, 0($t0)
    addiu   $t0, $t0, 32
    bne     $t0, $t1, 2b
    nop
    sync
3:
    jr      $ra
    nop

    /* Executed via KSEG1 alias at handoff when m3_cache_mode >= 1:
     * Keeps CP0 Config.K0 = 3 (Write-Back Cached) and normalizes all existing JTLB slots. */
    .globl m3_switch_k0_cached
m3_switch_k0_cached:
    mfc0    $t0, $16
    ori     $t0, $t0, 7
    xori    $t0, $t0, 7
    ori     $t0, $t0, 3             /* K0 = 3 (Cached Write-Back) */
    mtc0    $t0, $16
    sync
    nop
    nop
    nop
    nop
    lui     $t3, %hi(clean_tlb_slots)
    lw      $t3, %lo(clean_tlb_slots)($t3)
    move    $t2, $zero
    mfc0    $t4, $0
    dmfc0   $t5, $10
    mfc0    $t6, $5
    dmfc0   $t7, $2
    dmfc0   $t8, $3
1:
    sltu    $t9, $t2, $t3
    beqz    $t9, 2f
    nop
    mtc0    $t2, $0
    nop
    nop
    tlbr
    nop
    nop
    m3_norm_elo 2, 0
    m3_norm_elo 3, 1
    nop
    nop
    tlbwi
    b       1b
    addiu   $t2, $t2, 1
2:
    li      $t9, 4
    mtc0    $t9, $22
    mtc0    $t4, $0
    dmtc0   $t5, $10
    mtc0    $t6, $5
    dmtc0   $t7, $2
    dmtc0   $t8, $3
    sync
    nop
    nop
    jr      $ra
    nop
    .popsection

    /* Mask Bonito spurious IP3 immediately when HAL.DLL finishes building
     * KPCR->IrqlMask (hal_base + 0x4a0 -> hal_base + 0x191c), and install
     * M2 unified XT-PIC + Bonito PCI IRQ dispatcher on IP2 (KPCR->InterruptRoutine[3]). */
    .globl r17_hal_clean_ip3
r17_hal_clean_ip3:
    lw      $t0, -2816($zero)
    li      $t1, 0xf7f7f7f7
    and     $t0, $t0, $t1
    sw      $t0, -2816($zero)
    lw      $t0, -2812($zero)
    and     $t0, $t0, $t1
    sw      $t0, -2812($zero)
    lw      $t0, -2832($zero)
    lw      $t1, -2828($zero)
    sw      $t0, -2824($zero)
    sw      $t1, -2820($zero)
    lui     $t0, %hi(m2_pic_dispatch)
    addiu   $t0, $t0, %lo(m2_pic_dispatch)
    sw      $t0, -4080($zero)       /* KPCR->InterruptRoutine[3] = CPU IP2 (XT-PIC + QEMU PCI) */
    lui     $t0, %hi(m2_ip6_dispatch)
    addiu   $t0, $t0, %lo(m2_ip6_dispatch)
    sw      $t0, -4064($zero)       /* KPCR->InterruptRoutine[7] = CPU IP6 (Real 8089B Bonito PCI) */
    lw      $t0, -4060($zero)       /* Save original HAL HalpClockInterrupt (CPU IP7 = CLOCK2_LEVEL) */
    lui     $t1, %hi(m0_orig_ip7_handler)
    sw      $t0, %lo(m0_orig_ip7_handler)($t1)
    lui     $t0, %hi(m0_ip7_watchdog_dispatch)
    addiu   $t0, $t0, %lo(m0_ip7_watchdog_dispatch)
    sw      $t0, -4060($zero)       /* KPCR->InterruptRoutine[8] = Resident IP7 Watchdog + Clock */
    lui     $t0, 0xbfe0
    li      $t1, 0xfffff7ff
    sw      $t1, 0x134($t0)         /* Mask stray PMON Bonito IRQs (~BONITO_INT0) */
    sync
    lui     $t9, %hi(r17_hal_irq_resume)
    lw      $t9, %lo(r17_hal_irq_resume)($t9)
    jr      $t9
    nop

    /* Real Loongson-2F CPU IP6 dispatcher: services Bonito PCI IRQs (vectors 64..95). */
    .globl m2_ip6_dispatch
    .ent m2_ip6_dispatch
m2_ip6_dispatch:
    .frame  $sp, 32, $ra
    .mask   0x80000000, -4
    addiu   $sp, $sp, -32
    sw      $ra, 28($sp)
    jal     m2_bonito_pci_pending
    nop
    bltz    $v0, 2f
    nop
    sw      $v0, 16($sp)
    sll     $t1, $v0, 2
    lw      $t0, -3964($t1)         /* KPCR->InterruptRoutine[32 + idx] (64..95) */
    beqz    $t0, 1f
    nop
    lw      $t9, -24($t0)           /* KINTERRUPT.DispatchAddress */
    jalr    $t9
    addiu   $a0, $t0, -52           /* KINTERRUPT from DispatchCode */
    b       2f
    lw      $v0, 16($sp)
1:
    li      $v0, -1
2:
    lw      $ra, 28($sp)
    jr      $ra
    addiu   $sp, $sp, 32
    .end m2_ip6_dispatch

    /* Unified IP2 dispatcher: services XT-PIC (vectors 32..47) and Bonito PCI (64..95). */
    .globl m2_pic_dispatch
    .ent m2_pic_dispatch
m2_pic_dispatch:
    .frame  $sp, 32, $ra
    .mask   0x80000000, -4
    addiu   $sp, $sp, -32
    sw      $ra, 28($sp)
    jal     m2_pic_pending
    nop
    bltz    $v0, 2f
    nop
    sw      $v0, 16($sp)
    sll     $t1, $v0, 2
    lw      $t0, -3964($t1)         /* KPCR->InterruptRoutine[32 + idx] (-4092 + 128 = -3964) */
    beqz    $t0, 1f
    nop
    lw      $t9, -24($t0)           /* KINTERRUPT.DispatchAddress */
    jalr    $t9
    addiu   $a0, $t0, -52           /* KINTERRUPT from DispatchCode */
    jal     m2_pic_eoi
    lw      $a0, 16($sp)
    b       2f
    lw      $v0, 16($sp)
1:
    jal     m2_pic_eoi
    lw      $a0, 16($sp)
    li      $v0, -1
2:
    lw      $ra, 28($sp)
    jr      $ra
    addiu   $sp, $sp, 32
    .end m2_pic_dispatch

    /* Resident CPU IP7 (CP0 Count/Compare Timer, IRQL 28) Watchdog wrapper:
     * Samples interrupted KTRAP_FRAME ($s8) & CurrentIrql, then chains transparently
     * to HAL's original HalpClockInterrupt with all caller registers preserved. */
    .pushsection .pde.text,"ax",@progbits
    .globl m0_ip7_watchdog_dispatch
    .ent m0_ip7_watchdog_dispatch
m0_ip7_watchdog_dispatch:
    addiu   $sp, $sp, -96
    sw      $ra, 88($sp)
    sw      $v0, 84($sp)
    sw      $v1, 80($sp)
    sw      $a0, 76($sp)
    sw      $a1, 72($sp)
    sw      $a2, 68($sp)
    sw      $a3, 64($sp)
    sw      $t0, 60($sp)
    sw      $t1, 56($sp)
    sw      $t2, 52($sp)
    sw      $t3, 48($sp)
    sw      $t4, 44($sp)
    sw      $t5, 40($sp)
    sw      $t6, 36($sp)
    sw      $t7, 32($sp)
    sw      $t8, 28($sp)
    sw      $t9, 24($sp)
    jal     m0_diag_on_ip7
    move    $a0, $s8
    lw      $t8, 28($sp)
    lw      $t7, 32($sp)
    lw      $t6, 36($sp)
    lw      $t5, 40($sp)
    lw      $t4, 44($sp)
    lw      $t3, 48($sp)
    lw      $t2, 52($sp)
    lw      $t1, 56($sp)
    lw      $t0, 60($sp)
    lw      $a3, 64($sp)
    lw      $a2, 68($sp)
    lw      $a1, 72($sp)
    lw      $a0, 76($sp)
    lw      $v1, 80($sp)
    lw      $v0, 84($sp)
    lw      $ra, 88($sp)
    lui     $t9, %hi(m0_orig_ip7_handler)
    lw      $t9, %lo(m0_orig_ip7_handler)($t9)
    jr      $t9
    addiu   $sp, $sp, 96
    .end m0_ip7_watchdog_dispatch

    /* Resident KeBugCheckEx prologue hook (UP NTOSKRNL +0xbd03c):
     * Draws immediate diagnostic banner onto SM712 VRAM before normal NT bugcheck flow. */
    .globl m0_bugcheck_tramp
    .ent m0_bugcheck_tramp
m0_bugcheck_tramp:
    move    $t0, $sp
    addiu   $sp, $sp, -48
    sw      $ra, 44($sp)
    sw      $a0, 40($sp)
    sw      $a1, 36($sp)
    sw      $a2, 32($sp)
    sw      $a3, 28($sp)
    sw      $t0, 24($sp)
    sw      $ra, 16($sp)
    jal     m0_diag_on_bugcheck
    sw      $t0, 20($sp)
    lw      $ra, 44($sp)
    lw      $a0, 40($sp)
    lw      $a1, 36($sp)
    lw      $a2, 32($sp)
    lw      $a3, 28($sp)
    addiu   $sp, $sp, 48
    /* Execute displaced KeBugCheckEx prologue: addiu $sp,$sp,-480; sw $ra,36($sp) */
    addiu   $sp, $sp, -480
    sw      $ra, 36($sp)
    lui     $t9, %hi(m0_bugcheck_resume)
    lw      $t9, %lo(m0_bugcheck_resume)($t9)
    jr      $t9
    nop
    .end m0_bugcheck_tramp
    .popsection

    /* Backup IP3 mask at UP KiInitializeKernel epilogue (nt_base + 0xf7f38). */
    .globl r14_clean_ip3
r14_clean_ip3:
    addiu   $sp, $sp, -16
    sw      $t0, 0($sp)
    sw      $t1, 4($sp)
    lw      $t0, -2816($zero)
    li      $t1, 0xf7f7f7f7
    and     $t0, $t0, $t1
    sw      $t0, -2816($zero)
    lw      $t0, -2832($zero)
    lw      $t1, -2828($zero)
    sw      $t0, -2824($zero)
    sw      $t1, -2820($zero)
    sync
    lw      $t0, 0($sp)
    lw      $t1, 4($sp)
    jr      $ra
    addiu   $sp, $sp, 96

    /* Invoked from UP Phase1Initialization (nt_base + 0xf32b8) before smss.exe starts. */
    .globl r14_phase1_sm712_tramp
    .ent r14_phase1_sm712_tramp
r14_phase1_sm712_tramp:
    addiu   $sp, $sp, -32
    sw      $ra, 28($sp)
    sw      $a0, 16($sp)
    sw      $a1, 20($sp)
    jal     r14_ensure_sm712_display
    nop
    lw      $a0, 16($sp)
    lw      $a1, 20($sp)
    lw      $ra, 28($sp)
    addiu   $sp, $sp, 32
    lui     $t9, %hi(r14_rtl_append_unicode)
    lw      $t9, %lo(r14_rtl_append_unicode)($t9)
    jr      $t9
    nop
    .end r14_phase1_sm712_tramp

    /* UP NTOSKRNL.EXE (ts=0x317668da) user-mode Loongson-2F TEB recovery (offset 0x10d88). */
    .globl r14_nt_2f_dispatch
    .ent r14_nt_2f_dispatch
r14_nt_2f_dispatch:
    lbu     $t0, 16($sp)
    li      $t1, 1
    bne     $t0, $t1, 1f
    nop
    addiu   $sp, $sp, -40
    sw      $a0, 16($sp)
    sw      $a1, 20($sp)
    sw      $a2, 24($sp)
    sw      $a3, 28($sp)
    sw      $ra, 36($sp)
    jal     arc_nt_2f_recover
    nop
    lw      $a0, 16($sp)
    lw      $a1, 20($sp)
    lw      $a2, 24($sp)
    lw      $a3, 28($sp)
    lw      $ra, 36($sp)
    bnez    $v0, 2f
    addiu   $sp, $sp, 40
1:
    lui     $t9, 1
    ori     $t9, $t9, 0x0d88
    addu    $t9, $t9, $ra
    jr      $t9
    nop
2:
    jr      $ra
    nop
    .end r14_nt_2f_dispatch

    /* MP NTKRNLMP.EXE (ts=0x317668f0) user-mode Loongson-2F TEB recovery (offset 0x10e24). */
    .globl m0_mp_2f_dispatch
    .ent m0_mp_2f_dispatch
m0_mp_2f_dispatch:
    lbu     $t0, 16($sp)
    li      $t1, 1
    bne     $t0, $t1, 1f
    nop
    addiu   $sp, $sp, -40
    sw      $a0, 16($sp)
    sw      $a1, 20($sp)
    sw      $a2, 24($sp)
    sw      $a3, 28($sp)
    sw      $ra, 36($sp)
    jal     arc_nt_2f_recover
    nop
    lw      $a0, 16($sp)
    lw      $a1, 20($sp)
    lw      $a2, 24($sp)
    lw      $a3, 28($sp)
    lw      $ra, 36($sp)
    bnez    $v0, 2f
    addiu   $sp, $sp, 40
1:
    lui     $t9, 1
    ori     $t9, $t9, 0x0e24
    addu    $t9, $t9, $ra
    jr      $t9
    nop
2:
    jr      $ra
    nop
    .end m0_mp_2f_dispatch

    /* Mode 1 handoff: OSLOADER.EXE `jalr $t9` at 0x80600bbc. */
    .globl m0_os_kernel_handoff
    .ent m0_os_kernel_handoff
m0_os_kernel_handoff:
    addiu   $sp,$sp,-48
    sw      $ra,44($sp)
    sw      $a0,16($sp)
    sw      $a1,20($sp)
    sw      $a2,24($sp)
    sw      $a3,28($sp)
    sw      $t6,32($sp)
    sw      $t9,36($sp)
    jal     m0_os_install
    nop
    beqz    $v0,pmon_native_done
    nop
    b       m0_finish_handoff
    nop
    .end m0_os_kernel_handoff

    /* Mode 2 handoff: SETUPLDR `jalr $t6` at 0x806013c8. */
    .globl m0_setup_kernel_handoff
    .ent m0_setup_kernel_handoff
m0_setup_kernel_handoff:
    addiu   $sp,$sp,-48
    sw      $ra,44($sp)
    sw      $a0,16($sp)
    sw      $a1,20($sp)
    sw      $a2,24($sp)
    sw      $a3,28($sp)
    sw      $t6,32($sp)
    sw      $t9,36($sp)
    jal     m0_setup_install
    nop
    beqz    $v0,pmon_native_done
    nop

m0_finish_handoff:
    mfc0    $t0,$12
    sw      $t0,40($sp)
    li      $t1,-2
    and     $t1,$t0,$t1
    mtc0    $t1,$12
    nop
    nop
    nop
    jal     pmon_native_sweep_data
    nop
    jal     pmon_native_sweep_instruction
    nop
    lui     $t2, %hi(m3_cache_mode)
    lw      $t2, %lo(m3_cache_mode)($t2)
    lui     $t3, %hi(m3_stats_mode)
    sw      $t2, %lo(m3_stats_mode)($t3)
    bnez    $t2, 2f
    nop
    la      $t0, r9_switch_k0_uncached
    b       3f
    nop
2:
    la      $t0, m3_switch_k0_cached
3:
    lui     $t1, 0x2000
    or      $t0, $t0, $t1
    jalr    $t0
    nop
    lw      $t0,40($sp)
    mtc0    $t0,$12
    nop
    nop
    nop

    lw      $a0,16($sp)
    lw      $a1,20($sp)
    lw      $a2,24($sp)
    lw      $a3,28($sp)
    lw      $t6,32($sp)
    lw      $t9,36($sp)
    lw      $ra,44($sp)
    lui     $t0,%hi(m0_boot_mode)
    lw      $t0,%lo(m0_boot_mode)($t0)
    li      $t1,1
    beq     $t0,$t1,1f
    nop
    jr      $t6
    addiu   $sp,$sp,48
1:
    jr      $t9
    addiu   $sp,$sp,48

    .section .pde.text,"ax",@progbits
    .globl r14_clear_large_pages
r14_clear_large_pages:
    lw      $t3,140($sp)
    lui     $t8,0xdfff
    ori     $t8,$t8,0xffff
    and     $t3,$t3,$t8
    sw      $t3,140($sp)
    lui     $t8,%hi(r14_large_page_resume)
    lw      $t8,%lo(r14_large_page_resume)($t8)
    jr      $t8
    lw      $a1,108($sp)

    .section .data,"aw",@progbits
    .balign 16
    .globl m3_stats_block
m3_stats_block:
    .word 0x334d544e                /* "NTM3" */
    .word 0x38393830                /* "0898" */
    .globl m3_stats_mode
m3_stats_mode:
    .word 0
    .globl m3_same_color_cnt
m3_same_color_cnt:
    .word 0
    .globl m3_diff_color_cnt
m3_diff_color_cnt:
    .word 0

    .section .bss,"aw",@nobits
    .balign 4
    .globl m3_tlb_resume
m3_tlb_resume: .space 4
    .globl m3_tlb_saved_sr
m3_tlb_saved_sr: .space 4
    .globl m3_save_ra
m3_save_ra: .space 4
    .balign 32
    .globl m3_shootdown_save
m3_shootdown_save: .space 128
    .balign 32
    .globl m3_pfn_uncached
m3_pfn_uncached: .space 8192
