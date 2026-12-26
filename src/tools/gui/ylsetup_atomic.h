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

#ifndef REG_EXPAND_SZ
#define REG_EXPAND_SZ 2u
#endif

/* Raw typed registry value snapshot (preserves REG_SZ, REG_EXPAND_SZ, REG_DWORD, exact cb & bytes) */
typedef struct {
    BOOL  exists;
    DWORD type;
    DWORD cb;
    BYTE  data[520];
} YL_REG_VAL_SNAP;

/* Snapshot of SYSTEM\CurrentControlSet\Services\ylramd (+ Parameters) & SCM state */
typedef struct {
    BOOL            scm_existed;
    BOOL            scm_cfg_valid;
    DWORD           scm_type;
    DWORD           scm_start;
    DWORD           scm_err;
    WCHAR           scm_bin[260];
    BOOL            scm_has_grp;
    WCHAR           scm_grp[96];
    BOOL            scm_has_disp;
    WCHAR           scm_disp[160];
    BOOL            svc_key_existed;
    BOOL            params_key_existed;
    YL_REG_VAL_SNAP v_type;
    YL_REG_VAL_SNAP v_start;
    YL_REG_VAL_SNAP v_err;
    YL_REG_VAL_SNAP v_img;
    YL_REG_VAL_SNAP v_disp;
    YL_REG_VAL_SNAP v_grp;
    YL_REG_VAL_SNAP v_letter;
} YL_RAMDISK_SNAP;

static BOOL yl_snap_copy_wstr_exact(WCHAR *dst, DWORD max_chars, const WCHAR *src)
{
    DWORD n = 0u;
    while (src[n]) {
        if (n + 1u >= max_chars)
            return 0u; /* Refuse silent truncation */
        dst[n] = src[n];
        ++n;
    }
    dst[n] = 0u;
    return 1u;
}

static BOOL yl_snap_read_val(HKEY hk, const WCHAR *name, YL_REG_VAL_SNAP *out)
{
    out->exists = 0u;
    out->type   = 0u;
    out->cb     = 0u;
    DWORD type = 0u, cb = sizeof(out->data);
    LONG rc = RegQueryValueExW(hk, name, 0, &type, out->data, &cb);
    if (rc == 2 /* ERROR_FILE_NOT_FOUND */)
        return 1u; /* Confirmed absent */
    if (rc == 0 && cb <= sizeof(out->data)) {
        out->exists = 1u;
        out->type   = type;
        out->cb     = cb;
        /* Keep a trailing NUL WCHAR past cb when space permits for safe WCHAR* SCM restore */
        if (cb + 2u <= sizeof(out->data)) {
            out->data[cb]     = 0u;
            out->data[cb + 1] = 0u;
        }
        return 1u;
    }
    return 0u; /* Read error (e.g. ERROR_ACCESS_DENIED=5, ERROR_MORE_DATA=234) -> abort before mutating */
}

/* M04: Capture pre-install SCM & Registry snapshot strictly.
 * Returns 1 ONLY when every inspected object is either read cleanly or confirmed absent
 * (ERROR_FILE_NOT_FOUND / ERROR_SERVICE_DOES_NOT_EXIST). Returns 0 on any access/read failure
 * so the caller aborts BEFORE touching files, SCM, or Registry. */
