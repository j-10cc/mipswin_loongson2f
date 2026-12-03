/* Standalone Bootloader entry/vector assembly for NT 4.0 MIPS on 8089B (NT4-8089B.ELF).
 * Supports BOTH Mode 1 (OSLOADER.EXE -> UP NTOSKRNL.EXE, jalr $t2)
 * and Mode 2 (SETUPLDR -> MP NTKRNLMP.EXE, jalr $t4).
 * Self-contained for NT 4.0 (leaves NT 3.51's pmon-uncached-r9-entry.S 100% untouched)
 * so every CP0 $22 Diagnostic write in NT4-8089B.ELF preserves RAS_DISABLE | BTB_CLEAR.
 */
    .section .text,"ax",@progbits
    .set mips3
    .set noreorder

    .globl arc_qemu_ecoff_invoke
    .ent arc_qemu_ecoff_invoke
/* a0 = entry, a1 = argc, a2 = argv, a3 = envp */
arc_qemu_ecoff_invoke:
    addiu   $sp, $sp, -32
    sw      $ra, 28($sp)
    move    $t9, $a0
    move    $a0, $a1
    move    $a1, $a2
    move    $a2, $a3
    move    $t0, $sp
    la      $sp, arc_ecoff_stack_top
    addiu   $sp, $sp, -32
    sw      $t0, 28($sp)
    jalr    $t9
    move    $a3, $zero
    lw      $sp, 28($sp)
    lw      $ra, 28($sp)
    jr      $ra
    addiu   $sp, $sp, 32
    .end arc_qemu_ecoff_invoke

    .macro save_general_k1
    lui     $k0,%hi(clean_native_general_saved_k1)
    sw      $k1,%lo(clean_native_general_saved_k1)($k0)
    sync
    .endm

    .globl pmon_native_general_restore_k1
pmon_native_general_restore_k1:
    beqz    $k0,1f
    lui     $k0,%hi(clean_native_general_saved_k1)
    lw      $k1,%lo(clean_native_refill_outer_cause)($k0)
    sw      $k1,%lo(clean_native_general_pending_cause)($k0)
    lw      $k1,%lo(clean_native_general_saved_k1)($k0)
1:
    j       0x80000210
    nop

    .globl pmon_native_general_cause
pmon_native_general_cause:
    lui     $k1,%hi(clean_native_general_pending_cause)
    lw      $t7,%lo(clean_native_general_pending_cause)($k1)
    bnez    $t7,1f
    sw      $zero,%lo(clean_native_general_pending_cause)($k1)
    mfc0    $t7,$13
1:
    j       0x8000023c
    mtc0    $t8,$12

    .globl pmon_native_refill_load_pte
pmon_native_refill_load_pte:
    lui     $k0,%hi(clean_native_refill_pte)
    lw      $k0,%lo(clean_native_refill_pte)($k0)
    j       0x800001f8
    srl     $k1,$k1,22

    .macro clear_refill_pte name, destination
    .globl \name
\name:
    lui     $k0,%hi(clean_native_refill_pte)
    sw      $zero,%lo(clean_native_refill_pte)($k0)
    j       \destination
    sync
    .endm

    clear_refill_pte pmon_native_refill_clear_nested, 0x800001d8

    .globl pmon_native_refill_clear_general
pmon_native_refill_clear_general:
    lui     $k0,%hi(clean_native_refill_pte)
    sw      $zero,%lo(clean_native_refill_pte)($k0)
    sync
    j       0x80000218
    mfc0    $k0,$14

    .globl pmon_clean_refill_install
pmon_clean_refill_install:
    addiu   $sp,$sp,-32
    sw      $ra,28($sp)
    jal     pmon_native_choose_hal_refill
    nop
    lw      $ra,28($sp)
    jr      $ra
    addiu   $sp,$sp,32

    .globl pmon_clean_ip3
pmon_clean_ip3:
    addiu   $sp,$sp,-16
    sw      $t0,0($sp)
    sw      $t1,4($sp)
    lw      $t0,-2816($zero)
    li      $t1,0xf7f7f7f7
    and     $t0,$t0,$t1
    sw      $t0,-2816($zero)
    lw      $t0,-2832($zero)
    lw      $t1,-2828($zero)
    sw      $t0,-2824($zero)
    sw      $t1,-2820($zero)
    sync
    lw      $t0,0($sp)
    lw      $t1,4($sp)
    jr      $ra
    addiu   $sp,$sp,104

    /* NT 4.0 UP NTOSKRNL.EXE UTLB refill vector (+0x0c, +0x24, +0x2c). */
    .globl r14_refill_save_pte
r14_refill_save_pte:
    lui     $k1,%hi(clean_native_refill_pte)
    sw      $k0,%lo(clean_native_refill_pte)($k1)
    li      $k0,3
    mtc0    $k0,$22
    mfc0    $k0,$13
    sw      $k0,%lo(clean_native_refill_outer_cause)($k1)
    sync
    lw      $k0,%lo(clean_native_refill_pte)($k1)
    mfc0    $k1,$8
    lw      $k1,0($k0)
    j       0x80000014
    nop

    clear_refill_pte r14_refill_clear_fast, 0x80000034

    /* NT 4.0 MP NTKRNLMP.EXE UTLB refill vector (+0x1c, +0x34, +0x3c — identical to NT 3.51 MP!). */
    .globl nt4_mp_refill_save_pte
