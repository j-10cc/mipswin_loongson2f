/* Stage 4 R9: Loongson-2F entry/vector assembly with global CCA=2 (Uncached).
 * Replaces pmon-clean-entry.o in the R9 build without modifying frozen files.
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

    .globl pmon_native_general_vector
pmon_native_general_vector:
    save_general_k1
    j       0x80000188
    mfc0    $k0,$13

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

    .globl pmon_native_refill_save_pte
pmon_native_refill_save_pte:
    lui     $k1,%hi(clean_native_refill_pte)
    sw      $k0,%lo(clean_native_refill_pte)($k1)
    mfc0    $k0,$13
    sw      $k0,%lo(clean_native_refill_outer_cause)($k1)
    sync
    lw      $k0,%lo(clean_native_refill_pte)($k1)
    mfc0    $k1,$8
    lw      $k1,0($k0)
    j       0x80000024
    nop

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

    clear_refill_pte pmon_native_refill_clear_fast, 0x80000044
    clear_refill_pte pmon_native_refill_clear_nested, 0x800001d8

    .globl pmon_native_refill_clear_general
pmon_native_refill_clear_general:
    lui     $k0,%hi(clean_native_refill_pte)
    sw      $zero,%lo(clean_native_refill_pte)($k0)
    sync
    j       0x80000218
    mfc0    $k0,$14

    .macro normalize_entrylo reg
    /* 1. Clear EntryLo[63:30] (Loongson-2F PA[36] quirk).
     * 2. Clear bit 3 (0x08): converts C=3 (011, Cached WB) to C=2 (010, Uncached),
     *    while leaving C=2 (010, Uncached MMIO) and C=0 (000, invalid) unchanged.
     *    Uses only $k0, preserving $k1 and all other GPRs. */
    dmfc0   $k0,$\reg
    dsll    $k0,$k0,34
    dsrl    $k0,$k0,34
    ori     $k0,$k0,8
    xori    $k0,$k0,8
    dmtc0   $k0,$\reg
    .endm

    .macro write_tlb_and_flush_itlb name, operation, resume
    .globl \name
\name:
    normalize_entrylo 2
    normalize_entrylo 3
    \operation
    li      $k0,4                 /* CP0 Diagnostic.DiagI */
    mtc0    $k0,$22
    j       \resume
    nop
    .endm

    .pushsection .pde.text,"ax",@progbits
    write_tlb_and_flush_itlb pmon_native_tlb_fixed_803b53f8, tlbwi, 0x803b5400
    write_tlb_and_flush_itlb pmon_native_tlb_fixed_803c0c48, tlbwi, 0x803c0c50
    write_tlb_and_flush_itlb pmon_native_tlb_fixed_803d322c, tlbwi, 0x803d3234
    write_tlb_and_flush_itlb pmon_native_tlb_fixed_803d43cc, tlbwi, 0x803d43d4
    write_tlb_and_flush_itlb pmon_native_tlb_fixed_803d4438, tlbwi, 0x803d4440
    write_tlb_and_flush_itlb pmon_native_tlb_fixed_803d5494, tlbwi, 0x803d549c

    .globl r9_sync_only
r9_sync_only:
    sync
    jr      $ra
    nop

    /* Executed via KSEG1 alias (va | 0x20000000) with IRQs masked and L1/L2
     * already swept. Switches CP0 Config.K0 to 2 (Uncached) and normalizes
     * every existing JTLB entry's EntryLo0/1 to CCA=2. */
    .globl r9_switch_k0_uncached
r9_switch_k0_uncached:
    mfc0    $t0,$16
    ori     $t0,$t0,7
    xori    $t0,$t0,7
    ori     $t0,$t0,2
    mtc0    $t0,$16
    sync
    nop
    nop
    nop
    nop

    /* Normalize all existing JTLB slots (0..clean_tlb_slots-1). */
    lui     $t3,%hi(clean_tlb_slots)
    lw      $t3,%lo(clean_tlb_slots)($t3)
    move    $t2,$zero
    mfc0    $t4,$0
    dmfc0   $t5,$10
    mfc0    $t6,$5
    dmfc0   $t7,$2
    dmfc0   $t8,$3
