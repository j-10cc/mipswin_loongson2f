    .section .text,"ax",@progbits
    .set noreorder
    .globl arc_nt_missing_vectors
arc_nt_missing_vectors:
    .set offset, 0
    .rept 37
    b       arc_nt_missing_stop
    ori     $k0, $zero, offset
    .set offset, offset + 4
    .endr
    .globl arc_nt_missing_stop
arc_nt_missing_stop:
#ifdef ARC_PMON_NATIVE
    addiu   $sp,$sp,-24
    jal     pmon_native_mark_missing_vector
    move    $a0,$k0
1:  b       1b
    nop
#else
    b       arc_nt_missing_stop
    nop
#endif
