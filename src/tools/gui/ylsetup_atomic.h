#ifndef YLSETUP_ATOMIC_H
#define YLSETUP_ATOMIC_H

/* NT351-R4: Transactional same-directory file replacement + Service/Parameters snapshot
 * rollback with explicit residual/backup failure reporting.
 * Shared directly between src/tools/gui/ylsetup.c and G2.6 host fault-injection tests. */

typedef struct {
    WCHAR abs_dst[260];
    WCHAR bak_path[260];
    WCHAR err_path[260];  /* Exact residual or backup path when rollback_failed == 1 */
    BOOL  had_old;
    BOOL  replaced;
    BOOL  rollback_failed;
} YL_REPLACE_TX;

static void yl_replace_tx_init(YL_REPLACE_TX *tx, const WCHAR *abs_dst)
{
    tx->abs_dst[0]      = 0u;
    tx->bak_path[0]     = 0u;
    tx->err_path[0]     = 0u;
    tx->had_old         = 0u;
    tx->replaced        = 0u;
    tx->rollback_failed = 0u;
    yl_wcpy(tx->abs_dst, abs_dst, 260u);
    yl_wcpy(tx->bak_path, abs_dst, 252u);
    yl_wcat_ascii(tx->bak_path, ".old", 260u);
}

/* Phase 1: Move tmp_new into abs_dst, preserving bak_path until yl_atomic_replace_commit(). */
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
            if (!MoveFileW(tx->bak_path, abs_dst)) {
                tx->rollback_failed = 1u;
                yl_wcpy(tx->err_path, tx->bak_path, 260u);
            }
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

/* Phase 2b: Rollback — checks BOTH DeleteFileW(abs_dst) and MoveFileW(bak_path -> abs_dst).
 * On fresh install (had_old == 0), if DeleteFileW fails (e.g. locked), sets rollback_failed = 1
 * and err_path = abs_dst so residual file is explicitly reported instead of silently succeeding. */
static BOOL yl_atomic_replace_rollback(YL_REPLACE_TX *tx)
{
    if (!tx->replaced)
        return 1u;
    if (file_exists_w(tx->abs_dst) && !DeleteFileW(tx->abs_dst)) {
        tx->rollback_failed = 1u;
        yl_wcpy(tx->err_path, tx->abs_dst, 260u);
        return 0u;
    }
    if (tx->had_old) {
        if (!MoveFileW(tx->bak_path, tx->abs_dst)) {
            tx->rollback_failed = 1u;
            yl_wcpy(tx->err_path, tx->bak_path, 260u);
            return 0u;
        }
    }
    tx->replaced = 0u;
    return 1u;
}

/* Snapshot of SYSTEM\CurrentControlSet\Services\ylramd (+ Parameters) & SCM state */
typedef struct {
    BOOL  scm_existed;
    BOOL  svc_key_existed;
    BOOL  params_key_existed;
    BOOL  has_type;
    DWORD val_type;
    BOOL  has_start;
    DWORD val_start;
    BOOL  has_err;
    DWORD val_err;
    BOOL  has_img;
    WCHAR val_img[260];
    BOOL  has_disp;
    WCHAR val_disp[160];
    BOOL  has_grp;
    WCHAR val_grp[96];
    BOOL  has_letter;
    WCHAR val_letter[16];
} YL_RAMDISK_SNAP;

static BOOL yl_snap_read_dword(HKEY hk, const WCHAR *name, DWORD *out_val)
{
    DWORD type = 0u, val = 0u, cb = sizeof(val);
    if (RegQueryValueExW(hk, name, 0, &type, (BYTE *)&val, &cb) == 0 &&
        type == REG_DWORD && cb == 4u) {
        *out_val = val;
        return 1u;
    }
    return 0u;
}

static BOOL yl_snap_read_sz(HKEY hk, const WCHAR *name, WCHAR *buf, DWORD buf_bytes)
{
    DWORD type = 0u, cb = buf_bytes;
    if (RegQueryValueExW(hk, name, 0, &type, (BYTE *)buf, &cb) == 0 &&
        type == REG_SZ && cb >= 2u && cb <= buf_bytes) {
        buf[(buf_bytes / 2u) - 1u] = 0u;
        return 1u;
    }
    return 0u;
}

