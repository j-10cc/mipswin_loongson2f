#ifndef ARC_SETUP_TARGET_H
#define ARC_SETUP_TARGET_H

#include <stdint.h>

/* NT351-R3 + M03: Strict post-mode-selection Setup SystemPartition evaluator.
 * Shared directly between src/arc/qemu.c and G2.6 host tests.
 *
 * Callbacks:
 *   has_sectors(ctx, n)   -> non-zero if partition(n) exists (1-based n in 1..max_parts)
 *   probe_tag(ctx, n)     ->  1 if partition(n)\NTDEST.TAG matches exact 23-byte marker;
 *                             0 if definitely no valid tag (ENOENT, non-FAT16, or content mismatch);
 *                            -1 if open/read I/O error on a candidate FAT16 partition (ABORT!)
 *   has_setupldr(ctx, n)  -> non-zero if partition(n)\SET899\SETUPLDR exists
 *
 * Returns 1-based target partition number, or 0 if ambiguous / missing / unreadable.
 * When an I/O error prevents proving uniqueness, *out_err_part is set to the failing partition.
 * NEVER consults OSLOADER.EXE so residual/duplicate loaders cannot steer Setup. */
static inline unsigned arc_eval_strict_setup_target_ex(
    void *ctx, unsigned max_parts,
    int (*has_sectors)(void *ctx, unsigned n),
    int (*probe_tag)(void *ctx, unsigned n),
    int (*has_setupldr)(void *ctx, unsigned n),
    unsigned *out_err_part)
{
    if (out_err_part)
        *out_err_part = 0u;
    unsigned selected = 0u;
    unsigned part_count = 0u;
    for (unsigned n = 1u; n <= max_parts; ++n) {
        if (!has_sectors(ctx, n))
            continue;
        ++part_count;
        const int rc = probe_tag(ctx, n);
        if (rc < 0) {
            if (out_err_part)
                *out_err_part = n;
            return 0u; /* Unreadable FAT16 partition -> cannot prove uniqueness -> abort */
        }
        if (rc > 0) {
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

static inline unsigned arc_eval_strict_setup_target(
    void *ctx, unsigned max_parts,
    int (*has_sectors)(void *ctx, unsigned n),
    int (*probe_tag)(void *ctx, unsigned n),
    int (*has_setupldr)(void *ctx, unsigned n))
{
    return arc_eval_strict_setup_target_ex(ctx, max_parts, has_sectors, probe_tag, has_setupldr, 0);
}

#endif /* ARC_SETUP_TARGET_H */