nt4_mp_refill_save_pte:
    lui     $k1,%hi(clean_native_refill_pte)
    sw      $k0,%lo(clean_native_refill_pte)($k1)
    li      $k0,3
    mtc0    $k0,$22
    mfc0    $k0,$13
    sw      $k0,%lo(clean_native_refill_outer_cause)($k1)
    sync
    lw      $k0,%lo(clean_native_refill_pte)($k1)
    mfc0    $k1,$8
    lw      $k1,0($k0)
    j       0x80000024
    nop

    clear_refill_pte nt4_mp_refill_clear_fast, 0x80000044

    .globl r14_sync_only
r14_sync_only:
    sync
    li      $t0, 3                  /* BTB_CLEAR (0x02) | RAS_DISABLE (0x01) */
    mtc0    $t0, $22
    sync
    jr      $ra
    nop

    /* General exception vector (0x80000180) wrapper for NT 4.0 on Loongson-2F:
     * Overwrites all 4 hardware RAS entries with safe <256 MiB KSEG0 addresses (matching
     * mainline Linux arch/mips/include/asm/stackframe.h CONFIG_CPU_LOONGSON2F while preserving
     * full 64-bit $ra via daddu) and flushes BTB + forbids RAS via CP0 $22. */
    .globl nt4_general_vector
nt4_general_vector:
    save_general_k1
    daddu   $k0, $ra, $zero
    jal     1f
    nop
1:  jal     1f
    nop
1:  jal     1f
    nop
1:  jal     1f
    nop
1:  daddu   $ra, $k0, $zero
    li      $k0, 3
    mtc0    $k0, $22
    j       0x80000188
    mfc0    $k0, $13

    /* NT 4.0 JTLB flush helpers (clearing ITLB + BTB + keeping RAS disabled = 0x07,
     * leaving NT 3.51's pmon-uncached-r9-entry.S 100% untouched). */
    .globl nt4_flush_random_tlb
nt4_flush_random_tlb:
    mfc0    $k0, $6
    lui     $t3, %hi(clean_tlb_slots)
    b       3f
    lw      $t3, %lo(clean_tlb_slots)($t3)

    .globl nt4_flush_range_tlb
nt4_flush_range_tlb:
    move    $k0, $t0
3:
    mfc0    $t0, $12
    li      $t1, -2
    and     $t1, $t0, $t1
    mtc0    $t1, $12
    nop
    nop
    nop
    move    $t2, $k0
    mfc0    $t4, $0
    dmfc0   $t5, $10
    mfc0    $t6, $5
    dmfc0   $t7, $2
    dmfc0   $t8, $3
    mtc0    $zero, $5
    mtc0    $zero, $2
    mtc0    $zero, $3
1:
    sltu    $t9, $t2, $t3
    beqz    $t9, 2f
    sll     $t9, $t2, 13
    lui     $t1, 0x9f80
    or      $t9, $t9, $t1
    dmtc0   $t9, $10
    mtc0    $t2, $0
    nop
    nop
    tlbwi
    b       1b
    addiu   $t2, $t2, 1
2:
    li      $t9, 7                  /* ITLB_CLEAR (4) | BTB_CLEAR (2) | RAS_DISABLE (1) */
    mtc0    $t9, $22
    mtc0    $t4, $0
    dmtc0   $t5, $10
    mtc0    $t6, $5
    dmtc0   $t7, $2
    dmtc0   $t8, $3
    mtc0    $t0, $12
    nop
    nop
    jr      $ra
    nop

    /* Safe HalProcessorIdle (+0x03f8) replacement without raw 0x00000000 NOPs or BTB hazard. */
    .globl nt4_hal_processor_idle
nt4_hal_processor_idle:
    mfc0    $t0, $12
    ori     $t0, $t0, 1
    li      $t1, 3
    mtc0    $t1, $22
    mtc0    $t0, $12
    nop
    nop
    nop
    jr      $ra
    nop

    /* Safe stubs for unimplemented HAL8089B.DLL 0x1d30..0x1df0 trap table entries
     * (replacing the original 0x1df0 `b . ; 0x00000000` infinite spin loop). */
    .globl nt4_hal_stub_void
nt4_hal_stub_void:
    jr      $ra
    nop

    .globl nt4_hal_stub_zero
nt4_hal_stub_zero:
    move    $v0, $zero
    jr      $ra
    move    $v1, $zero

    .globl nt4_hal_stub_one
nt4_hal_stub_one:
    jr      $ra
    li      $v0, 1

    .globl nt4_hal_stub_arg0
nt4_hal_stub_arg0:
    jr      $ra
    move    $v0, $a0

    .globl nt4_hal_stub_not_supported
