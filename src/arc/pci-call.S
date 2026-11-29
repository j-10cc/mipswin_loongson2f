    .set noreorder
    .text
    .globl pmon_pci_read32
    .ent pmon_pci_read32
pmon_pci_read32:
    addiu   $sp, $sp, -48
    sw      $gp, 40($sp)
    sw      $ra, 44($sp)
    li      $gp, 0x800bd8e0
    li      $t9, 0x80075090
    jalr    $t9                   # O64 outgoing slots at 0..31(sp).
    nop
    dsll32  $v0, $v0, 0           # Discard the O64 return's high word.
    dsra32  $v0, $v0, 0           # Sign-extend the low word for the O32 caller.
    lw      $gp, 40($sp)
    lw      $ra, 44($sp)
    jr      $ra
    addiu   $sp, $sp, 48
    .end pmon_pci_read32
