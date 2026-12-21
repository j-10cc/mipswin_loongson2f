#ifndef ARC_SETUP_TARGET_H
#define ARC_SETUP_TARGET_H

#include <stdint.h>

/* NT351-R3: Strict post-mode-selection Setup SystemPartition evaluator.
 * Shared directly between src/arc/qemu.c and G2.6 host tests.
 *
 * Callbacks:
 *   has_sectors(ctx, n)   -> non-zero if partition(n) exists (1-based n in 1..max_parts)
 *   has_valid_tag(ctx, n) -> non-zero if partition(n)\NTDEST.TAG matches exact marker
 *   has_setupldr(ctx, n)  -> non-zero if partition(n)\SET899\SETUPLDR exists
 *
 * Returns 1-based target partition number, or 0 if ambiguous / missing.
 * NEVER consults OSLOADER.EXE so residual/duplicate loaders cannot steer Setup. */
static inline unsigned arc_eval_strict_setup_target(
    void *ctx, unsigned max_parts,
    int (*has_sectors)(void *ctx, unsigned n),
    int (*has_valid_tag)(void *ctx, unsigned n),
    int (*has_setupldr)(void *ctx, unsigned n))
{
    unsigned selected = 0u;
    unsigned part_count = 0u;
    for (unsigned n = 1u; n <= max_parts; ++n) {
        if (!has_sectors(ctx, n))
            continue;
        ++part_count;
        if (has_valid_tag(ctx, n)) {
            if (selected != 0u)
                return 0u; /* Duplicate valid NTDEST.TAG across multiple partitions -> reject */
            selected = n;
        }
    }
    if (selected != 0u)
        return selected;

    if (part_count == 1u && has_sectors(ctx, 1u) && has_setupldr(ctx, 1u))
        return 1u;

    return 0u;
}

#endif /* ARC_SETUP_TARGET_H */