nt4_hal_stub_not_supported:
    lui     $v0, 0xc000
    jr      $ra
    ori     $v0, $v0, 0x00bb        /* STATUS_NOT_SUPPORTED */

    /* Reentrant 0-stack BTB-clearing indirect call trampolines in .pde.text:
     *   - nt4_btb_jalr_table[rs - 2] (rs in 2..30): reached via `jal`, $ra already == site + 8.
     * Each entry is EXACTLY 8 instructions (32 bytes = 1 cache line) with zero 0x00000000 words. */
    .pushsection .pde.text,"ax",@progbits
    .set noat
    .macro emit_btb_jalr regnum
    .globl nt4_btb_jalr_r\regnum
nt4_btb_jalr_r\regnum:
    ori     $1, $0, 3               /* BTB_CLEAR (2) | RAS_DISABLE (1) */
    mtc0    $1, $22
    or      $1, $1, $0
    or      $1, $1, $0
    or      $1, $1, $0
    or      $1, $1, $0
    jr      $\regnum
    or      $1, $1, $0
    .endm

    .balign 32
    .globl nt4_btb_jalr_table
nt4_btb_jalr_table:
    emit_btb_jalr 2
    emit_btb_jalr 3
    emit_btb_jalr 4
    emit_btb_jalr 5
    emit_btb_jalr 6
    emit_btb_jalr 7
    emit_btb_jalr 8
    emit_btb_jalr 9
    emit_btb_jalr 10
    emit_btb_jalr 11
    emit_btb_jalr 12
    emit_btb_jalr 13
    emit_btb_jalr 14
    emit_btb_jalr 15
    emit_btb_jalr 16
    emit_btb_jalr 17
    emit_btb_jalr 18
    emit_btb_jalr 19
    emit_btb_jalr 20
    emit_btb_jalr 21
    emit_btb_jalr 22
    emit_btb_jalr 23
    emit_btb_jalr 24
    emit_btb_jalr 25
    emit_btb_jalr 26
    emit_btb_jalr 27
    emit_btb_jalr 28
    emit_btb_jalr 29
    emit_btb_jalr 30
    .set at
    .popsection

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
    /* Explicit non-cached RAM PTE: promote in m3_pfn_uncached and ALWAYS flush KSEG0 (74f)
     * so even previously-promoted PFNs that passed through KSEG0 never retain dirty lines. */
    lui     $k0, %hi(m3_save_ra)
    sw      $ra, %lo(m3_save_ra)($k0)
    dmfc0   $k0, $\reg
    dsll32  $k0, $k0, 2
    dsrl32  $k0, $k0, 2
    jal     m3_promote_pfn_uncached
    srl     $k0, $k0, 6
    lui     $k1, %hi(m3_save_ra)
    lw      $ra, %lo(m3_save_ra)($k1)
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
    srl     $k0, $k0, 6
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
    srl     $k1, $k0, 6
    sll     $k1, $k1, 12
    lui     $k0, 0x8000
    or      $k1, $k1, $k0
5:
    cache   0x15, 0($k1)
    cache   0x17, 0($k1)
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

    .pushsection .pde.text,"ax",@progbits

    /* R01 helper: $k0 = PFN (< 0x10000). */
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
    or      $t2, $t2, $t3
    sw      $t2, 0($t0)
    sd      $t4, 32($k1)
    sd      $t5, 40($k1)
    sd      $t6, 48($k1)
    sd      $t7, 56($k1)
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
    xori    $t0, $t0, 8
2:
    sd      $t0, 88($k1)
    dmfc0   $t0, $3
    sd      $t0, 96($k1)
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
    li      $t0, 7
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

    .globl m3_tlb_refill_80000024
m3_tlb_refill_80000024:
    m3_norm_elo 2, 0
    m3_norm_elo 3, 1
    tlbwr
    li      $k0, 7
    mtc0    $k0, $22
    j       0x8000002c
    nop

    .globl nt4_mp_tlb_refill_80000034
nt4_mp_tlb_refill_80000034:
    m3_norm_elo 2, 0
    m3_norm_elo 3, 1
    tlbwr
    li      $k0, 7
    mtc0    $k0, $22
    j       0x8000003c
    nop

    .globl m3_tlb_refill_800001c8
m3_tlb_refill_800001c8:
    m3_norm_elo 2, 0
    m3_norm_elo 3, 1
    tlbwr
    li      $k0, 7
    mtc0    $k0, $22
    j       0x800001d0
    nop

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
    li      $k0, 7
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
    li      $k0, 7
    mtc0    $k0, $22
    lui     $k1, %hi(m3_tlb_saved_sr)
    lw      $k1, %lo(m3_tlb_saved_sr)($k1)
    lui     $k0, %hi(m3_tlb_resume)
    lw      $k0, %lo(m3_tlb_resume)($k0)
    jr      $k0
    mtc0    $k1, $12

    /* M3 Loongson-2F HAL Cache Primitives (L1 D -> L2 inclusive order). */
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
    li      $t0, 3
    mtc0    $t0, $22
    sync
    jr      $ra
    nop

    /* CRITICAL for NT 4.0 on Loongson-2F:
     * NT 4.0 KeSweepIcache (+0x099a1c) and LdrRelocateImage (+0x00a744) call HalSweepIcache
     * BEFORE HalSweepDcache, and HalPurgeIcachePage (+0x1d80) calls ONLY HalSweepIcache!
     * Because Loongson-2F L1 I-cache refills from unified L2 and does NOT snoop dirty lines
     * in L1 D-cache, m3_hal_sweep_icache MUST write back all 64 KiB 4-way L1 D-cache to L2
     * FIRST, then invalidate all 64 KiB 4-way L1 I-cache + ITLB + BTB + RAS_DISABLE (7). */
    .globl m3_hal_sweep_icache