static void yl_ramdisk_capture_snapshot(YL_RAMDISK_SNAP *s)
{
    for (DWORD i = 0u; i < (DWORD)sizeof(*s); ++i)
        ((BYTE *)s)[i] = 0u;

    SC_HANDLE scm = OpenSCManagerW(0, 0, SC_MANAGER_ALL_ACCESS);
    if (scm) {
        SC_HANDLE svc = OpenServiceW(scm, u"ylramd", SERVICE_ALL_ACCESS);
        if (svc) {
            s->scm_existed = 1u;
            CloseServiceHandle(svc);
        }
        CloseServiceHandle(scm);
    }

    HKEY hk = 0;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      u"SYSTEM\\CurrentControlSet\\Services\\ylramd",
                      0u, KEY_ALL_ACCESS, &hk) == 0) {
        s->svc_key_existed = 1u;
        s->has_type  = yl_snap_read_dword(hk, u"Type", &s->val_type);
        s->has_start = yl_snap_read_dword(hk, u"Start", &s->val_start);
        s->has_err   = yl_snap_read_dword(hk, u"ErrorControl", &s->val_err);
        s->has_img   = yl_snap_read_sz(hk, u"ImagePath", s->val_img, sizeof(s->val_img));
        s->has_disp  = yl_snap_read_sz(hk, u"DisplayName", s->val_disp, sizeof(s->val_disp));
        s->has_grp   = yl_snap_read_sz(hk, u"Group", s->val_grp, sizeof(s->val_grp));
        RegCloseKey(hk);
    }

    HKEY hkp = 0;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      u"SYSTEM\\CurrentControlSet\\Services\\ylramd\\Parameters",
                      0u, KEY_ALL_ACCESS, &hkp) == 0) {
        s->params_key_existed = 1u;
        s->has_letter = yl_snap_read_sz(hkp, u"DriveLetter", s->val_letter, sizeof(s->val_letter));
        RegCloseKey(hkp);
    }
}

static BOOL yl_restore_or_del_dword(HKEY hk, const WCHAR *name, BOOL had, DWORD val)
{
    if (had)
        return RegSetValueExW(hk, name, 0u, REG_DWORD, (const BYTE *)&val, 4u) == 0;
    LONG rc = RegDeleteValueW(hk, name);
    return (rc == 0 || rc == 2 /* ERROR_FILE_NOT_FOUND */) ? 1u : 0u;
}

static BOOL yl_restore_or_del_sz(HKEY hk, const WCHAR *name, BOOL had, const WCHAR *val)
{
    if (had) {
        DWORD n = 0u;
        while (val[n]) ++n;
        return RegSetValueExW(hk, name, 0u, REG_SZ, (const BYTE *)val, (n + 1u) * 2u) == 0;
    }
    LONG rc = RegDeleteValueW(hk, name);
    return (rc == 0 || rc == 2 /* ERROR_FILE_NOT_FOUND */) ? 1u : 0u;
}

/* Undo any service / registry mutations performed during a failed step_install_ramdisk().
 * Returns 1 if service & registry state was cleanly restored, 0 if manual cleanup is needed. */
