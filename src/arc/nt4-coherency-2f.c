/* Loongson-2F user-mode sign-crossing recovery (0x7ffff4a8 TEB and 0x7fffe000 SharedUserData)
 * adapted for Windows NT 4.0 MIPS 64-bit KTRAP_FRAME (XIntZero..XIntRa at +0xe0, Fir at +0x1f4).
 * Note: Native NT 4.0 binaries already load 0x7ffff000/0x7fffe000 without sign-crossing, so this
 * handler provides seamless backward compatibility for older NT 3.x MIPS applications on NT 4.0.
 */
#include <stdbool.h>
#include <stdint.h>
#include "nt4-kernel-offsets-generated.h"

enum {
    EXCEPTION_MISALIGNMENT = 0x80000002u,
    TEB_USER_ADDRESS       = 0x7ffff4a8u,
    SHARED_USER_PAGE       = 0x7fffe000u,
};

uint32_t arc_nt_2f_teb_reads;
uint32_t arc_nt_2f_shared_reads;
uint32_t arc_nt_2f_delay_slots;

static int64_t *xint_slot(uint32_t *trap, uint32_t reg)
{
    if ((reg >= 1u && reg <= 25u) || (reg >= 28u && reg <= 31u))
        return (int64_t *)(void *)((uint8_t *)trap + NT4_TRAP_XINT_BASE + reg * 8u);
    return 0;
}

static bool read_full_register(uint32_t *trap, uint32_t reg, uint32_t *value)
{
    if (reg == 0u) {
        *value = 0u;
        return true;
    }
    const int64_t *slot = xint_slot(trap, reg);
    if (!slot)
        return false;
    *value = (uint32_t)(*slot);
    return true;
}

static void write_full_register(int64_t *slot, uint32_t value)
{
    /* Sign-extend 32-bit canonical value into 64-bit XInt slot restored via `ld`. */
    *slot = (int64_t)(int32_t)value;
}

static bool user_instruction(uint32_t pc)
{
    return pc >= 4u && pc < 0x80000000u && !(pc & 3u);
}

static bool read_user_value(uint32_t address, uint32_t opcode, uint32_t *value)
{
    switch (opcode) {
    case 0x20u:
        __asm__ volatile("lb %0,0(%1)" : "=r"(*value) : "r"(address) : "memory");
        return true;
    case 0x21u:
        if (address & 1u)
            return false;
        __asm__ volatile("lh %0,0(%1)" : "=r"(*value) : "r"(address) : "memory");
        return true;
    case 0x23u:
        if (address & 3u)
            return false;
        __asm__ volatile("lw %0,0(%1)" : "=r"(*value) : "r"(address) : "memory");
        return true;
    case 0x24u:
        __asm__ volatile("lbu %0,0(%1)" : "=r"(*value) : "r"(address) : "memory");
        return true;
    case 0x25u:
        if (address & 1u)
            return false;
        __asm__ volatile("lhu %0,0(%1)" : "=r"(*value) : "r"(address) : "memory");
        return true;
    }
    return false;
}

bool arc_nt_2f_recover(const uint32_t *record, uint32_t *exception, uint32_t *trap, uint32_t mode)
{
    (void)exception;
    if (mode != 1u || record[0] != EXCEPTION_MISALIGNMENT || record[1] || record[4] != 2u || record[5] != 0u)
        return false;
    const uint32_t address = record[6];
    if (address != TEB_USER_ADDRESS && (address & 0xfffff000u) != SHARED_USER_PAGE)
        return false;
    const uint32_t pc = record[3];
    const uint32_t fir = trap[NT4_TRAP_FIR / 4u];
    const bool delay_slot = fir != pc;
    if (!user_instruction(pc) || fir != pc - (delay_slot ? 4u : 0u))
        return false;

    const uint32_t instruction = *(volatile const uint32_t *)(uintptr_t)pc;
    const uint32_t opcode = instruction >> 26;
    if (0x80000000u + (uint32_t)(int32_t)(int16_t)instruction != address ||
        (address == TEB_USER_ADDRESS && opcode != 0x23u))
        return false;

    uint32_t src_val = 0u;
    const uint32_t dst_reg = (instruction >> 16) & 31u;
    int64_t *destination = xint_slot(trap, dst_reg);
    if (!read_full_register(trap, (instruction >> 21) & 31u, &src_val) || !destination || src_val != 0x80000000u)
        return false;

    uint32_t resume = pc + 4u;
    uint32_t link_reg = 0u;
    if (delay_slot) {
        const uint32_t branch = *(volatile const uint32_t *)(uintptr_t)(pc - 4u);
        const uint32_t op = branch >> 26;
        const uint32_t rs = (branch >> 21) & 31u;
        const uint32_t rt = (branch >> 16) & 31u;
        uint32_t left = 0u, right = 0u;
        bool is_branch = false, taken = false;

        if (op == 2u || op == 3u) {
            resume = (pc & 0xf0000000u) | ((branch & 0x03ffffffu) << 2);
            if (op == 3u)
                link_reg = 31u;
        } else if (op == 0u && ((branch & 63u) == 8u || (branch & 63u) == 9u)) {
            const uint32_t rd = (branch >> 11) & 31u;
            if (((branch & 63u) == 9u && rd == rs) || !read_full_register(trap, rs, &resume))
                return false;
            if ((branch & 63u) == 9u)
                link_reg = rd;
        } else if (op == 4u || op == 5u) {
            if (!read_full_register(trap, rs, &left) || !read_full_register(trap, rt, &right))
                return false;
            is_branch = true;
            taken = (left == right) == (op == 4u);
        } else if (op == 0x14u || op == 0x15u || op == 0x16u || op == 0x17u) {
            is_branch = true;
            taken = true;
        } else if (op == 6u || op == 7u) {
            if (!read_full_register(trap, rs, &left))
                return false;
            is_branch = true;
            taken = op == 6u ? ((int32_t)left <= 0) : ((int32_t)left > 0);
        } else if (op == 1u) {
            if ((rt & ~0x13u) || ((rt & 0x10u) && rs == 31u) || !read_full_register(trap, rs, &left))
                return false;
            is_branch = true;
            taken = (rt & 2u) ? true : ((rt & 1u) ? ((int32_t)left >= 0) : ((int32_t)left < 0));
            if (rt & 0x10u)
                link_reg = 31u;
        } else {
            return false;
        }
        if (is_branch && taken)
            resume = pc + (uint32_t)((int32_t)(int16_t)branch * 4);
    }
    if (!user_instruction(resume))
        return false;

    uint32_t value;
    if (!read_user_value(address, opcode, &value))
        return false;
    if (link_reg && link_reg != dst_reg) {
        int64_t *link_slot = xint_slot(trap, link_reg);
        if (!link_slot)
            return false;
        write_full_register(link_slot, pc + 4u);
    }
    write_full_register(destination, value);
    trap[NT4_TRAP_FIR / 4u] = resume;
    if (address == TEB_USER_ADDRESS)
        ++arc_nt_2f_teb_reads;
    else
        ++arc_nt_2f_shared_reads;
    if (delay_slot)
        ++arc_nt_2f_delay_slots;
    return true;
}
