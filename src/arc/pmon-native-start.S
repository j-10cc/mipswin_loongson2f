    .set noreorder
    .section .text.entry,"ax",@progbits
    .globl _start
    .ent _start
_start:
    move    $t0,$sp
    la      $sp,pmon_native_stack_top
    addiu   $sp,$sp,-32
    sw      $t0,24($sp)
    sw      $ra,28($sp)
    move    $a1,$a3
    jal     pmon_native_main
    move    $a0,$a2
    lw      $ra,28($sp)
    lw      $sp,24($sp)
    b       pmon_native_done
    nop
    .end _start

    .section .text.done,"ax",@progbits
    .globl pmon_native_done
pmon_native_done:
    b       pmon_native_done
    nop

    .section .bss.stack,"aw",@nobits
    .balign 16
    .space 8192
pmon_native_stack_top:
