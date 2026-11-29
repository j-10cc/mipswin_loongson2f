/* Extended Loongson-2F user-mode sign-crossing recovery (0x7ffff4a8 TEB and
 * 0x7fffe000 SharedUserData), covering full GPR slots ($gp/$sp/$fp/$ra) and
 * all MIPS branch/jump delay-slot opcodes without touching frozen qemu-nt-2f.c.
 */
#define arc_nt_2f_recover arc_nt_2f_recover_legacy
#include "qemu-nt-2f.c"
#undef arc_nt_2f_recover

static uint32_t *full_register_slot(uint32_t *exception, uint32_t *trap, uint32_t number)
{
    uint32_t *slot = register_slot(exception, trap, number);
    if (slot)
        return slot;
    /* Verified against NTKRNLMP 0x803c6ae8..0x803c6af4 (KiExceptionExit). */
    if (number >= 28 && number <= 30)
        return trap + 0xa4 / 4 + (number - 28);
    if (number == 31)
        return trap + 0x11c / 4;
    return 0;
}

static bool read_full_register(uint32_t *exception, uint32_t *trap, uint32_t number, uint32_t *value)
{
    if (!number) {
        *value = 0;
        return true;
    }
    const uint32_t *slot = full_register_slot(exception, trap, number);
    if (!slot)
        return false;
    *value = *slot;
    return true;
}

bool arc_nt_2f_recover(const uint32_t *record, uint32_t *exception, uint32_t *trap, uint32_t mode)
{
    if (mode != 1 || record[0] != EXCEPTION_MISALIGNMENT || record[1] || record[4] != 2 || record[5] != 0)
        return false;
    const uint32_t address = record[6];
    if (address != TEB_USER_ADDRESS && (address & 0xfffff000u) != SHARED_USER_PAGE)
        return false;
    const uint32_t pc = record[3];
    const bool delay_slot = trap[TRAP_FIR] != pc;
    if (!user_instruction(pc) || trap[TRAP_FIR] != pc - (delay_slot ? 4u : 0u))
        return false;

    const uint32_t instruction = *(volatile const uint32_t *)pc;
    const uint32_t opcode = instruction >> 26;
    if (0x80000000u + (uint32_t)(int32_t)(int16_t)instruction != address ||
        (address == TEB_USER_ADDRESS && opcode != 0x23))
        return false;
    const uint32_t dst_reg = (instruction >> 16) & 31u;
    const uint32_t *source = full_register_slot(exception, trap, (instruction >> 21) & 31u);
    uint32_t *destination = full_register_slot(exception, trap, dst_reg);
    if (!source || !destination || *source != 0x80000000u)
        return false;

    uint32_t resume = pc + 4u;
    uint32_t link_reg = 0;
    if (delay_slot) {
        const uint32_t branch = *(volatile const uint32_t *)(pc - 4u);
        const uint32_t op = branch >> 26;
        const uint32_t rs = (branch >> 21) & 31u;
        const uint32_t rt = (branch >> 16) & 31u;
        uint32_t left = 0, right = 0;
        bool is_branch = false, taken = false;

        if (op == 2 || op == 3) {
            resume = (pc & 0xf0000000u) | ((branch & 0x03ffffffu) << 2);
            if (op == 3)
                link_reg = 31;
        } else if (op == 0 && ((branch & 63u) == 8u || (branch & 63u) == 9u)) {
            const uint32_t rd = (branch >> 11) & 31u;
            if (((branch & 63u) == 9u && rd == rs) || !read_full_register(exception, trap, rs, &resume))
                return false;
            if ((branch & 63u) == 9u)
                link_reg = rd;
        } else if (op == 4 || op == 5) {
            if (!read_full_register(exception, trap, rs, &left) ||
                !read_full_register(exception, trap, rt, &right))
                return false;
            is_branch = true;
            taken = (left == right) == (op == 4);
        } else if (op == 0x14 || op == 0x15 || op == 0x16 || op == 0x17) {
            is_branch = true;
            taken = true;
        } else if (op == 6 || op == 7) {
            if (!read_full_register(exception, trap, rs, &left))
                return false;
            is_branch = true;
            taken = op == 6 ? ((int32_t)left <= 0) : ((int32_t)left > 0);
        } else if (op == 1) {
            if ((rt & ~0x13u) || ((rt & 0x10u) && rs == 31) ||
                !read_full_register(exception, trap, rs, &left))
                return false;
            is_branch = true;
            taken = (rt & 2u) ? true : ((rt & 1u) ? ((int32_t)left >= 0) : ((int32_t)left < 0));
            if (rt & 0x10u)
                link_reg = 31;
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
        uint32_t *link_slot = full_register_slot(exception, trap, link_reg);
        if (!link_slot)
            return false;
        *link_slot = pc + 4u;
    }
    *destination = value;
    trap[TRAP_FIR] = resume;
    if (address == TEB_USER_ADDRESS)
        ++arc_nt_2f_teb_reads;
    else
        ++arc_nt_2f_shared_reads;
    if (delay_slot)
        ++arc_nt_2f_delay_slots;
    return true;
}