m3_hal_sweep_icache:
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
    /* Fall through into 4-way L1 I-cache + ITLB/BTB/RAS flush (also used directly in CCA=2 mode). */
    .globl nt4_cca2_sweep_icache
nt4_cca2_sweep_icache:
    lui     $t0, 0x8000
    lui     $t1, 0x8000
    ori     $t1, $t1, 0x4000
2:
    cache   0, 0($t0)
    cache   0, 1($t0)
    cache   0, 2($t0)
    cache   0, 3($t0)
    addiu   $t0, $t0, 32
    bne     $t0, $t1, 2b
    nop
    li      $t0, 7
    mtc0    $t0, $22
    sync
    jr      $ra
    nop

    .globl nt4_cca2_flush_io_buffers
nt4_cca2_flush_io_buffers:
    sync
    bnez    $a1, nt4_cca2_sweep_icache
    li      $t0, 3
    mtc0    $t0, $22
    sync
    jr      $ra
    nop

    .globl m3_hal_flush_io_buffers
m3_hal_flush_io_buffers:
    addiu   $sp, $sp, -32
    sd      $ra, 24($sp)
    sw      $a1, 16($sp)
    jal     m3_hal_sweep_dcache
    nop
    lw      $a1, 16($sp)
    beqz    $a1, 1f
    nop
    jal     nt4_cca2_sweep_icache
    nop
1:
    ld      $ra, 24($sp)
    jr      $ra
    addiu   $sp, $sp, 32

    /* RR01 helper: a0 = PageFrame. */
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
    li      $t6, 7
    mtc0    $t6, $22
    sync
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
    move    $t8, $zero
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
    bnez    $t8, 6f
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
    cache   0, 0($t0)
    cache   0, 1($t0)
    cache   0, 2($t0)
    cache   0, 3($t0)
    addiu   $t0, $t0, 32
    bne     $t0, $t1, 1b
    nop
    sync
    srl     $t0, $a2, 16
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
    /* Invalidate L1 I-cache on NewColor ($a0) + ITLB/BTB/RAS AFTER KSEG0 writeback to L2. */
    sltiu   $t1, $a0, 16
    bnez    $t1, 11f
    move    $t0, $a0
    srl     $t0, $a0, 12
11:
    andi    $t0, $t0, 3
    sll     $t0, $t0, 12
    lui     $t1, 0x8000
    or      $t0, $t0, $t1
    addiu   $t1, $t0, 4096
12:
    cache   0, 0($t0)
    cache   0, 1($t0)
    cache   0, 2($t0)
    cache   0, 3($t0)
    addiu   $t0, $t0, 32
    bne     $t0, $t1, 12b
    nop
    li      $t0, 7
    mtc0    $t0, $22
    sync
    j       m3_reclaim_pfn_if_unmapped
    move    $a0, $a2
3:
    li      $t0, 7
    mtc0    $t0, $22
    sync
    jr      $ra
    nop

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
    lui     $t3, 0x1000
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
    li      $t0, 3
    mtc0    $t0, $22
    jr      $ra
    nop

    /* Mode 0 (Safe CCA=2): called via KSEG1 alias; forces K0=2 and CCA[5:3]=010b on all valid JTLB slots. */
    .globl nt4_switch_k0_uncached
nt4_switch_k0_uncached:
    mfc0    $t0, $16
    ori     $t0, $t0, 7
    xori    $t0, $t0, 7
    ori     $t0, $t0, 2
    mtc0    $t0, $16
    sync
    nop
    nop
    nop
    nop
    b       .Lnt4_norm_all_jtlb
    nop

    .globl m3_switch_k0_cached
m3_switch_k0_cached:
    mfc0    $t0, $16
    ori     $t0, $t0, 7
    xori    $t0, $t0, 7
    ori     $t0, $t0, 3
    mtc0    $t0, $16
    sync
    nop
    nop
    nop
    nop
.Lnt4_norm_all_jtlb:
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
    li      $t9, 7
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

    /* Zero-thread-stack, full 64-bit GPR preserving IP7 Hardware Watchdog wrapper.
     * Runs at CLOCK2_LEVEL (IM7 masked on UP, strictly non-reentrant).
     * Saves all 64-bit GPRs into dedicated permanent .bss (m0_ip7_reg_save) and switches
     * onto m0_ip7_stack_top so 0 bytes of the interrupted thread's KSEG2 stack are used
     * and [63:32] of every register (e.g. I8042MouseInterruptService KeTickCount ld/dsubu)
     * is preserved intact. */
    .globl m0_ip7_watchdog_dispatch
    .ent m0_ip7_watchdog_dispatch