static BOOL yl_ramdisk_capture_snapshot(YL_RAMDISK_SNAP *s)
{
    for (DWORD i = 0u; i < (DWORD)sizeof(*s); ++i)
        ((BYTE *)s)[i] = 0u;

    SC_HANDLE scm = OpenSCManagerW(0, 0, SC_MANAGER_ALL_ACCESS);
    if (!scm)
        return 0u;
    SC_HANDLE svc = OpenServiceW(scm, u"ylramd", SERVICE_ALL_ACCESS);
    if (svc) {
        s->scm_existed = 1u;
        DWORD qbuf[512]; /* 2048 bytes, 4-byte aligned for QUERY_SERVICE_CONFIGW */
        DWORD needed = 0u;
        if (!QueryServiceConfigW(svc, (QUERY_SERVICE_CONFIGW *)qbuf, sizeof(qbuf), &needed)) {
            CloseServiceHandle(svc);
            CloseServiceHandle(scm);
            return 0u; /* M04-A: cannot read SCM config -> abort before mutating */
        }
        const QUERY_SERVICE_CONFIGW *cfg = (const QUERY_SERVICE_CONFIGW *)qbuf;
        if (cfg->dwServiceType == 0u || !cfg->lpBinaryPathName || cfg->lpBinaryPathName[0] == 0u ||
            !yl_snap_copy_wstr_exact(s->scm_bin, 260u, cfg->lpBinaryPathName)) {
            CloseServiceHandle(svc);
            CloseServiceHandle(scm);
            return 0u; /* M04-A: incomplete/unrestorable SCM config -> abort before mutating */
        }
        s->scm_type  = cfg->dwServiceType;
        s->scm_start = cfg->dwStartType;
        s->scm_err   = cfg->dwErrorControl;
        if (cfg->lpLoadOrderGroup) {
            if (!yl_snap_copy_wstr_exact(s->scm_grp, 96u, cfg->lpLoadOrderGroup)) {
                CloseServiceHandle(svc);
                CloseServiceHandle(scm);
                return 0u;
            }
            s->scm_has_grp = 1u;
        }
        if (cfg->lpDisplayName) {
            if (!yl_snap_copy_wstr_exact(s->scm_disp, 160u, cfg->lpDisplayName)) {
                CloseServiceHandle(svc);
                CloseServiceHandle(scm);
                return 0u;
            }
            s->scm_has_disp = 1u;
        }
        s->scm_cfg_valid = 1u;
        CloseServiceHandle(svc);
    } else {
        DWORD err = GetLastError();
        if (err != 1060u /* ERROR_SERVICE_DOES_NOT_EXIST */) {
            CloseServiceHandle(scm);
            return 0u;
        }
    }
    CloseServiceHandle(scm);

    HKEY hk = 0;
    LONG rc = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                            u"SYSTEM\\CurrentControlSet\\Services\\ylramd",
                            0u, KEY_ALL_ACCESS, &hk);
    if (rc == 0) {
        s->svc_key_existed = 1u;
        BOOL ok = 1u;
        if (!yl_snap_read_val(hk, u"Type", &s->v_type))        ok = 0u;
        if (!yl_snap_read_val(hk, u"Start", &s->v_start))      ok = 0u;
        if (!yl_snap_read_val(hk, u"ErrorControl", &s->v_err)) ok = 0u;
        if (!yl_snap_read_val(hk, u"ImagePath", &s->v_img))    ok = 0u;
        if (!yl_snap_read_val(hk, u"DisplayName", &s->v_disp)) ok = 0u;
        if (!yl_snap_read_val(hk, u"Group", &s->v_grp))        ok = 0u;
        RegCloseKey(hk);
        if (!ok)
            return 0u;
    } else if (rc != 2 /* ERROR_FILE_NOT_FOUND */) {
        return 0u;
    }

    HKEY hkp = 0;
    rc = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                       u"SYSTEM\\CurrentControlSet\\Services\\ylramd\\Parameters",
                       0u, KEY_ALL_ACCESS, &hkp);
    if (rc == 0) {
        s->params_key_existed = 1u;
        BOOL ok = yl_snap_read_val(hkp, u"DriveLetter", &s->v_letter);
        RegCloseKey(hkp);
        if (!ok)
            return 0u;
    } else if (rc != 2 /* ERROR_FILE_NOT_FOUND */) {
        return 0u;
    }

    return 1u;
}

static BOOL yl_restore_or_del_val(HKEY hk, const WCHAR *name, const YL_REG_VAL_SNAP *v)
{
    if (v->exists)
        return RegSetValueExW(hk, name, 0u, v->type, v->data, v->cb) == 0;
    LONG rc = RegDeleteValueW(hk, name);
    return (rc == 0 || rc == 2 /* ERROR_FILE_NOT_FOUND */) ? 1u : 0u;
}

/* Undo any service / registry mutations performed during a failed step_install_ramdisk().
 * Returns 1 ONLY if every required SCM & Registry restoration succeeded; 0 if manual cleanup is needed. */
