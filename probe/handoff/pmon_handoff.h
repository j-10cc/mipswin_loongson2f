#ifndef PMON_HANDOFF_H
#define PMON_HANDOFF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PMON_ARGV_LIMIT 32u
#define PMON_ENVP_LIMIT 64u
#define PMON_STRING_LIMIT 256u   /* Including the terminating NUL. */
#define PMON_STRING_POOL 2048u   /* Capacity of one independently decoded list. */

enum pmon_status {
    PMON_OK,
    PMON_INVALID_ARGUMENT,
    PMON_COUNT_LIMIT,
    PMON_BAD_ALIGNMENT,
    PMON_BAD_ADDRESS,
    PMON_READ_FAILED,
    PMON_EARLY_TERMINATOR,
    PMON_LIST_LIMIT,
    PMON_STRING_TOO_LONG,
    PMON_POOL_FULL
};

struct pmon_memory {
    /* Known readable physical RAM, as a half-open interval. */
    uint32_t phys_start;
    uint32_t phys_end;

    /* Read exactly length bytes or return false. The virtual alias is preserved. */
    bool (*read)(void *context, uint32_t address, uint8_t *destination, size_t length);
    void *context;
};

struct pmon_strings {
    size_t count;
    size_t used;
    uint16_t offsets[PMON_ENVP_LIMIT];
    char bytes[PMON_STRING_POOL];
};

/* A failed decode reports count=used=0. The scratch bytes may have been changed. */
enum pmon_status pmon_read_argv(const struct pmon_memory *memory, uint32_t argc,
                              uint32_t argv, struct pmon_strings *out);
enum pmon_status pmon_read_envp(const struct pmon_memory *memory, uint32_t envp,
                              struct pmon_strings *out);

const char *pmon_string_at(const struct pmon_strings *strings, size_t index);

/* Get a decimal environment value. UINT32_MAX also denotes absent or invalid. */
uint32_t pmon_environment_number(const struct pmon_strings *strings, const char *key);

#endif