m0_ip7_watchdog_dispatch:
    lui     $t9, %hi(m0_ip7_reg_save)
    addiu   $t9, $t9, %lo(m0_ip7_reg_save)
    sd      $sp, 0($t9)
    sd      $ra, 8($t9)
    sd      $v0, 16($t9)
    sd      $v1, 24($t9)
    sd      $a0, 32($t9)
    sd      $a1, 40($t9)
    sd      $a2, 48($t9)
    sd      $a3, 56($t9)
    sd      $t0, 64($t9)
    sd      $t1, 72($t9)
    sd      $t2, 80($t9)
    sd      $t3, 88($t9)
    sd      $t4, 96($t9)
    sd      $t5, 104($t9)
    sd      $t6, 112($t9)
    sd      $t7, 120($t9)
    sd      $t8, 128($t9)
    sd      $s0, 136($t9)
    sd      $s1, 144($t9)
    sd      $s2, 152($t9)
    sd      $s3, 160($t9)
    sd      $s4, 168($t9)
    sd      $s5, 176($t9)
    sd      $s6, 184($t9)
    sd      $s7, 192($t9)
    sd      $s8, 200($t9)
    lui     $sp, %hi(m0_ip7_stack_top)
    addiu   $sp, $sp, %lo(m0_ip7_stack_top)
    addiu   $sp, $sp, -32
    jal     m0_diag_on_ip7
    move    $a0, $s8
    lui     $t9, %hi(m0_ip7_reg_save)
    addiu   $t9, $t9, %lo(m0_ip7_reg_save)
    ld      $s8, 200($t9)
    ld      $s7, 192($t9)
    ld      $s6, 184($t9)
    ld      $s5, 176($t9)
    ld      $s4, 168($t9)
    ld      $s3, 160($t9)
    ld      $s2, 152($t9)
    ld      $s1, 144($t9)
    ld      $s0, 136($t9)
    ld      $t8, 128($t9)
    ld      $t7, 120($t9)
    ld      $t6, 112($t9)
    ld      $t5, 104($t9)
    ld      $t4, 96($t9)
    ld      $t3, 88($t9)
    ld      $t2, 80($t9)
    ld      $t1, 72($t9)
    ld      $t0, 64($t9)
    ld      $a3, 56($t9)
    ld      $a2, 48($t9)
    ld      $a1, 40($t9)
    ld      $v1, 24($t9)
    ld      $v0, 16($t9)
    ld      $ra, 8($t9)
    ld      $sp, 0($t9)
    li      $a0, 3
    mtc0    $a0, $22
    lui     $t9, %hi(m0_orig_ip7_handler)
    lw      $t9, %lo(m0_orig_ip7_handler)($t9)
    move    $a0, $t9
    jr      $t9
    nop
    .end m0_ip7_watchdog_dispatch

    /* NT 4.0 UP KeBugCheckEx prologue hook (displaced: addiu $sp,$sp,-752; sw $ra,36($sp)).
     * Masks IE and runs m0_diag_on_bugcheck on permanent .bss stack (0 caller stack bytes). */
    .globl nt4_up_bugcheck_tramp
    .ent nt4_up_bugcheck_tramp
nt4_up_bugcheck_tramp:
    mfc0    $t1, $12
    li      $t2, -2
    and     $t1, $t1, $t2
    mtc0    $t1, $12
    li      $t2, 3
    mtc0    $t2, $22
    lui     $t0, %hi(m0_bugcheck_save)
    addiu   $t0, $t0, %lo(m0_bugcheck_save)
    sd      $sp, 0($t0)
    sd      $ra, 8($t0)
    sd      $a0, 16($t0)
    sd      $a1, 24($t0)
    sd      $a2, 32($t0)
    sd      $a3, 40($t0)
    move    $t1, $sp
    lui     $sp, %hi(m0_ip7_stack_top)
    addiu   $sp, $sp, %lo(m0_ip7_stack_top)
    addiu   $sp, $sp, -32
    sw      $ra, 16($sp)
    jal     m0_diag_on_bugcheck
    sw      $t1, 20($sp)
    lui     $t0, %hi(m0_bugcheck_save)
    addiu   $t0, $t0, %lo(m0_bugcheck_save)
    ld      $a3, 40($t0)
    ld      $a2, 32($t0)
    ld      $a1, 24($t0)
    ld      $a0, 16($t0)
    ld      $ra, 8($t0)
    ld      $sp, 0($t0)
    addiu   $sp, $sp, -752
    sw      $ra, 36($sp)
    lui     $t9, %hi(m0_bugcheck_resume)
    lw      $t9, %lo(m0_bugcheck_resume)($t9)
    jr      $t9
    nop
    .end nt4_up_bugcheck_tramp

    /* NT 4.0 MP KeBugCheckEx prologue hook (displaced: addiu $sp,$sp,-760; sw $ra,36($sp)). */
    .globl nt4_mp_bugcheck_tramp
    .ent nt4_mp_bugcheck_tramp
