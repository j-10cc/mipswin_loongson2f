#ifndef LOONGSON_PMON_NATIVE_H
#define LOONGSON_PMON_NATIVE_H

#include <stdint.h>

struct arc_fat_file_system;

enum { PMON_WS_REPORT = 165, PMON_NATIVE_WORDS = PMON_WS_REPORT + 9 };
#define PMON_NATIVE_MAGIC 0x3839524eu   /* NR98 */
#define PMON_NATIVE_DONE 0x444f4e45u

enum pmon_native_stage {
    PMON_NATIVE_D_CACHE = 1,
    PMON_NATIVE_I_CACHE = 2,
    PMON_NATIVE_CACHE_READY = 3,
    PMON_NATIVE_LOADER_ENTRY = 4,
    PMON_NATIVE_HAL_FIXUP = 5,
    PMON_NATIVE_RESULT = 6,
};

enum pmon_native_trace_event {
    PMON_TRACE_ENTRY,
    PMON_TRACE_MEMORY,
    PMON_TRACE_DISK_READ,
    PMON_TRACE_DISK_OK,
    PMON_TRACE_HAL,
    PMON_TRACE_FLUSH,
    PMON_TRACE_FLUSH_OK,
    PMON_TRACE_KERNEL,
    PMON_TRACE_MISSING,
    PMON_TRACE_KERNEL_INIT,
    PMON_TRACE_KERNEL_PCR,
    PMON_TRACE_HAL_PROCESSOR,
    PMON_TRACE_HAL_PHASE0,
    PMON_TRACE_HAL_PHASE1,
    PMON_TRACE_PATCH_MISMATCH,
    PMON_TRACE_HAL_LLADDR,
    PMON_TRACE_HAL_RAM_SCRATCH,
    PMON_TRACE_HAL_VECTOR_BAD,
    PMON_TRACE_HAL_SCRATCH_BAD,
    PMON_TRACE_HAL_IRQ_SETUP,
    PMON_TRACE_HAL_PHASE0_OK,
    PMON_TRACE_HAL_PHASE1_OK,
    PMON_TRACE_HAL_RETURN_BAD,
    PMON_TRACE_NT_PHASE0_NEXT,
    PMON_TRACE_NLS_MAP,
    PMON_TRACE_NLS_COPY,
    PMON_TRACE_NLS_PDE,
    PMON_TRACE_NLS_OK,
    PMON_TRACE_BUGCHECK,
    PMON_TRACE_HAL_MISSING,
    PMON_TRACE_NT_PHASE0_INIT,
    PMON_TRACE_NT_PHASE1_NEXT,
};

volatile uint32_t *pmon_native_report(void);
void pmon_native_trace(enum pmon_native_trace_event event, uint32_t detail);
void pmon_native_sweep_data(void);
#ifdef PMON_CACHE_PUBLISH
void pmon_cache_complete_handoff(unsigned bit);
static inline void pmon_2f_publish_line(const volatile uint32_t *line)
{
    __asm__ volatile("sync\n\tcache 0x15,0(%0)\n\tsync\n\tcache 0x17,0(%0)\n\tsync"
                     :: "r"(line) : "memory");
}
#endif
void pmon_native_sweep_instruction(void);
int pmon_native_check_source(struct arc_fat_file_system *files);
int32_t pmon_native_sector_read(void *context, uint32_t lba, uint8_t *sector);
int pmon_native_status_at_load(uint32_t start, uint32_t end, uint32_t entry,
                               uint32_t pages);
#endif