static BOOL yl_ramdisk_rollback_service(const YL_RAMDISK_SNAP *s, BOOL created_params)
{
    BOOL ok = 1u;
    if (!s->svc_key_existed && !s->scm_existed) {
        /* Fresh install failed mid-way: delete Parameters/Security/Enum keys, SCM service, and Services\ylramd */
        if (created_params)
            RegDeleteKeyW(HKEY_LOCAL_MACHINE, u"SYSTEM\\CurrentControlSet\\Services\\ylramd\\Parameters");
        SC_HANDLE scm = OpenSCManagerW(0, 0, SC_MANAGER_ALL_ACCESS);
        if (!scm) {
            ok = 0u;
        } else {
            SC_HANDLE svc = OpenServiceW(scm, u"ylramd", SERVICE_ALL_ACCESS);
            if (svc) {
                if (!DeleteService(svc))
                    ok = 0u;
                CloseServiceHandle(svc);
            } else if (GetLastError() != 1060u /* ERROR_SERVICE_DOES_NOT_EXIST */) {
                ok = 0u;
            }
            CloseServiceHandle(scm);
        }
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, u"SYSTEM\\CurrentControlSet\\Services\\ylramd\\Parameters");
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, u"SYSTEM\\CurrentControlSet\\Services\\ylramd\\Security");
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, u"SYSTEM\\CurrentControlSet\\Services\\ylramd\\Enum");
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, u"SYSTEM\\CurrentControlSet\\Services\\ylramd");
        HKEY hchk = 0;
        LONG chk_rc = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                                    u"SYSTEM\\CurrentControlSet\\Services\\ylramd",
                                    0u, KEY_ALL_ACCESS, &hchk);
        if (chk_rc == 0) {
            RegCloseKey(hchk);
            ok = 0u;
        } else if (chk_rc != 2 /* ERROR_FILE_NOT_FOUND */) {
            ok = 0u;
        }
        return ok;
    }

    if (!s->scm_existed) {
        SC_HANDLE scm = OpenSCManagerW(0, 0, SC_MANAGER_ALL_ACCESS);
        if (!scm) {
            ok = 0u;
        } else {
            SC_HANDLE svc = OpenServiceW(scm, u"ylramd", SERVICE_ALL_ACCESS);
            if (svc) {
                if (!DeleteService(svc))
                    ok = 0u;
                CloseServiceHandle(svc);
            } else if (GetLastError() != 1060u) {
                ok = 0u;
            }
            CloseServiceHandle(scm);
        }
    }

    /* Overwrite install failed mid-way: restore previous registry values (with exact types) & SCM config */
    if (!s->params_key_existed) {
        if (created_params) {
            LONG rc = RegDeleteKeyW(HKEY_LOCAL_MACHINE,
                                    u"SYSTEM\\CurrentControlSet\\Services\\ylramd\\Parameters");
            if (rc != 0 && rc != 2)
                ok = 0u;
        }
    } else {
        HKEY hkp = 0;
        DWORD disp = 0u;
        if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                            u"SYSTEM\\CurrentControlSet\\Services\\ylramd\\Parameters",
                            0u, 0, 0u, KEY_ALL_ACCESS, 0, &hkp, &disp) == 0) {
            if (!yl_restore_or_del_val(hkp, u"DriveLetter", &s->v_letter))
                ok = 0u;
            RegCloseKey(hkp);
        } else {
            ok = 0u;
        }
    }

    if (s->scm_existed) {
        if (!s->scm_cfg_valid) {
            ok = 0u; /* M04-A: NEVER silently skip SCM restore when service existed */
        } else {
            SC_HANDLE scm = OpenSCManagerW(0, 0, SC_MANAGER_ALL_ACCESS);
            if (!scm) {
                ok = 0u;
            } else {
                SC_HANDLE svc = OpenServiceW(scm, u"ylramd", SERVICE_ALL_ACCESS);
                if (!svc) {
                    ok = 0u;
                } else {
                    /* M04-C: Pass L"" (not NULL) when pre-install service had no load order group:
                     * ChangeServiceConfigW treats NULL as "keep current group" (leaving "Extended Base"),
                     * whereas L"" clears the group. Registry Group existence is restored below. */
                    if (!ChangeServiceConfigW(svc, s->scm_type, s->scm_start, s->scm_err,
                                              s->scm_bin, s->scm_has_grp ? s->scm_grp : u"",
                                              0, 0, 0, 0, s->scm_has_disp ? s->scm_disp : 0))
                        ok = 0u;
                    CloseServiceHandle(svc);
                }
                CloseServiceHandle(scm);
            }
        }
    }

    if (s->svc_key_existed) {
        HKEY hk = 0;
        DWORD disp = 0u;
        if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                            u"SYSTEM\\CurrentControlSet\\Services\\ylramd",
                            0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
            if (!yl_restore_or_del_val(hk, u"Type", &s->v_type))        ok = 0u;
            if (!yl_restore_or_del_val(hk, u"Start", &s->v_start))      ok = 0u;
            if (!yl_restore_or_del_val(hk, u"ErrorControl", &s->v_err)) ok = 0u;
            if (!yl_restore_or_del_val(hk, u"ImagePath", &s->v_img))    ok = 0u;
            if (!yl_restore_or_del_val(hk, u"DisplayName", &s->v_disp)) ok = 0u;
            if (!yl_restore_or_del_val(hk, u"Group", &s->v_grp))        ok = 0u;
            RegCloseKey(hk);
        } else {
            ok = 0u;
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
    yl_replace_tx_init(out_tx, d_sys);

    YL_RAMDISK_SNAP snap;
    if (!yl_ramdisk_capture_snapshot(&snap))
        return 0u; /* Pre-mutation snapshot failed (e.g. access denied) -> abort with zero changes */

    if (!extract_fn(d_sys, out_tx))
        return 0u;

    if (!install_svc_fn()) {
        if (!yl_ramdisk_rollback_service(&snap, 0u))
            *out_svc_rollback_failed = 1u;
        yl_atomic_replace_rollback(out_tx);
        return 0u;
    }

    HKEY hk = 0;
    DWORD disp = 0u;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SYSTEM\\CurrentControlSet\\Services\\ylramd\\Parameters",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) != 0) {
        if (!yl_ramdisk_rollback_service(&snap, 0u))
            *out_svc_rollback_failed = 1u;
        yl_atomic_replace_rollback(out_tx);
        return 0u;
    }
    const BOOL created_params = (!snap.params_key_existed) ? 1u : 0u;

    WCHAR existing[16];
    DWORD type = 0u;
    DWORD cb = sizeof(existing);
    LONG qrc = RegQueryValueExW(hk, u"DriveLetter", 0, &type, (BYTE *)existing, &cb);
    BOOL need_write = 0u;
    BOOL query_err = 0u;
    WCHAR write_letter[3];
    write_letter[0] = 'R';
    write_letter[1] = ':';
    write_letter[2] = 0u;
    if (qrc == 2 /* ERROR_FILE_NOT_FOUND */) {
        need_write = 1u;
    } else if (qrc == 0) {
        BOOL pure_letter = 0u;
        WCHAR ch = 0u;
        if ((type == REG_SZ || type == REG_EXPAND_SZ) && cb >= 2u && cb <= sizeof(existing)) {
            ch = existing[0];
            if ((ch >= 'C' && ch <= 'Z') || (ch >= 'c' && ch <= 'z')) {
                if (cb == 2u || existing[1] == 0u ||
                    (existing[1] == ':' && (cb == 4u || existing[2] == 0u)))
                    pure_letter = 1u;
            }
        }
        if (pure_letter) {
            /* M04-B: YLRAMD.SYS only accepts REG_SZ. Normalize pure REG_EXPAND_SZ letter (e.g. "S:")
             * to REG_SZ so installer and driver agree; rollback still restores exact original type/bytes. */
            if (type == REG_EXPAND_SZ) {
                write_letter[0] = ch;
                need_write = 1u;
            }
        } else {
            need_write = 1u;
        }
    } else {
        query_err = 1u; /* Read error (e.g. ERROR_ACCESS_DENIED=5) -> NEVER overwrite existing letter! */
    }

    BOOL ok = !query_err;
    if (ok && need_write)
        ok = (RegSetValueExW(hk, u"DriveLetter", 0u, REG_SZ, (const BYTE *)write_letter, 6u) == 0);
    RegCloseKey(hk);
    if (!ok) {
        if (!yl_ramdisk_rollback_service(&snap, created_params))
            *out_svc_rollback_failed = 1u;
        yl_atomic_replace_rollback(out_tx);
        return 0u;
    }

    yl_atomic_replace_commit(out_tx);
    return 1u;
}

#endif /* YLSETUP_ATOMIC_H */