nt4_mp_bugcheck_tramp:
    mfc0    $t1, $12
    li      $t2, -2
    and     $t1, $t1, $t2
    mtc0    $t1, $12
    li      $t2, 3
    mtc0    $t2, $22
    lui     $t0, %hi(m0_bugcheck_save)
    addiu   $t0, $t0, %lo(m0_bugcheck_save)
    sd      $sp, 0($t0)
    sd      $ra, 8($t0)
    sd      $a0, 16($t0)
    sd      $a1, 24($t0)
    sd      $a2, 32($t0)
    sd      $a3, 40($t0)
    move    $t1, $sp
    lui     $sp, %hi(m0_ip7_stack_top)
    addiu   $sp, $sp, %lo(m0_ip7_stack_top)
    addiu   $sp, $sp, -32
    sw      $ra, 16($sp)
    jal     m0_diag_on_bugcheck
    sw      $t1, 20($sp)
    lui     $t0, %hi(m0_bugcheck_save)
    addiu   $t0, $t0, %lo(m0_bugcheck_save)
    ld      $a3, 40($t0)
    ld      $a2, 32($t0)
    ld      $a1, 24($t0)
    ld      $a0, 16($t0)
    ld      $ra, 8($t0)
    ld      $sp, 0($t0)
    addiu   $sp, $sp, -760
    sw      $ra, 36($sp)
    lui     $t9, %hi(m0_bugcheck_resume)
    lw      $t9, %lo(m0_bugcheck_resume)($t9)
    jr      $t9
    nop
    .end nt4_mp_bugcheck_tramp

    /* Unified NT 4.0 user-mode Loongson-2F TEB/SharedUserData sign-crossing dispatcher. */
    .globl nt4_2f_dispatch
    .ent nt4_2f_dispatch
nt4_2f_dispatch:
    lbu     $t0, 16($sp)
    li      $t1, 1
    bne     $t0, $t1, 1f
    nop
    addiu   $sp, $sp, -64
    sd      $a0, 16($sp)
    sd      $a1, 24($sp)
    sd      $a2, 32($sp)
    sd      $a3, 40($sp)
    sd      $ra, 56($sp)
    jal     arc_nt_2f_recover
    nop
    ld      $a0, 16($sp)
    ld      $a1, 24($sp)
    ld      $a2, 32($sp)
    ld      $a3, 40($sp)
    ld      $ra, 56($sp)
    bnez    $v0, 2f
    addiu   $sp, $sp, 64
1:
    lui     $t9, %hi(nt4_ex_dispatch_target)
    lw      $t9, %lo(nt4_ex_dispatch_target)($t9)
    jr      $t9
    nop
2:
    jr      $ra
    nop
    .end nt4_2f_dispatch

    /* NT 4.0 UP/MP large-page clear (displaced: lw $t7, 0xa4($sp); lw $a1, 0x84($sp)). */
    .globl nt4_clear_large_pages
nt4_clear_large_pages:
    lw      $t7, 0xa4($sp)
    lui     $t8, 0xdfff
    ori     $t8, $t8, 0xffff
    and     $t7, $t7, $t8
    sw      $t7, 0xa4($sp)
    lui     $t8, %hi(r14_large_page_resume)
    lw      $t8, %lo(r14_large_page_resume)($t8)
    jr      $t8
    lw      $a1, 0x84($sp)

    /* NT4-V01: MiAllocatePoolPages 1-page KSEG0 NonPagedPool PFN reclaim.
     * Displaced: lui $a0, 0x8000; sll $t9, $a2/$a3, 12 (followed by sltu $at, $a2/$a3, $t3).
     * When MiAllocatePoolPages pops an unzeroed page from FreePageList before MmZeroPageThread
     * runs HalZeroPage, zero live PTEs map this PFN; clear any stale m3_pfn_uncached[pfn] bit
     * and invalidate its KSEG0 lines so the KSEG0 NonPagedPool page starts 100% clean. */
    .macro emit_pool_kseg0_reclaim name, pfn_reg
    .globl \name
\name:
    .set push
    .set noat
    srl     $a0, \pfn_reg, 16
    bnez    $a0, 2f
    nop
    srl     $a0, \pfn_reg, 5
    sll     $a0, $a0, 2
    lui     $t9, %hi(m3_pfn_uncached)
    addu    $a0, $a0, $t9
    lw      $t9, %lo(m3_pfn_uncached)($a0)
    ori     $1, $zero, 1
    sllv    $1, $1, \pfn_reg
    and     $1, $t9, $1
    beqz    $1, 2f
    nop
    addiu   $sp, $sp, -16
    sw      $t0, 0($sp)
    sw      $t1, 4($sp)
    mfc0    $t0, $12
    li      $t1, -2
    and     $t1, $t0, $t1
    mtc0    $t1, $12
    nop
    nop
    srl     $a0, \pfn_reg, 5
    sll     $a0, $a0, 2
    lui     $t9, %hi(m3_pfn_uncached)
    addiu   $t9, $t9, %lo(m3_pfn_uncached)
    addu    $a0, $a0, $t9
    lw      $t9, 0($a0)
    ori     $t1, $zero, 1
    sllv    $t1, $t1, \pfn_reg
    nor     $t1, $t1, $zero
    and     $t9, $t9, $t1
    sw      $t9, 0($a0)
    sll     $a0, \pfn_reg, 12
    lui     $t9, 0x8000
    or      $a0, $a0, $t9
    addiu   $t9, $a0, 4096