static BOOL yl_ramdisk_rollback_service(const YL_RAMDISK_SNAP *s)
{
    BOOL ok = 1u;
    if (!s->svc_key_existed && !s->scm_existed) {
        /* Fresh install failed mid-way: delete Parameters/Security/Enum keys, SCM service, and Services\ylramd */
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, u"SYSTEM\\CurrentControlSet\\Services\\ylramd\\Parameters");
        SC_HANDLE scm = OpenSCManagerW(0, 0, SC_MANAGER_ALL_ACCESS);
        if (scm) {
            SC_HANDLE svc = OpenServiceW(scm, u"ylramd", SERVICE_ALL_ACCESS);
            if (svc) {
                if (!DeleteService(svc))
                    ok = 0u;
                CloseServiceHandle(svc);
            }
            CloseServiceHandle(scm);
        }
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, u"SYSTEM\\CurrentControlSet\\Services\\ylramd\\Parameters");
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, u"SYSTEM\\CurrentControlSet\\Services\\ylramd\\Security");
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, u"SYSTEM\\CurrentControlSet\\Services\\ylramd\\Enum");
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, u"SYSTEM\\CurrentControlSet\\Services\\ylramd");
        HKEY hchk = 0;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                          u"SYSTEM\\CurrentControlSet\\Services\\ylramd",
                          0u, KEY_ALL_ACCESS, &hchk) == 0) {
            RegCloseKey(hchk);
            ok = 0u;
        }
        return ok;
    }

    if (!s->scm_existed) {
        SC_HANDLE scm = OpenSCManagerW(0, 0, SC_MANAGER_ALL_ACCESS);
        if (scm) {
            SC_HANDLE svc = OpenServiceW(scm, u"ylramd", SERVICE_ALL_ACCESS);
            if (svc) {
                if (!DeleteService(svc))
                    ok = 0u;
                CloseServiceHandle(svc);
            }
            CloseServiceHandle(scm);
        }
    }

    /* Overwrite install failed mid-way: restore previous registry values & SCM config */
    if (!s->params_key_existed) {
        LONG rc = RegDeleteKeyW(HKEY_LOCAL_MACHINE,
                                u"SYSTEM\\CurrentControlSet\\Services\\ylramd\\Parameters");
        if (rc != 0 && rc != 2)
            ok = 0u;
    } else {
        HKEY hkp = 0;
        DWORD disp = 0u;
        if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                            u"SYSTEM\\CurrentControlSet\\Services\\ylramd\\Parameters",
                            0u, 0, 0u, KEY_ALL_ACCESS, 0, &hkp, &disp) == 0) {
            if (!yl_restore_or_del_sz(hkp, u"DriveLetter", s->has_letter, s->val_letter))
                ok = 0u;
            RegCloseKey(hkp);
        } else {
            ok = 0u;
        }
    }

    if (s->svc_key_existed) {
        HKEY hk = 0;
        DWORD disp = 0u;
        if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                            u"SYSTEM\\CurrentControlSet\\Services\\ylramd",
                            0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
            if (!yl_restore_or_del_dword(hk, u"Type", s->has_type, s->val_type))          ok = 0u;
            if (!yl_restore_or_del_dword(hk, u"Start", s->has_start, s->val_start))       ok = 0u;
            if (!yl_restore_or_del_dword(hk, u"ErrorControl", s->has_err, s->val_err))    ok = 0u;
            if (!yl_restore_or_del_sz(hk, u"ImagePath", s->has_img, s->val_img))          ok = 0u;
            if (!yl_restore_or_del_sz(hk, u"DisplayName", s->has_disp, s->val_disp))      ok = 0u;
            if (!yl_restore_or_del_sz(hk, u"Group", s->has_grp, s->val_grp))              ok = 0u;
            RegCloseKey(hk);
        } else {
            ok = 0u;
        }
    }

    if (s->scm_existed && s->has_type && s->has_start && s->has_err && s->has_img) {
        SC_HANDLE scm = OpenSCManagerW(0, 0, SC_MANAGER_ALL_ACCESS);
        if (scm) {
            SC_HANDLE svc = OpenServiceW(scm, u"ylramd", SERVICE_ALL_ACCESS);
            if (svc) {
                ChangeServiceConfigW(svc, s->val_type, s->val_start, s->val_err,
                                     s->val_img, s->has_grp ? s->val_grp : 0,
                                     0, 0, 0, 0, s->has_disp ? s->val_disp : 0);
                CloseServiceHandle(svc);
            }
            CloseServiceHandle(scm);
        }
    }
    return ok;
}

/* Production transactional RAMDisk installer routine (file + service + Parameters + full rollback). */
static BOOL yl_install_ramdisk_tx(
    const WCHAR *d_sys,
    BOOL (*extract_fn)(const WCHAR *dst, YL_REPLACE_TX *tx),
    BOOL (*install_svc_fn)(void),
    YL_REPLACE_TX *out_tx,
    BOOL *out_svc_rollback_failed)
{
    *out_svc_rollback_failed = 0u;
    YL_RAMDISK_SNAP snap;
    yl_ramdisk_capture_snapshot(&snap);

    if (!extract_fn(d_sys, out_tx))
        return 0u;

    if (!install_svc_fn()) {
        if (!yl_ramdisk_rollback_service(&snap))
            *out_svc_rollback_failed = 1u;
        yl_atomic_replace_rollback(out_tx);
        return 0u;
    }

    HKEY hk = 0;
    DWORD disp = 0u;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SYSTEM\\CurrentControlSet\\Services\\ylramd\\Parameters",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) != 0) {
        if (!yl_ramdisk_rollback_service(&snap))
            *out_svc_rollback_failed = 1u;
        yl_atomic_replace_rollback(out_tx);
        return 0u;
    }

    WCHAR existing[16];
    DWORD type = 0u;
    DWORD cb = sizeof(existing);
    BOOL has_valid_letter = 0u;
    if (RegQueryValueExW(hk, u"DriveLetter", 0, &type, (BYTE *)existing, &cb) == 0 &&
        type == REG_SZ && cb >= 2u) {
        WCHAR ch = existing[0];
        if ((ch >= 'C' && ch <= 'Z') || (ch >= 'c' && ch <= 'z'))
            has_valid_letter = 1u;
    }

    BOOL ok = 1u;
    if (!has_valid_letter) {
        static const WCHAR def_r[] = { 'R', ':', 0 };
        ok = (RegSetValueExW(hk, u"DriveLetter", 0u, REG_SZ, (const BYTE *)def_r, 6u) == 0);
    }
    RegCloseKey(hk);
    if (!ok) {
        if (!yl_ramdisk_rollback_service(&snap))
            *out_svc_rollback_failed = 1u;
        yl_atomic_replace_rollback(out_tx);
        return 0u;
    }

    yl_atomic_replace_commit(out_tx);
    return 1u;
}

#endif /* YLSETUP_ATOMIC_H */