1:
    sltu    $t9,$t2,$t3
    beqz    $t9,2f
    nop
    mtc0    $t2,$0
    nop
    nop
    tlbr
    nop
    nop
    normalize_entrylo 2
    normalize_entrylo 3
    nop
    nop
    tlbwi
    b       1b
    addiu   $t2,$t2,1
2:
    li      $t9,4                 /* CP0 Diagnostic.DiagI */
    mtc0    $t9,$22
    mtc0    $t4,$0
    dmtc0   $t5,$10
    mtc0    $t6,$5
    dmtc0   $t7,$2
    dmtc0   $t8,$3
    sync
    nop
    nop
    jr      $ra
    nop
    .popsection

    write_tlb_and_flush_itlb pmon_native_tlb_fixed_803b5430, tlbwi, 0x803b5438
    write_tlb_and_flush_itlb pmon_native_tlb_fixed_803bf228, tlbwi, 0x803bf230
    write_tlb_and_flush_itlb pmon_native_tlb_fixed_803c6ee0, tlbwi, 0x803c6ee8
    write_tlb_and_flush_itlb pmon_native_tlb_random_803c6ef4, tlbwr, 0x803c6efc
    write_tlb_and_flush_itlb pmon_native_tlb_refill_80000034, tlbwr, 0x8000003c
    write_tlb_and_flush_itlb pmon_native_tlb_refill_800001c8, tlbwr, 0x800001d0

    .globl pmon_native_flush_random_tlb
pmon_native_flush_random_tlb:
    mfc0    $k0,$6
    lui     $t3,%hi(clean_tlb_slots)
    b       3f
    lw      $t3,%lo(clean_tlb_slots)($t3)

    .globl pmon_native_flush_range_tlb
pmon_native_flush_range_tlb:
    move    $k0,$t0
3:
    mfc0    $t0,$12
    li      $t1,-2
    and     $t1,$t0,$t1
    mtc0    $t1,$12
    nop
    nop
    nop
    move    $t2,$k0
    mfc0    $t4,$0
    dmfc0   $t5,$10
    mfc0    $t6,$5
    dmfc0   $t7,$2
    dmfc0   $t8,$3
    mtc0    $zero,$5
    mtc0    $zero,$2
    mtc0    $zero,$3
1:
    sltu    $t9,$t2,$t3
    beqz    $t9,2f
    sll     $t9,$t2,13
    lui     $t1,0x9f80
    or      $t9,$t9,$t1
    dmtc0   $t9,$10
    mtc0    $t2,$0
    nop
    nop
    tlbwi
    b       1b
    addiu   $t2,$t2,1
2:
    li      $t9,4
    mtc0    $t9,$22
    mtc0    $t4,$0
    dmtc0   $t5,$10
    mtc0    $t6,$5
    dmtc0   $t7,$2
    dmtc0   $t8,$3
    mtc0    $t0,$12
    nop
    nop
    jr      $ra
    nop

    .section .text,"ax",@progbits
    .globl r9_uncached_kernel_handoff
    .ent r9_uncached_kernel_handoff
r9_uncached_kernel_handoff:
    addiu   $sp,$sp,-48
    sw      $ra,44($sp)
    sw      $a0,16($sp)
    sw      $a1,20($sp)
    sw      $a2,24($sp)
    sw      $a3,28($sp)
    sw      $t6,32($sp)
    sw      $t9,36($sp)
    jal     pmon_clean_install
    nop
    beqz    $v0,pmon_native_done
    nop

    /* Mask interrupts, retire ALL dirty L1+L2 lines and I-cache while K0=3,
     * then jump to KSEG1 to switch CP0 Config.K0=2 and normalize TLB entries. */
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
    la      $t0,r9_switch_k0_uncached
    lui     $t1,0x2000
    or      $t0,$t0,$t1           /* KSEG0 -> KSEG1 uncached alias */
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
    jr      $t6
    addiu   $sp,$sp,48
    .end r9_uncached_kernel_handoff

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

    .section .bss,"aw",@nobits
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