1:
    cache   0x15, 0($a0)
    cache   0x17, 0($a0)
    addiu   $a0, $a0, 32
    bne     $a0, $t9, 1b
    nop
    sync
    mtc0    $t0, $12
    lw      $t0, 0($sp)
    lw      $t1, 4($sp)
    addiu   $sp, $sp, 16
2:
    lui     $a0, 0x8000
    sll     $t9, \pfn_reg, 12
    lui     $1, %hi(r14_pool_kseg0_resume)
    lw      $1, %lo(r14_pool_kseg0_resume)($1)
    jr      $1
    or      $1, $1, $zero
    .set pop
    .endm

    emit_pool_kseg0_reclaim nt4_pool_kseg0_reclaim_up, $a2
    emit_pool_kseg0_reclaim nt4_pool_kseg0_reclaim_mp, $a3
    .popsection

    /* Mask Bonito spurious IP3 and install IP2/IP6/IP7 handlers when HAL builds KPCR->IrqlMask. */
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
    sw      $t0, -4080($zero)
    lui     $t0, %hi(m2_ip6_dispatch)
    addiu   $t0, $t0, %lo(m2_ip6_dispatch)
    sw      $t0, -4064($zero)
    lw      $t0, -4060($zero)
    lui     $t1, %hi(m0_orig_ip7_handler)
    sw      $t0, %lo(m0_orig_ip7_handler)($t1)
    lui     $t0, %hi(m0_ip7_watchdog_dispatch)
    addiu   $t0, $t0, %lo(m0_ip7_watchdog_dispatch)
    sw      $t0, -4060($zero)
    lui     $t0, 0xbfe0
    li      $t1, 0xfffff7ff
    sw      $t1, 0x134($t0)
    sync
    lui     $t9, %hi(r17_hal_irq_resume)
    lw      $t9, %lo(r17_hal_irq_resume)($t9)
    jr      $t9
    nop

    .pushsection .pde.text,"ax",@progbits
    .globl m2_ip6_dispatch
    .ent m2_ip6_dispatch
m2_ip6_dispatch:
    addiu   $sp, $sp, -32
    sd      $ra, 24($sp)
    jal     m2_bonito_pci_pending
    nop
    bltz    $v0, 2f
    nop
    sw      $v0, 16($sp)
    sll     $t1, $v0, 2
    lw      $t0, -3964($t1)
    beqz    $t0, 1f
    nop
    lw      $t9, -28($t0)           /* NT 4.0 KINTERRUPT.DispatchAddress (+0x20 - 0x3c = -28) */
    jal     nt4_btb_jalr_r25
    addiu   $a0, $t0, -60           /* NT 4.0 KINTERRUPT base from DispatchCode (+0x3c = 60) */
    b       2f
    lw      $v0, 16($sp)
1:
    li      $v0, -1
2:
    ld      $ra, 24($sp)
    li      $t0, 3
    mtc0    $t0, $22
    sync
    jr      $ra
    addiu   $sp, $sp, 32
    .end m2_ip6_dispatch

    .globl m2_pic_dispatch
    .ent m2_pic_dispatch
m2_pic_dispatch:
    addiu   $sp, $sp, -32
    sd      $ra, 24($sp)
    jal     m2_pic_pending
    nop
    bltz    $v0, 2f
    nop
    sw      $v0, 16($sp)
    sll     $t1, $v0, 2
    lw      $t0, -3964($t1)
    beqz    $t0, 1f
    nop
    lw      $t9, -28($t0)           /* NT 4.0 KINTERRUPT.DispatchAddress (+0x20 - 0x3c = -28) */
    jal     nt4_btb_jalr_r25
    addiu   $a0, $t0, -60           /* NT 4.0 KINTERRUPT base from DispatchCode (+0x3c = 60) */
    jal     m2_pic_eoi
    lw      $a0, 16($sp)
    b       2f
    lw      $v0, 16($sp)
1:
    jal     m2_pic_eoi
    lw      $a0, 16($sp)
    li      $v0, -1
2:
    ld      $ra, 24($sp)
    li      $t0, 3
    mtc0    $t0, $22
    sync
    jr      $ra
    addiu   $sp, $sp, 32
    .end m2_pic_dispatch
    .popsection

    /* Backup IP3 mask at UP KiInitializeKernel epilogue (sp adj = 80 -> +16 = 96). */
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

    .pushsection .pde.text,"ax",@progbits
    /* Invoked from UP Phase1Initialization immediately BEFORE IoInitSystem loads Start=1 drivers
     * (i8042prt.sys, sm712.sys, etc.), after CmInitSystem1 has mounted CurrentControlSet. */
    .globl nt4_pre_ioinit_tramp
    .ent nt4_pre_ioinit_tramp
