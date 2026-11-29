/* QEMU compatibility for the pinned NT 3.51 text-setup and installed kernels. */
#include <stdbool.h>
#include <stdint.h>

enum {
    LOADER_BLOCK_POINTER = 0x80640ea4,
#ifdef ARC_NT_SETUP_2F
    KERNEL_LOADED_SIZE = 0x106000,
    KERNEL_EXCEPTION_CALL = 0xbd5ac,
    KERNEL_EXCEPTION_DISPATCH = 0xce3d8,
    KERNEL_TIMESTAMP = 0x317668f0,
    KERNEL_ENTRY = 0x7ae58,
    KERNEL_CHECKSUM = 0x1231d2,
#else
    KERNEL_LOADED_SIZE = 0x103000,
    KERNEL_EXCEPTION_CALL = 0xbb9ec,
    KERNEL_EXCEPTION_DISPATCH = 0xcc77c,
    KERNEL_TIMESTAMP = 0x317668da,
    KERNEL_ENTRY = 0x86d68,
    KERNEL_CHECKSUM = 0x12228d,
#endif
    TRAP_FIR = 0xbc / 4,
    EXCEPTION_MISALIGNMENT = 0x80000002,
    TEB_USER_ADDRESS = 0x7ffff4a8,
    SHARED_USER_PAGE = 0x7fffe000,
};

extern void arc_nt_2f_dispatch(void);

static bool guest_span(uint32_t base, uint32_t size)
{
    return base >= 0x80300000u && base < 0x84000000u && !(base & 3u) && size <= 0x84000000u - base;
}

bool arc_nt_2f_install(void)
{
    uint32_t prid;
    __asm__ volatile("mfc0 %0,$15" : "=r"(prid));
    if (prid != 0x6303)
        return false;

#ifdef ARC_NT_SETUP_2F
    /* The fixed setup source loads NTKRNLMP at this address. Verify the
       relocated PE header and exception call below before installing. */
    const uint32_t base = 0x80312000u;
#else
    const uint32_t loader = *(volatile const uint32_t *)LOADER_BLOCK_POINTER;
    if (!guest_span(loader, 4))
        return false;
    const uint32_t module = *(const uint32_t *)loader;
    if (!guest_span(module, 0x20))
        return false;
    const uint32_t base = *(const uint32_t *)(module + 0x18);
#endif
    if (!guest_span(base, KERNEL_LOADED_SIZE) || *(const uint16_t *)base != 0x5a4d)
        return false;

    const uint32_t pe_offset = *(const uint32_t *)(base + 0x3c);
    if (pe_offset > 0x200 || pe_offset < 0x40 || (pe_offset & 3u))
        return false;
    const uint32_t *pe = (const uint32_t *)(base + pe_offset);
    /* OSLOADER trims the relocated image, so this size is from RAM. */
    if (pe[0] != 0x00004550 || (pe[1] & 0xffffu) != 0x0166 || pe[2] != KERNEL_TIMESTAMP ||
        pe[10] != KERNEL_ENTRY || pe[20] != KERNEL_LOADED_SIZE || pe[22] != KERNEL_CHECKSUM)
        return false;

    /* The call and its delay slot belong to the normal user exception path. */
    volatile uint32_t *call = (volatile uint32_t *)(base + KERNEL_EXCEPTION_CALL);
    const uint32_t original = 0x0c000000u | (((base + KERNEL_EXCEPTION_DISPATCH) >> 2) & 0x03ffffffu);
    const uint32_t replacement = 0x0c000000u | (((uintptr_t)arc_nt_2f_dispatch >> 2) & 0x03ffffffu);
    if (call[-1] != 0x03c03025u || call[1] != 0xafa80010u || (*call != original && *call != replacement))
        return false;
    *call = replacement;
#ifdef ARC_PMON_SETUP
    __asm__ volatile("cache 0x15,0(%0)\n\tsync\n\tcache 0,0(%0)\n\tsync" :: "r"(call) : "memory");
#else
    __asm__ volatile("cache 0x15,0(%0)\n\tsync\n\tcache 0x10,0(%0)\n\tsync" :: "r"(call) : "memory");
#endif
    return true;
}

