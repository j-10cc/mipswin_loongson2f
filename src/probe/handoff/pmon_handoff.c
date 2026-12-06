#include "pmon_handoff.h"

#define KSEG0_START UINT32_C(0x80000000)
#define KSEG1_END UINT32_C(0xc0000000)
#define DIRECT_MAP_SIZE UINT32_C(0x20000000)
#define DIRECT_MAP_MASK (DIRECT_MAP_SIZE - 1u)
#define PMON_POINTER_SIZE 4u

_Static_assert(PMON_ARGV_LIMIT <= PMON_ENVP_LIMIT, "offset array too small");
_Static_assert(PMON_STRING_POOL <= UINT16_MAX, "string offsets too narrow");

static enum pmon_status read_at(const struct pmon_memory *memory, uint32_t base,
                                uint32_t offset, uint8_t *data, uint32_t length)
{
    uint32_t physical = base & DIRECT_MAP_MASK;
    uint32_t available;

    if (base < KSEG0_START || base >= KSEG1_END ||
        physical < memory->phys_start || physical >= memory->phys_end)
        return PMON_BAD_ADDRESS;

    available = memory->phys_end - physical;
    if (offset > available || length > available - offset)
        return PMON_BAD_ADDRESS;

    if (!memory->read(memory->context, base + offset, data, length))
        return PMON_READ_FAILED;

    return PMON_OK;
}

static enum pmon_status read_pointer(const struct pmon_memory *memory, uint32_t vector,
                                     uint32_t index, uint32_t *pointer)
{
    uint8_t word[PMON_POINTER_SIZE];
    enum pmon_status status =
        read_at(memory, vector, index * PMON_POINTER_SIZE, word, sizeof(word));

    if (status == PMON_OK) {
        *pointer = (uint32_t)word[0] | ((uint32_t)word[1] << 8) |
            ((uint32_t)word[2] << 16) | ((uint32_t)word[3] << 24);
    }
    return status;
}

static enum pmon_status copy_string(const struct pmon_memory *memory, uint32_t pointer,
                                    struct pmon_strings *out, size_t *used)
{
    for (uint32_t i = 0; i < PMON_STRING_LIMIT; ++i) {
        uint8_t byte;
        enum pmon_status status;

        if (*used == PMON_STRING_POOL)
            return PMON_POOL_FULL;

        status = read_at(memory, pointer, i, &byte, 1);
        if (status != PMON_OK)
            return status;

        ((unsigned char *)out->bytes)[(*used)++] = byte;
        if (byte == 0)
            return PMON_OK;
    }
    return PMON_STRING_TOO_LONG;
}

static enum pmon_status read_list(const struct pmon_memory *memory, uint32_t vector,
                                  uint32_t limit, bool counted, struct pmon_strings *out)
{
    size_t used = 0;

    if (out == NULL)
        return PMON_INVALID_ARGUMENT;

    out->count = 0;
    out->used = 0;

    if (memory == NULL || memory->read == NULL || memory->phys_start >= memory->phys_end ||
        memory->phys_end > DIRECT_MAP_SIZE)
        return PMON_INVALID_ARGUMENT;

    if (counted && limit > PMON_ARGV_LIMIT)
        return PMON_COUNT_LIMIT;

    if (vector == 0)
        return counted && limit != 0 ? PMON_BAD_ADDRESS : PMON_OK;

    if ((vector & (PMON_POINTER_SIZE - 1)) != 0)
        return PMON_BAD_ALIGNMENT;

    for (uint32_t i = 0; i <= limit; ++i) {
        uint32_t pointer;
        enum pmon_status status = read_pointer(memory, vector, i, &pointer);

        if (status != PMON_OK)
            return status;

        if (pointer == 0) {
            if (counted && i != limit)
                return PMON_EARLY_TERMINATOR;
            out->count = i;
            out->used = used;
            return PMON_OK;
        }

        if (i == limit)
            return PMON_LIST_LIMIT;

        out->offsets[i] = (uint16_t)used;
        status = copy_string(memory, pointer, out, &used);
        if (status != PMON_OK)
            return status;
    }

    return PMON_LIST_LIMIT;
}

enum pmon_status pmon_read_argv(const struct pmon_memory *memory, uint32_t argc,
                              uint32_t argv, struct pmon_strings *out)
{
    return read_list(memory, argv, argc, true, out);
}

enum pmon_status pmon_read_envp(const struct pmon_memory *memory, uint32_t envp,
                              struct pmon_strings *out)
{
    return read_list(memory, envp, PMON_ENVP_LIMIT, false, out);
}

const char *pmon_string_at(const struct pmon_strings *strings, size_t index)
{
    if (strings == NULL || index >= strings->count)
        return NULL;
    return strings->bytes + strings->offsets[index];
}

uint32_t pmon_environment_number(const struct pmon_strings *strings, const char *key)
{
    for (size_t i = 0; i < strings->count; ++i) {
        const char *name = key;
        const char *value = pmon_string_at(strings, i);
        while (*name && *name == *value) {
            ++name;
            ++value;
        }
        if (*name || *value != '=')
            continue;

        uint32_t number = 0;
        ++value;
        if (!*value)
            return UINT32_MAX;
        for (; *value; ++value) {
            const uint32_t digit = (uint32_t)(unsigned char)*value - '0';
            if (digit > 9 || number > (UINT32_MAX - digit) / 10)
                return UINT32_MAX;
            number = number * 10 + digit;
        }
        return number;
    }
    return UINT32_MAX;
}