nt4_pre_ioinit_tramp:
    addiu   $sp, $sp, -32
    sd      $ra, 24($sp)
    sd      $a0, 16($sp)
    jal     nt4_configure_pre_ioinit_registry
    nop
    ld      $a0, 16($sp)
    ld      $ra, 24($sp)
    lui     $t9, %hi(r14_io_init_system)
    lw      $t9, %lo(r14_io_init_system)($t9)
    jr      $t9
    addiu   $sp, $sp, 32
    .end nt4_pre_ioinit_tramp

    /* Invoked from UP Phase1Initialization before smss.exe starts. */
    .globl nt4_phase1_sm712_tramp
    .ent nt4_phase1_sm712_tramp
nt4_phase1_sm712_tramp:
    addiu   $sp, $sp, -32
    sd      $ra, 24($sp)
    sd      $a0, 16($sp)
    sd      $a1, 8($sp)
    jal     nt4_ensure_sm712_display
    nop
    ld      $a1, 8($sp)
    ld      $a0, 16($sp)
    ld      $ra, 24($sp)
    lui     $t9, %hi(r14_rtl_append_unicode)
    lw      $t9, %lo(r14_rtl_append_unicode)($t9)
    jr      $t9
    addiu   $sp, $sp, 32
    .end nt4_phase1_sm712_tramp
    .popsection

    /* Mode 1 handoff: NT 4.0 OSLOADER.EXE `jalr $t2` ($10) at 0x806012d8. */
    .globl m0_os_kernel_handoff
    .ent m0_os_kernel_handoff
m0_os_kernel_handoff:
    addiu   $sp, $sp, -48
    sw      $ra, 44($sp)
    sw      $a0, 16($sp)
    sw      $a1, 20($sp)
    sw      $a2, 24($sp)
    sw      $a3, 28($sp)
    sw      $t2, 32($sp)
    sw      $t4, 36($sp)
    jal     m0_os_install
    nop
    beqz    $v0, pmon_native_done
    nop
    b       m0_finish_handoff
    nop
    .end m0_os_kernel_handoff

    /* Mode 2 handoff: NT 4.0 SETUPLDR `jalr $t4` ($12) at 0x80602ae4. */
    .globl m0_setup_kernel_handoff
    .ent m0_setup_kernel_handoff
m0_setup_kernel_handoff:
    addiu   $sp, $sp, -48
    sw      $ra, 44($sp)
    sw      $a0, 16($sp)
    sw      $a1, 20($sp)
    sw      $a2, 24($sp)
    sw      $a3, 28($sp)
    sw      $t2, 32($sp)
    sw      $t4, 36($sp)
    jal     m0_setup_install
    nop
    beqz    $v0, pmon_native_done
    nop

m0_finish_handoff:
    mfc0    $t0, $12
    sw      $t0, 40($sp)
    li      $t1, -2
    and     $t1, $t0, $t1
    mtc0    $t1, $12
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
    la      $t0, nt4_switch_k0_uncached
    b       3f
    nop
2:
    la      $t0, m3_switch_k0_cached
3:
    lui     $t1, 0x2000
    or      $t0, $t0, $t1
    jalr    $t0
    nop
    lw      $t0, 40($sp)
    mtc0    $t0, $12
    nop
    nop
    nop

    lw      $a0, 16($sp)
    lw      $a1, 20($sp)
    lw      $a2, 24($sp)
    lw      $a3, 28($sp)
    lw      $t2, 32($sp)
    lw      $t4, 36($sp)
    lw      $ra, 44($sp)
    lui     $t0, %hi(m0_boot_mode)
    lw      $t0, %lo(m0_boot_mode)($t0)
    li      $t1, 1
    beq     $t0, $t1, 1f
    nop
    jr      $t4
    addiu   $sp, $sp, 48
1:
    jr      $t2
    addiu   $sp, $sp, 48
    .end m0_setup_kernel_handoff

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
    .globl m0_ip7_reg_save
m0_ip7_reg_save: .space 256
    .balign 32
    .globl m0_bugcheck_save
m0_bugcheck_save: .space 64
    .balign 32
    .globl m0_ip7_stack
m0_ip7_stack: .space 2048
    .globl m0_ip7_stack_top
m0_ip7_stack_top:
    .balign 32
    .globl m3_pfn_uncached
m3_pfn_uncached: .space 8192
    .balign 32
clean_native_general_saved_k1: .space 4
clean_native_refill_pte: .space 4
clean_native_refill_outer_cause: .space 4
clean_native_general_pending_cause: .space 4
    .section .bss.stack,"aw",@nobits
    .balign 16
    .globl arc_ecoff_stack_bottom
arc_ecoff_stack_bottom:
    .space 65536
    .globl arc_ecoff_stack_top
arc_ecoff_stack_top:
