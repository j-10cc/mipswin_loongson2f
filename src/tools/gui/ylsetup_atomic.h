#ifndef YLSETUP_ATOMIC_H
#define YLSETUP_ATOMIC_H

/* NT351-R4: Transactional same-directory file replacement with deferred backup cleanup
 * and explicit rollback-failure reporting.
 * Shared directly between src/tools/gui/ylsetup.c and G2.6 host fault-injection tests.
 *
 * Caller provides: file_exists_w, yl_wcpy, yl_wcat_ascii, DeleteFileW, MoveFileW, MoveFileExW. */

typedef struct {
    WCHAR abs_dst[260];
    WCHAR bak_path[260];
    BOOL  had_old;
    BOOL  replaced;
    BOOL  rollback_failed; /* 1 if restoring bak_path -> abs_dst failed; bak_path kept intact */
} YL_REPLACE_TX;

static void yl_replace_tx_init(YL_REPLACE_TX *tx, const WCHAR *abs_dst)
{
    tx->abs_dst[0]      = 0u;
    tx->bak_path[0]     = 0u;
    tx->had_old         = 0u;
    tx->replaced        = 0u;
    tx->rollback_failed = 0u;
    yl_wcpy(tx->abs_dst, abs_dst, 260u);
    yl_wcpy(tx->bak_path, abs_dst, 252u);
    yl_wcat_ascii(tx->bak_path, ".old", 260u);
}

/* Phase 1: Move tmp_new into abs_dst, preserving bak_path until yl_atomic_replace_commit().
 * If moving tmp_new fails, attempts to restore bak_path -> abs_dst and checks the return value;
 * if restore also fails, sets tx->rollback_failed = 1 and keeps bak_path untouched for recovery. */
static BOOL yl_atomic_replace_begin(const WCHAR *tmp_new, const WCHAR *abs_dst, YL_REPLACE_TX *tx)
{
    yl_replace_tx_init(tx, abs_dst);
    tx->had_old = file_exists_w(abs_dst);
    if (tx->had_old) {
        DeleteFileW(tx->bak_path);
        if (!MoveFileW(abs_dst, tx->bak_path)) {
            DeleteFileW(tmp_new);
            return 0u;
        }
    }

    if (!MoveFileW(tmp_new, abs_dst)) {
        DeleteFileW(tmp_new);
        if (tx->had_old) {
            if (!MoveFileW(tx->bak_path, abs_dst))
                tx->rollback_failed = 1u;
        }
        return 0u;
    }

    tx->replaced = 1u;
    return 1u;
}

/* Phase 2a: Commit — called ONLY after file + service + registry steps all succeed. */
static void yl_atomic_replace_commit(YL_REPLACE_TX *tx)
{
    if (tx->had_old) {
        if (!DeleteFileW(tx->bak_path))
            MoveFileExW(tx->bak_path, 0, 0x00000004u /* MOVEFILE_DELAY_UNTIL_REBOOT */);
    }
}

/* Phase 2b: Rollback — called if service/registry configuration fails after file replacement.
 * Removes the newly placed file and restores bak_path -> abs_dst; records rollback_failed if
 * the restore rename fails so operator is told the exact backup path. */
static BOOL yl_atomic_replace_rollback(YL_REPLACE_TX *tx)
{
    if (!tx->replaced)
        return 1u;
    DeleteFileW(tx->abs_dst);
    if (tx->had_old) {
        if (!MoveFileW(tx->bak_path, tx->abs_dst)) {
            tx->rollback_failed = 1u;
            return 0u;
        }
    }
    tx->replaced = 0u;
    return 1u;
}

#endif /* YLSETUP_ATOMIC_H */
