    .text
    .set noreorder
    .globl arc_nt_2f_dispatch
    .ent arc_nt_2f_dispatch
arc_nt_2f_dispatch:
    lbu     $t0, 16($sp)             /* FirstChance, the original fifth argument. */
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
    /* Original KiDispatchException minus the patched JAL's return address. */
    lui     $t9, 1
#ifdef ARC_NT_SETUP_2F
    ori     $t9, $t9, 0x0e24
#else
    ori     $t9, $t9, 0x0d88
#endif
    addu    $t9, $t9, $ra
    jr      $t9
    nop
2:
    jr      $ra
    nop
    .end arc_nt_2f_dispatch