/* NT saves volatile GPRs in KTRAP_FRAME and s0-s7 in KEXCEPTION_FRAME. */
static uint32_t *register_slot(uint32_t *exception, uint32_t *trap, uint32_t number)
{
    if (number > 0 && number < 16)
        return trap + 0x60 / 4 + (number - 1);
    if (number >= 16 && number < 24)
        return exception + 0x50 / 4 + (number - 16);
    if (number == 24 || number == 25)
        return trap + 0x9c / 4 + (number - 24);
    return 0;
}

static bool read_register(uint32_t *exception, uint32_t *trap, uint32_t number, uint32_t *value)
{
    if (!number) {
        *value = 0;
        return true;
    }
    const uint32_t *slot = register_slot(exception, trap, number);
    if (!slot)
        return false;
    *value = *slot;
    return true;
}

static bool user_instruction(uint32_t pc)
{
    return pc >= 4 && pc < 0x80000000u && !(pc & 3u);
}

static bool read_user_value(uint32_t address, uint32_t opcode, uint32_t *value)
{
    /* Keep the canonical address in a register to avoid folding it into
       the sign-crossing instruction sequence being handled. */
    switch (opcode) {
    case 0x20:
        __asm__ volatile("lb %0,0(%1)" : "=r"(*value) : "r"(address) : "memory");
        return true;
    case 0x21:
        if (address & 1u)
            return false;
        __asm__ volatile("lh %0,0(%1)" : "=r"(*value) : "r"(address) : "memory");
        return true;
    case 0x23:
        if (address & 3u)
            return false;
        __asm__ volatile("lw %0,0(%1)" : "=r"(*value) : "r"(address) : "memory");
        return true;
    case 0x24:
        __asm__ volatile("lbu %0,0(%1)" : "=r"(*value) : "r"(address) : "memory");
        return true;
    case 0x25:
        if (address & 1u)
            return false;
        __asm__ volatile("lhu %0,0(%1)" : "=r"(*value) : "r"(address) : "memory");
        return true;
    }
    return false;
}

uint32_t arc_nt_2f_teb_reads;
uint32_t arc_nt_2f_shared_reads;
uint32_t arc_nt_2f_delay_slots;

bool arc_nt_2f_recover(const uint32_t *record, uint32_t *exception, uint32_t *trap, uint32_t mode)
{
    if (mode != 1 || record[0] != EXCEPTION_MISALIGNMENT || record[1] || record[4] != 2 || record[5] != 0)
        return false;
    const uint32_t address = record[6];
    if (address != TEB_USER_ADDRESS && (address & 0xfffff000u) != SHARED_USER_PAGE)
        return false;
    const uint32_t pc = record[3];
    /* NT records the faulting instruction address and the branch EPC separately.
       Nested traps can overwrite both live CP0 Cause and BadVAddr. */
    const bool delay_slot = trap[TRAP_FIR] != pc;
    if (!user_instruction(pc) || trap[TRAP_FIR] != pc - (delay_slot ? 4u : 0u))
        return false;

    const uint32_t instruction = *(volatile const uint32_t *)pc;
    const uint32_t opcode = instruction >> 26;
    if (0x80000000u + (uint32_t)(int32_t)(int16_t)instruction != address ||
        (address == TEB_USER_ADDRESS && opcode != 0x23))
        return false;
    const uint32_t *source = register_slot(exception, trap, (instruction >> 21) & 31u);
    uint32_t *destination = register_slot(exception, trap, (instruction >> 16) & 31u);
    if (!source || !destination || *source != 0x80000000u)
        return false;

    uint32_t resume = pc + 4u;
    if (delay_slot) {
        const uint32_t branch = *(volatile const uint32_t *)(pc - 4u);
        const uint32_t op = branch >> 26;
        bool taken;
        if (op == 0x14 || op == 0x15) {
            /* A likely branch runs its delay slot only when taken. */
            taken = true;
        } else if (op == 4 || op == 5) {
            uint32_t left, right;
            if (!read_register(exception, trap, (branch >> 21) & 31u, &left) ||
                !read_register(exception, trap, (branch >> 16) & 31u, &right))
                return false;
            taken = (left == right) == (op == 4);
        } else {
            return false;
        }
        if (taken)
            resume = pc + (uint32_t)((int32_t)(int16_t)branch * 4);
    }
    if (!user_instruction(resume))
        return false;

    uint32_t value;
    if (!read_user_value(address, opcode, &value))
        return false;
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
