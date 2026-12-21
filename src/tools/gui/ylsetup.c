/* YLSETUP.EXE — 逸珑 8089B 驱动安装程序 (Windows NT 3.51 MIPS Native GUI Installer)
 * One-click native installer for SM712 Display, CS5536 AC'97 Audio, KB3310B Power/EC,
 * USB 1.1/2.0 Stack, RTL8139/RTL8187B Network Drivers, and "逸珑 8089B" Program Group.
 */
#include "yl_win32_gui.h"

#define ID_BTN_NCPA     101
#define ID_BTN_INSTALL  102
#define ID_BTN_REBOOT   103
#define ID_NCPA_OPEN    201
#define ID_NCPA_CLOSE   202

#define ITEM_COUNT      7

static HANDLE  g_inst;
static HWND    g_hwnd;
static HWND    g_ncpa_wnd;
static HWND    g_btn_ncpa;
static HWND    g_btn_install;
static HWND    g_btn_reboot;
static HFONT   g_font;
static HFONT   g_font_bold;
static HBRUSH  g_br_face;

static WCHAR   g_self_exe[260];
static WCHAR   g_pkg_dir[260];
static WCHAR   g_win_dir[260];
static WCHAR   g_log_line[200];
static WCHAR   g_status_line[200];
static BOOL    g_checked[ITEM_COUNT] = { 1u, 1u, 1u, 1u, 1u, 1u, 1u };
static DWORD   g_prog_cur = 0u;
static DWORD   g_prog_max = 22u;

#define YLPK_MAX_ENTRIES 32u
#define YLPK_BUF_MAX     393216u

typedef struct {
    char  name[32];
    DWORD data_off;
    DWORD packed_size;
    DWORD raw_size;
    DWORD crc32;
} YLPK_ENTRY;

typedef struct {
    char  magic[8];
    DWORD version;
    DWORD entry_count;
    DWORD table_off;
    DWORD table_crc32;
} YLPK_TRAILER;

static YLPK_ENTRY g_pk_entries[YLPK_MAX_ENTRIES];
static DWORD      g_pk_count = 0u;
static BYTE       g_pk_src_buf[YLPK_BUF_MAX];
static BYTE       g_pk_dst_buf[YLPK_BUF_MAX];

static const WCHAR * const g_item_names[ITEM_COUNT] = {
    u"SM712 显示驱动 (1024×600, 65536色 60Hz)",
    u"CS5536 AC'97 音频驱动",
    u"KB3310B 电源、背光与软关机驱动",
    u"USB 1.1/2.0 驱动 (键鼠 + S:/U:/V: 存储)",
    u"RTL8139 有线网卡与 RTL8187B 无线网卡驱动",
    u"控制中心 + 程序组",
    u"高位内存 RAM 盘驱动 (R: >256MB 内存)"
};

static const BOOL g_item_reboot[ITEM_COUNT] = { 1u, 0u, 0u, 1u, 1u, 0u, 1u };

static void set_ui_status(const WCHAR *log_txt, const WCHAR *st_txt, DWORD step)
{
    if (log_txt) yl_wcpy(g_log_line, log_txt, 200u);
    if (st_txt)  yl_wcpy(g_status_line, st_txt, 200u);
    g_prog_cur = step;
    if (g_hwnd) {
        InvalidateRect(g_hwnd, 0, 0);
        UpdateWindow(g_hwnd);
    }
}

static void build_path2(WCHAR *out, const WCHAR *dir, const WCHAR *rel)
{
    yl_wcpy(out, dir, 260u);
    DWORD n = yl_wlen(out);
    if (n > 0u && out[n - 1u] != '\\')
        yl_wcat_ascii(out, "\\", 260u);
    yl_wcat(out, rel, 260u);
}

static BOOL file_exists_w(const WCHAR *p)
{
    DWORD a = GetFileAttributesW(p);
    return (a != 0xffffffffu) && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static DWORD yl_crc32(const BYTE *buf, DWORD len)
{
    DWORD crc = 0xffffffffu;
    for (DWORD i = 0u; i < len; ++i) {
        crc ^= (DWORD)buf[i];
        for (DWORD b = 0u; b < 8u; ++b) {
            DWORD mask = (crc & 1u) ? 0xedb88320u : 0u;
            crc = (crc >> 1) ^ mask;
        }
    }
    return ~crc;
}

static BOOL yl_lzss_decompress(const BYTE *src, DWORD src_len, BYTE *dst, DWORD raw_len)
{
    DWORD si = 0u, di = 0u;
    while (di < raw_len) {
        if (si >= src_len) return 0u;
        BYTE fl = src[si++];
        for (DWORD bit = 0u; bit < 8u && di < raw_len; ++bit) {
            if ((fl & (BYTE)(1u << bit)) == 0u) {
                if (si >= src_len) return 0u;
                dst[di++] = src[si++];
            } else {
                if (si + 1u >= src_len) return 0u;
                DWORD b0 = src[si++];
                DWORD b1 = src[si++];
                DWORD dist = (((b0 >> 4) << 8) | b1) + 1u;
                DWORD mlen = (b0 & 0x0fu) + 3u;
                if (dist > di) return 0u;
                for (DWORD k = 0u; k < mlen && di < raw_len; ++k) {
                    BYTE v = dst[di - dist];
                    dst[di++] = v;
                }
            }
        }
    }
    return 1u;
}

static BOOL ascii_eq_ci(const char *a, const char *b)
{
    for (DWORD i = 0u; ; ++i) {
        char ca = a[i], cb = b[i];
        if (ca >= 'a' && ca <= 'z') ca = (char)(ca - 32);
        if (cb >= 'a' && cb <= 'z') cb = (char)(cb - 32);
        if (ca != cb) return 0u;
        if (ca == 0) return 1u;
    }
}

static void ylpk_init(void)
{
    g_pk_count = 0u;
    HANDLE hf = CreateFileW(g_self_exe, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            0, OPEN_EXISTING, 0u, 0);
    if (hf == INVALID_HANDLE_VALUE) return;
    DWORD fsz = GetFileSize(hf, 0);
    if (fsz == 0xffffffffu || fsz < sizeof(YLPK_TRAILER)) {
        CloseHandle(hf);
        return;
    }
    YLPK_TRAILER tr;
    yl_zero(&tr, sizeof(tr));
    SetFilePointer(hf, (LONG)(fsz - sizeof(YLPK_TRAILER)), 0, 0u);
    DWORD rd = 0u;
    if (!ReadFile(hf, &tr, sizeof(tr), &rd, 0) || rd != sizeof(tr)) {
        CloseHandle(hf);
        return;
    }
    static const char k_magic[8] = { 'Y','L','P','K','8','0','8','9' };
    for (DWORD i = 0u; i < 8u; ++i) {
        if (tr.magic[i] != k_magic[i]) {
            CloseHandle(hf);
            return;
        }
    }
    if (tr.version != 1u || tr.entry_count == 0u || tr.entry_count > YLPK_MAX_ENTRIES) {
        CloseHandle(hf);
        return;
    }
    DWORD tbl_bytes = tr.entry_count * sizeof(YLPK_ENTRY);
    if (tr.table_off + tbl_bytes > fsz - sizeof(YLPK_TRAILER)) {
        CloseHandle(hf);
        return;
    }
    SetFilePointer(hf, (LONG)tr.table_off, 0, 0u);
    if (ReadFile(hf, g_pk_entries, tbl_bytes, &rd, 0) && rd == tbl_bytes) {
        if (yl_crc32((const BYTE *)g_pk_entries, tbl_bytes) == tr.table_crc32)
            g_pk_count = tr.entry_count;
    }
    CloseHandle(hf);
}

#include "ylsetup_atomic.h"

static WCHAR g_recovery_bak[260];

static void record_rollback_failure(const YL_REPLACE_TX *tx)
{
    if (tx->rollback_failed && tx->bak_path[0])
        yl_wcpy(g_recovery_bak, tx->bak_path, 260u);
}

static BOOL stage_and_replace_copy_tx(const WCHAR *src, const WCHAR *abs_dst, YL_REPLACE_TX *tx)
{
    WCHAR tmp_new[260];
    yl_wcpy(tmp_new, abs_dst, 252u);
    yl_wcat_ascii(tmp_new, ".new", 260u);
    DeleteFileW(tmp_new);

    if (!CopyFileW(src, tmp_new, 0)) {
        DeleteFileW(tmp_new);
        return 0u;
    }

    HANDLE hf = CreateFileW(tmp_new, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            0, OPEN_EXISTING, 0u, 0);
    if (hf == INVALID_HANDLE_VALUE) {
        DeleteFileW(tmp_new);
        return 0u;
    }
    BOOL fl_ok = FlushFileBuffers(hf);
    CloseHandle(hf);
    if (!fl_ok) {
        DeleteFileW(tmp_new);
        return 0u;
    }

    if (!yl_atomic_replace_begin(tmp_new, abs_dst, tx)) {
        record_rollback_failure(tx);
        return 0u;
    }
    return 1u;
}

static BOOL stage_and_replace_copy(const WCHAR *src, const WCHAR *abs_dst)
{
    YL_REPLACE_TX tx;
    if (!stage_and_replace_copy_tx(src, abs_dst, &tx))
        return 0u;
    yl_atomic_replace_commit(&tx);
    return 1u;
}

static BOOL extract_pkg_file_tx(const char *key, const WCHAR *abs_dst, YL_REPLACE_TX *tx)
{
    yl_replace_tx_init(tx, abs_dst);
    for (DWORD i = 0u; i < g_pk_count; ++i) {
        if (!ascii_eq_ci(g_pk_entries[i].name, key)) continue;
        DWORD psz = g_pk_entries[i].packed_size;
        DWORD rsz = g_pk_entries[i].raw_size;
        if (psz > YLPK_BUF_MAX || rsz > YLPK_BUF_MAX) return 0u;

        HANDLE hf = CreateFileW(g_self_exe, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                0, OPEN_EXISTING, 0u, 0);
        if (hf == INVALID_HANDLE_VALUE) return 0u;
        SetFilePointer(hf, (LONG)g_pk_entries[i].data_off, 0, 0u);
        DWORD rd = 0u;
        BOOL rok = ReadFile(hf, g_pk_src_buf, psz, &rd, 0) && (rd == psz);
        CloseHandle(hf);
        if (!rok) return 0u;

        if (!yl_lzss_decompress(g_pk_src_buf, psz, g_pk_dst_buf, rsz))
            return 0u;
        if (yl_crc32(g_pk_dst_buf, rsz) != g_pk_entries[i].crc32)
            return 0u;

        WCHAR tmp_new[260];
        yl_wcpy(tmp_new, abs_dst, 252u);
        yl_wcat_ascii(tmp_new, ".new", 260u);
        DeleteFileW(tmp_new);

        HANDLE out = CreateFileW(tmp_new, GENERIC_WRITE, FILE_SHARE_READ,
                                 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
        if (out == INVALID_HANDLE_VALUE) return 0u;
        DWORD wr = 0u;
        BOOL wok = WriteFile(out, g_pk_dst_buf, rsz, &wr, 0) && (wr == rsz);
        if (wok)
            wok = FlushFileBuffers(out);
        CloseHandle(out);
        if (!wok) {
            DeleteFileW(tmp_new);
            return 0u;
        }
        if (!yl_atomic_replace_begin(tmp_new, abs_dst, tx)) {
            record_rollback_failure(tx);
            return 0u;
        }
        return 1u;
    }

    /* Fallback: loose file in same directory (dev/unpacked builds) */
    WCHAR wkey[64], src[260];
    wkey[0] = 0u;
    yl_wcat_ascii(wkey, key, 64u);
    build_path2(src, g_pkg_dir, wkey);
    if (!file_exists_w(src)) return 0u;
    return stage_and_replace_copy_tx(src, abs_dst, tx);
}

static BOOL extract_pkg_file(const char *key, const WCHAR *abs_dst)
{
    YL_REPLACE_TX tx;
    if (!extract_pkg_file_tx(key, abs_dst, &tx))
        return 0u;
    yl_atomic_replace_commit(&tx);
    return 1u;
}

static BOOL reg_set_dword(HKEY hk, const WCHAR *name, DWORD val)
{
    return RegSetValueExW(hk, name, 0u, REG_DWORD, (const BYTE *)&val, 4u) == 0;
}

static BOOL reg_set_sz(HKEY hk, const WCHAR *name, const WCHAR *val)
{
    DWORD cb = (yl_wlen(val) + 1u) * 2u;
    return RegSetValueExW(hk, name, 0u, REG_SZ, (const BYTE *)val, cb) == 0;
}

static BOOL install_or_update_service(const WCHAR *svc_name, const WCHAR *disp_name,
                                      DWORD start_type, DWORD err_ctl,
                                      const WCHAR *bin_path, const WCHAR *load_group,
                                      BOOL try_start_now)
{
    SC_HANDLE scm = OpenSCManagerW(0, 0, SC_MANAGER_ALL_ACCESS);
    if (scm) {
        SC_HANDLE svc = CreateServiceW(scm, svc_name, disp_name, SERVICE_ALL_ACCESS,
                                       SERVICE_KERNEL_DRIVER, start_type, err_ctl,
                                       bin_path, load_group, 0, 0, 0, 0);
        if (!svc) {
            svc = OpenServiceW(scm, svc_name, SERVICE_ALL_ACCESS);
            if (svc) {
                ChangeServiceConfigW(svc, SERVICE_KERNEL_DRIVER, start_type, err_ctl,
                                     bin_path, load_group, 0, 0, 0, 0, disp_name);
            }
        }
        if (svc) {
            if (try_start_now)
                StartServiceW(svc, 0u, 0);
            CloseServiceHandle(svc);
        }
        CloseServiceHandle(scm);
    }

    /* Ensure deterministic Registry Service keys as well */
    WCHAR key_path[160];
    yl_wcpy(key_path, u"SYSTEM\\CurrentControlSet\\Services\\", 160u);
    yl_wcat(key_path, svc_name, 160u);
    HKEY hk = 0;
    DWORD disp = 0u;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, key_path, 0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) != 0)
        return 0u;

    BOOL ok = 1u;
    if (!reg_set_dword(hk, u"Type", SERVICE_KERNEL_DRIVER)) ok = 0u;
    if (!reg_set_dword(hk, u"Start", start_type))           ok = 0u;
    if (!reg_set_dword(hk, u"ErrorControl", err_ctl))       ok = 0u;
    if (!reg_set_sz(hk, u"ImagePath", bin_path))            ok = 0u;
    if (!reg_set_sz(hk, u"DisplayName", disp_name))         ok = 0u;
    if (load_group && !reg_set_sz(hk, u"Group", load_group)) ok = 0u;
    RegCloseKey(hk);
    return ok;
}

static BOOL step_install_sm712(void)
{
    WCHAR dst[260];
    build_path2(dst, g_win_dir, u"System32\\drivers\\sm712.sys");
    BOOL ok = extract_pkg_file("SM712.SYS", dst);

    HKEY hk = 0, d0 = 0;
    DWORD disp = 0u;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, u"SYSTEM\\CurrentControlSet\\Services\\sm712",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        reg_set_dword(hk, u"Type", 1u);
        reg_set_dword(hk, u"Start", 1u);
        reg_set_dword(hk, u"ErrorControl", 0u);
        reg_set_sz(hk, u"Group", u"Video");
        reg_set_sz(hk, u"ImagePath", u"\\SystemRoot\\System32\\drivers\\sm712.sys");
        if (RegCreateKeyExW(hk, u"Device0", 0u, 0, 0u, KEY_ALL_ACCESS, 0, &d0, &disp) == 0) {
            static const WCHAR fb_msz[] = { 'f','r','a','m','e','b','u','f',0,0 };
            reg_set_dword(d0, u"VgaCompatible", 0u);
            RegSetValueExW(d0, u"InstalledDisplayDrivers", 0u, REG_MULTI_SZ,
                           (const BYTE *)fb_msz, sizeof(fb_msz));
            reg_set_dword(d0, u"DefaultSettings.BitsPerPel", 16u);
            reg_set_dword(d0, u"DefaultSettings.XResolution", 1024u);
            reg_set_dword(d0, u"DefaultSettings.YResolution", 600u);
            reg_set_dword(d0, u"DefaultSettings.VRefresh", 60u);
            RegCloseKey(d0);
        }
        RegCloseKey(hk);
    }
    return ok;
}

static BOOL step_install_audio(void)
{
    WCHAR d_sys[260], d_dll[260];
    build_path2(d_sys, g_win_dir, u"System32\\drivers\\cs5536ac.sys");
    build_path2(d_dll, g_win_dir, u"System32\\cs5536ac.dll");
    BOOL ok1 = extract_pkg_file("CS5536AC.SYS", d_sys);
    BOOL ok2 = extract_pkg_file("CS5536AC.DLL", d_dll);

    install_or_update_service(u"cs5536ac", u"AMD CS5536 AC'97 Audio (Yeeloong 8089B)",
                              SERVICE_SYSTEM_START, SERVICE_ERROR_NORMAL,
                              u"\\SystemRoot\\System32\\drivers\\cs5536ac.sys", 0, 1u);

    HKEY hk = 0;
    DWORD disp = 0u;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Drivers32",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        reg_set_sz(hk, u"wave", u"cs5536ac.dll");
        reg_set_sz(hk, u"mixer", u"cs5536ac.dll");
        reg_set_sz(hk, u"midi", u"cs5536ac.dll");
        reg_set_sz(hk, u"aux", u"cs5536ac.dll");
        reg_set_sz(hk, u"midimapper", u"midimap.dll");
        RegCloseKey(hk);
    }
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\drivers.desc",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        reg_set_sz(hk, u"cs5536ac.dll", u"AMD CS5536 AC'97 Full-Duplex Audio, Mixer & GM Synth (ALC203)");
        RegCloseKey(hk);
    }
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SYSTEM\\CurrentControlSet\\Control\\MediaResources\\MIDI\\cs5536ac.dll<0000>",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        reg_set_sz(hk, u"Driver", u"cs5536ac.dll");
        reg_set_sz(hk, u"FriendlyName", u"CS5536 AC97 Synth (ALC203)");
        reg_set_dword(hk, u"Active", 1u);
        RegCloseKey(hk);
    }
    if (RegCreateKeyExW((HKEY)(uintptr_t)0x80000001u /* HKEY_CURRENT_USER */,
                        u"Software\\Microsoft\\Windows\\CurrentVersion\\Multimedia\\MIDIMap",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        reg_set_sz(hk, u"CurrentInstrument", u"cs5536ac.dll<0000>");
        reg_set_dword(hk, u"UseScheme", 0u);
        reg_set_dword(hk, u"AutoScheme", 0u);
        RegCloseKey(hk);
    }
    return ok1 && ok2;
}

static BOOL step_install_ramdisk(void)
{
    WCHAR d_sys[260];
    build_path2(d_sys, g_win_dir, u"System32\\drivers\\ylramd.sys");
    YL_REPLACE_TX tx;
    if (!extract_pkg_file_tx("YLRAMD.SYS", d_sys, &tx))
        return 0u;

    if (!install_or_update_service(u"ylramd", u"Yeeloong 8089B High-Memory RAM Disk (>256MB)",
                                   SERVICE_SYSTEM_START, 0u /* SERVICE_ERROR_IGNORE */,
                                   u"\\SystemRoot\\System32\\drivers\\ylramd.sys",
                                   u"Extended Base", 0u)) {
        if (!yl_atomic_replace_rollback(&tx))
            record_rollback_failure(&tx);
        return 0u;
    }

    HKEY hk = 0;
    DWORD disp = 0u;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SYSTEM\\CurrentControlSet\\Services\\ylramd\\Parameters",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) != 0) {
        if (!yl_atomic_replace_rollback(&tx))
            record_rollback_failure(&tx);
        return 0u;
    }

    /* Preserve any valid user-customized DriveLetter (and never touch MaxSizeMB) */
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
    if (!has_valid_letter)
        ok = reg_set_sz(hk, u"DriveLetter", u"R:");
    RegCloseKey(hk);
    if (!ok) {
        if (!yl_atomic_replace_rollback(&tx))
            record_rollback_failure(&tx);
        return 0u;
    }

    /* Commit backup cleanup ONLY after file + service + Parameters all succeeded */
    yl_atomic_replace_commit(&tx);
    return 1u;
}

static BOOL step_install_power(void)
{
    WCHAR d_sys[260];
    build_path2(d_sys, g_win_dir, u"System32\\drivers\\ylpower.sys");
    BOOL ok = extract_pkg_file("YLPOWER.SYS", d_sys);

    install_or_update_service(u"ylpower", u"Yeeloong 8089B Power / KB3310B EC",
                              SERVICE_SYSTEM_START, SERVICE_ERROR_NORMAL,
                              u"\\SystemRoot\\System32\\drivers\\ylpower.sys", 0, 1u);

    HKEY hk = 0;
    DWORD disp = 0u;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        reg_set_sz(hk, u"PowerdownAfterShutdown", u"1");
        RegCloseKey(hk);
    }
    return ok;
}

static BOOL step_install_usb(void)
{
    WCHAR d_sys[260];
    build_path2(d_sys, g_win_dir, u"System32\\drivers\\usb8089.sys");
    BOOL ok = extract_pkg_file("USB8089.SYS", d_sys);

    install_or_update_service(u"usb8089", u"Yeeloong 8089B USB 1.1/2.0 Stack",
                              SERVICE_SYSTEM_START, SERVICE_ERROR_NORMAL,
                              u"\\SystemRoot\\System32\\drivers\\usb8089.sys",
                              u"Keyboard Port", 0u);

    HKEY hk = 0;
    DWORD disp = 0u;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SYSTEM\\CurrentControlSet\\Services\\Mouclass\\Parameters",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        reg_set_dword(hk, u"ConnectMultiplePorts", 1u);
        reg_set_dword(hk, u"MaximumPortsServiced", 4u);
        RegCloseKey(hk);
    }
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SYSTEM\\CurrentControlSet\\Services\\Kbdclass\\Parameters",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        reg_set_dword(hk, u"ConnectMultiplePorts", 1u);
        reg_set_dword(hk, u"MaximumPortsServiced", 4u);
        RegCloseKey(hk);
    }
    return ok;
}

static BOOL step_install_network(void)
{
    WCHAR dst[260];
    build_path2(dst, g_win_dir, u"System32\\drivers\\rtl8139.sys");
    BOOL ok1 = extract_pkg_file("RTL8139.SYS", dst);

    build_path2(dst, g_win_dir, u"System32\\OEMNADRL.INF");
    extract_pkg_file("OEMNADRL.INF", dst);

    build_path2(dst, g_win_dir, u"System32\\drivers\\rtl8187b.sys");
    BOOL ok2 = extract_pkg_file("RTL8187B.SYS", dst);

    build_path2(dst, g_win_dir, u"System32\\OEMNADWL.INF");
    extract_pkg_file("OEMNADWL.INF", dst);

    /* Stage clean fallback directories on C:\DRV8089 for NCPA media prompts */
    CreateDirectoryW(u"C:\\DRV8089", 0);
    CreateDirectoryW(u"C:\\DRV8089\\Ethernet", 0);
    CreateDirectoryW(u"C:\\DRV8089\\WiFi", 0);
    extract_pkg_file("RTL8139.SYS",  u"C:\\DRV8089\\Ethernet\\RTL8139.SYS");
    extract_pkg_file("OEMNADRL.INF", u"C:\\DRV8089\\Ethernet\\OEMSETUP.INF");
    extract_pkg_file("RTL8187B.SYS", u"C:\\DRV8089\\WiFi\\RTL8187B.SYS");
    extract_pkg_file("OEMSETUP.INF", u"C:\\DRV8089\\WiFi\\OEMSETUP.INF");
    return ok1 && ok2;
}

static HANDLE dde_callback(UINT type, UINT fmt, HANDLE conv, HANDLE hsz1,
                           HANDLE hsz2, HANDLE data, DWORD d1, DWORD d2)
{
    (void)type; (void)fmt; (void)conv; (void)hsz1; (void)hsz2; (void)data; (void)d1; (void)d2;
    return 0;
}

static void dde_exec_w(HANDLE conv, const WCHAR *cmd)
{
    DWORD cb = (yl_wlen(cmd) + 1u) * 2u;
    DWORD res = 0u;
    DdeClientTransaction((BYTE *)cmd, cb, conv, 0, 0u, 0x4050u /* XTYP_EXECUTE */, 4000u, &res);
}

static BOOL step_install_panel_and_group(void)
{
    WCHAR dst_panel[260], dst_setup[260];
    build_path2(dst_panel, g_win_dir, u"System32\\YLPANEL.EXE");
    build_path2(dst_setup, g_win_dir, u"System32\\YLSETUP.EXE");
    BOOL ok = extract_pkg_file("YLPANEL.EXE", dst_panel);
    if (g_self_exe[0]) {
        /* Copy self-contained YLSETUP.EXE to System32 if not already running from there */
        BOOL same = 1u;
        for (DWORD i = 0u; ; ++i) {
            WCHAR a = g_self_exe[i], b = dst_setup[i];
            if (a >= 'a' && a <= 'z') a = (WCHAR)(a - 32u);
            if (b >= 'a' && b <= 'z') b = (WCHAR)(b - 32u);
            if (a != b) { same = 0u; break; }
            if (a == 0u) break;
        }
        if (!same)
            stage_and_replace_copy(g_self_exe, dst_setup);
    }

    /* Silently archive CLI fallback utilities into C:\DRV8089\CLI */
    CreateDirectoryW(u"C:\\DRV8089", 0);
    CreateDirectoryW(u"C:\\DRV8089\\CLI", 0);
    extract_pkg_file("ACTEST.EXE",  u"C:\\DRV8089\\CLI\\ACTEST.EXE");
    extract_pkg_file("WAVTEST.EXE", u"C:\\DRV8089\\CLI\\WAVTEST.EXE");
    extract_pkg_file("ECCTL.EXE",   u"C:\\DRV8089\\CLI\\ECCTL.EXE");
    extract_pkg_file("USBCTL.EXE",  u"C:\\DRV8089\\CLI\\USBCTL.EXE");
    extract_pkg_file("WIFICTL.EXE", u"C:\\DRV8089\\CLI\\WIFICTL.EXE");

    DWORD dde_inst = 0u;
    if (DdeInitializeW(&dde_inst, (PVOID)dde_callback, 0x00000010u /* APPCMD_CLIENTONLY */, 0u) == 0u) {
        HANDLE hsz = DdeCreateStringHandleW(dde_inst, u"PROGMAN", 1200 /* CP_WINUNICODE */);
        if (hsz) {
            HANDLE conv = DdeConnect(dde_inst, hsz, hsz, 0);
            if (conv) {
                dde_exec_w(conv, u"[CreateGroup(\"逸珑 8089B\")]");
                dde_exec_w(conv, u"[ShowGroup(\"逸珑 8089B\",1)]");
                dde_exec_w(conv, u"[DeleteItem(\"8089B 控制中心\")]");

                WCHAR cmd[600];
                yl_wcpy(cmd, u"[AddItem(\"", 600u);
                yl_wcat(cmd, dst_panel, 600u);
                yl_wcat(cmd, u"\",\"8089B 控制中心\",\"", 600u);
                yl_wcat(cmd, dst_panel, 600u);
                yl_wcat(cmd, u"\",0)]", 600u);
                dde_exec_w(conv, cmd);

                dde_exec_w(conv, u"[DeleteItem(\"逸珑 8089B 驱动安装程序\")]");
                yl_wcpy(cmd, u"[AddItem(\"", 600u);
                yl_wcat(cmd, dst_setup, 600u);
                yl_wcat(cmd, u"\",\"逸珑 8089B 驱动安装程序\",\"", 600u);
                yl_wcat(cmd, dst_setup, 600u);
                yl_wcat(cmd, u"\",0)]", 600u);
                dde_exec_w(conv, cmd);

                DdeDisconnect(conv);
            }
            DdeFreeStringHandle(dde_inst, hsz);
        }
        DdeUninitialize(dde_inst);
    }
    return ok;
}

static void run_installation(void)
{
    BOOL any = 0u;
    for (DWORD i = 0u; i < ITEM_COUNT; ++i)
        if (g_checked[i]) any = 1u;
    if (!any) {
        MessageBoxW(g_hwnd, u"请至少勾选一项要安装的组件。", u"逸珑 8089B 驱动安装程序", MB_OK | MB_ICONINFORMATION);
        return;
    }

    g_recovery_bak[0] = 0u;
    EnableWindow(g_btn_install, 0);
    HCURSOR old_cur = SetCursor(LoadCursorW(0, IDC_WAIT));
    BOOL all_ok = 1u;

    if (g_checked[0]) {
        set_ui_status(u"正在安装 SM712 显示驱动 (1024×600 16位色)...", u"正在拷贝 SM712.SYS 并写入显示配置...", 3u);
        if (!step_install_sm712()) all_ok = 0u;
    }
    if (g_checked[1]) {
        set_ui_status(u"正在安装 CS5536 AC'97 音频驱动...", u"正在注册并启动 CS5536AC 音频服务...", 7u);
        if (!step_install_audio()) all_ok = 0u;
    }
    if (g_checked[2]) {
        set_ui_status(u"正在安装 KB3310B 电源、背光与软关机驱动...", u"正在注册并启动 YLPOWER 服务...", 11u);
        if (!step_install_power()) all_ok = 0u;
    }
    if (g_checked[3]) {
        set_ui_status(u"正在安装 USB 1.1/2.0 驱动...", u"正在配置 USB8089 与键鼠多端口并存参数...", 14u);
        if (!step_install_usb()) all_ok = 0u;
    }
    if (g_checked[4]) {
        set_ui_status(u"正在部署 RTL8139 有线与 RTL8187B 无线网卡驱动...", u"正在拷贝网卡驱动与 System32 INF...", 17u);
        if (!step_install_network()) all_ok = 0u;
    }
    if (g_checked[5]) {
        set_ui_status(u"正在安装 8089B 控制中心并创建「逸珑 8089B」程序组...", u"正在向程序管理器注册「逸珑 8089B」程序组...", 19u);
        if (!step_install_panel_and_group()) all_ok = 0u;
    }
    if (g_checked[6]) {
        set_ui_status(u"正在安装高位内存 RAM 盘驱动 (R: >256MB 内存)...", u"正在配置 YLRAMD.SYS 自动识别 >256MB 高位内存...", 21u);
        if (!step_install_ramdisk()) all_ok = 0u;
    }

    RegFlushKey(HKEY_LOCAL_MACHINE);
    SetCursor(old_cur);
    EnableWindow(g_btn_install, 1);
    EnableWindow(g_btn_reboot, 1);
    SetForegroundWindow(g_hwnd);

    if (all_ok) {
        set_ui_status(u"安装完成！已在程序管理器创建「逸珑 8089B」程序组，请重启计算机使全部驱动生效。",
                      u"全部勾选组件安装成功！首次使用网卡可点左下角「网络配置...」绑定协议。", 22u);
    } else if (g_recovery_bak[0]) {
        WCHAR msg[360];
        yl_wcpy(msg, u"安装失败且自动回滚原文件失败，原备份保留在：", 360u);
        yl_wcat(msg, g_recovery_bak, 360u);
        set_ui_status(u"部分组件安装失败，需要手动恢复备份文件。", msg, 22u);
    } else {
        set_ui_status(u"部分文件未在当前目录找到，已完成可用组件的注册配置。",
                      u"提示：请确保从完整发布包目录运行安装程序。", 22u);
    }
}

/* NCPA helper popup window */
static LONG ncpa_wnd_proc(HWND hwnd, UINT msg, UINT wp, LONG lp)
{
    if (msg == WM_CREATE) {
        HWND b1 = CreateWindowExW(0u, u"BUTTON", u"打开网络设置(&O)",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                  198, 138, 122, 24, hwnd, (HMENU)(uintptr_t)ID_NCPA_OPEN, g_inst, 0);
        HWND b2 = CreateWindowExW(0u, u"BUTTON", u"返回",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                  328, 138, 76, 24, hwnd, (HMENU)(uintptr_t)ID_NCPA_CLOSE, g_inst, 0);
        SendMessageW(b1, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);
        SendMessageW(b2, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        HGDIOBJ oldf = SelectObject(hdc, g_font);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, YL_CLR_DKSHADOW);
        yl_text_out(hdc, 14, 12, u"首次绑定有线或无线网卡请按以下步骤操作：");

        yl_fill_rect_clr(hdc, 14, 34, 390, 92, YL_CLR_WHITE);
        yl_draw_bevel(hdc, 14, 34, 390, 92, 1, 1);
        yl_text_out(hdc, 24, 44, u"1. 点击下方按钮打开「控制面板 -> 网络」；");
        yl_text_out(hdc, 24, 66, u"2. 点击「添加适配卡」，在列表中直接选择：");
        SetTextColor(hdc, YL_CLR_NAVY);
        yl_text_out(hdc, 32, 86, u"Realtek RTL8139 或 Realtek RTL8187B Wireless LAN");
        SetTextColor(hdc, YL_CLR_DKSHADOW);
        yl_text_out(hdc, 24, 106, u"3. 选择 DHCP 自动获取或静态 IP，确定后重启计算机。");

        SelectObject(hdc, oldf);
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_COMMAND) {
        WORD id = (WORD)(wp & 0xffffu);
        if (id == ID_NCPA_OPEN) {
            WinExec("control.exe ncpa.cpl", SW_SHOWNORMAL);
            DestroyWindow(hwnd);
            g_ncpa_wnd = 0;
            return 0;
        }
        if (id == ID_NCPA_CLOSE || id == 2u) {
            DestroyWindow(hwnd);
            g_ncpa_wnd = 0;
            return 0;
        }
    }
    if (msg == WM_CLOSE) {
        DestroyWindow(hwnd);
        g_ncpa_wnd = 0;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void show_ncpa_helper(void)
{
    if (g_ncpa_wnd) {
        ShowWindow(g_ncpa_wnd, SW_SHOW);
        return;
    }
    INT sw = GetSystemMetrics(SM_CXSCREEN);
    INT sh = GetSystemMetrics(SM_CYSCREEN);
    g_ncpa_wnd = CreateWindowExW(0u, u"YL8089_NCPA_CLS", u"配置网络适配卡",
                                 WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_DLGFRAME | WS_VISIBLE,
                                 (sw - 424) / 2, (sh - 200) / 2, 424, 200,
                                 g_hwnd, 0, g_inst, 0);
}

static void draw_checkbox_row(HDC hdc, INT x, INT y, INT w, BOOL checked, const WCHAR *label, BOOL need_reboot)
{
    /* Classic 13x13 NT 3.51 sunken white checkbox */
    yl_fill_rect_clr(hdc, x, y + 2, 13, 13, YL_CLR_WHITE);
    yl_draw_bevel(hdc, x, y + 2, 13, 13, 1, 1);
    if (checked) {
        HPEN pen = CreatePen(PS_SOLID, 1, YL_CLR_DKSHADOW);
        HGDIOBJ oldp = SelectObject(hdc, pen);
        for (INT dy = 0; dy < 2; ++dy) {
            MoveToEx(hdc, x + 3, y + 7 + dy, 0);
            LineTo(hdc, x + 6, y + 10 + dy);
            LineTo(hdc, x + 11, y + 4 + dy);
        }
        SelectObject(hdc, oldp);
        DeleteObject(pen);
    }
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, YL_CLR_DKSHADOW);
    TextOutW(hdc, x + 20, y + 2, label, (INT)yl_wlen(label));
    if (need_reboot) {
        SetTextColor(hdc, YL_CLR_NAVY);
        const WCHAR *rb = u"重启后生效";
        TextOutW(hdc, x + w - 68, y + 2, rb, (INT)yl_wlen(rb));
    }
}

static LONG setup_wnd_proc(HWND hwnd, UINT msg, UINT wp, LONG lp)
{
    if (msg == WM_CREATE) {
        g_btn_ncpa = CreateWindowExW(0u, u"BUTTON", u"网络配置(&N)...",
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                     162, 287, 114, 25, hwnd, (HMENU)(uintptr_t)ID_BTN_NCPA, g_inst, 0);
        g_btn_install = CreateWindowExW(0u, u"BUTTON", u"开始安装(&I)",
                                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                        430, 287, 108, 25, hwnd, (HMENU)(uintptr_t)ID_BTN_INSTALL, g_inst, 0);
        g_btn_reboot = CreateWindowExW(0u, u"BUTTON", u"立即重启(&R)...",
                                       WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_DISABLED | BS_PUSHBUTTON,
                                       546, 287, 108, 25, hwnd, (HMENU)(uintptr_t)ID_BTN_REBOOT, g_inst, 0);
        SendMessageW(g_btn_ncpa, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);
        SendMessageW(g_btn_install, WM_SETFONT, (UINT)(uintptr_t)g_font_bold, 1);
        SendMessageW(g_btn_reboot, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);
        return 0;
    }
    if (msg == WM_LBUTTONDOWN) {
        INT mx = (INT)(int16_t)(lp & 0xffff);
        INT my = (INT)(int16_t)((lp >> 16) & 0xffff);
        /* Sunken checklist box: x=172..644, y=28..164 (6 rows * 21px) */
        if (mx >= 172 && mx <= 644 && my >= 32 && my < 32 + ITEM_COUNT * 21) {
            INT idx = (my - 32) / 21;
            if (idx >= 0 && idx < ITEM_COUNT) {
                g_checked[idx] = !g_checked[idx];
                RECT rc = { 170, 28, 646, 189 };
                InvalidateRect(hwnd, &rc, 0);
            }
        }
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        FillRect(hdc, &ps.rcPaint, g_br_face);
        RECT crc;
        GetClientRect(hwnd, &crc);

        /* Left OEM Banner (x=10..150, y=10..312) */
        yl_fill_rect_clr(hdc, 10, 10, 140, 302, YL_CLR_NAVY);
        yl_fill_rect_clr(hdc, 10, 140, 140, 172, YL_CLR_NAVY2);
        yl_draw_bevel(hdc, 10, 10, 140, 302, 1, 1);

        SetBkMode(hdc, TRANSPARENT);
        HGDIOBJ oldf = SelectObject(hdc, g_font_bold);
        SetTextColor(hdc, YL_CLR_YELLOW);
        yl_text_out(hdc, 20, 22, u"逸珑 8089B");

        SelectObject(hdc, g_font);
        SetTextColor(hdc, YL_CLR_WHITE);
        yl_text_out(hdc, 20, 44, u"Windows NT 3.51");
        yl_text_out(hdc, 20, 62, u"驱动程序安装盘");

        HPEN p_sep = CreatePen(PS_SOLID, 1, YL_RGB(96, 144, 224));
        HGDIOBJ oldp = SelectObject(hdc, p_sep);
        MoveToEx(hdc, 20, 88, 0);
        LineTo(hdc, 138, 88);
        SelectObject(hdc, oldp);
        DeleteObject(p_sep);

        SelectObject(hdc, g_font);
        SetTextColor(hdc, YL_RGB(216, 236, 255));
        yl_text_out(hdc, 20, 98,  u"● SM712 显卡驱动");
        yl_text_out(hdc, 20, 118, u"● CS5536 音频驱动");
        yl_text_out(hdc, 20, 138, u"● KB3310B 电源驱动");
        yl_text_out(hdc, 20, 158, u"● USB 1.1/2.0 驱动");
        yl_text_out(hdc, 20, 178, u"● 有线与无线网卡");
        yl_text_out(hdc, 20, 198, u"● 8089B 控制中心");
        yl_text_out(hdc, 20, 218, u"● 高位内存 RAM 盘");
        SetTextColor(hdc, YL_CLR_FACE);
        yl_text_out(hdc, 20, 289, u"版本 1.0");

        /* Right Top Group: Component Checklist */
        yl_draw_group(hdc, 162, 10, 492, 187, u"选择要安装的组件", g_font);
        yl_fill_rect_clr(hdc, 172, 28, 472, 159, YL_CLR_WHITE);
        yl_draw_bevel(hdc, 172, 28, 472, 159, 1, 1);
        SelectObject(hdc, g_font);
        for (INT i = 0; i < ITEM_COUNT; ++i) {
            draw_checkbox_row(hdc, 180, 33 + i * 21, 458, g_checked[i], g_item_names[i], g_item_reboot[i]);
        }

        /* Right Middle Group: Progress */
        yl_draw_group(hdc, 162, 205, 492, 72, u"安装进度", g_font);
        yl_draw_seg_bar(hdc, 172, 225, 472, 18, g_prog_cur, g_prog_max);
        SelectObject(hdc, g_font);
        SetTextColor(hdc, YL_CLR_DKSHADOW);
        TextOutW(hdc, 174, 251, g_log_line, (INT)yl_wlen(g_log_line));

        /* Bottom Sunken Status Bar */
        yl_draw_status_bar(hdc, crc.right, 321, g_status_line, u"Loongson-2F MIPS", g_font);

        SelectObject(hdc, oldf);
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_COMMAND) {
        WORD id = (WORD)(wp & 0xffffu);
        if (id == ID_BTN_NCPA) {
            show_ncpa_helper();
            return 0;
        }
        if (id == ID_BTN_INSTALL) {
            run_installation();
            return 0;
        }
        if (id == ID_BTN_REBOOT) {
            if (MessageBoxW(hwnd,
                            u"驱动程序与「逸珑 8089B」程序组已安装完成。\r\n是否立即重新启动 Windows NT 使更改生效？",
                            u"重新启动计算机", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                yl_reboot_windows();
            }
            return 0;
        }
    }
    if (msg == WM_CTLCOLORBTN || msg == WM_CTLCOLORSTATIC) {
        HDC hdc = (HDC)(uintptr_t)wp;
        SetBkColor(hdc, YL_CLR_FACE);
        SetTextColor(hdc, YL_CLR_DKSHADOW);
        return (LONG)(uintptr_t)g_br_face;
    }
    if (msg == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void mainCRTStartup(void)
{
    SetErrorMode(0x0001u /* SEM_FAILCRITICALERRORS */);
    g_inst = GetModuleHandleW(0);
    GetWindowsDirectoryW(g_win_dir, 256u);

    GetModuleFileNameW(0, g_self_exe, 256u);
    yl_wcpy(g_pkg_dir, g_self_exe, 260u);
    DWORD last_sep = 0u;
    for (DWORD i = 0u; g_pkg_dir[i]; ++i) {
        if (g_pkg_dir[i] == '\\') last_sep = i;
    }
    g_pkg_dir[last_sep] = 0u;
    ylpk_init();

    yl_wcpy(g_log_line, u"请选择要安装的组件，点击「开始安装」继续。", 200u);
    yl_wcpy(g_status_line, u"就绪 ― 请选择要安装的组件", 200u);

    g_font       = CreateFontW(-12, 0, 0, 0, 400, 0u, 0u, 0u, 134u, 0u, 0u, 0u, 0u, u"宋体");
    g_font_bold  = CreateFontW(-12, 0, 0, 0, 700, 0u, 0u, 0u, 134u, 0u, 0u, 0u, 0u, u"宋体");
    g_br_face    = CreateSolidBrush(YL_CLR_FACE);

    WNDCLASSW wc;
    yl_zero(&wc, sizeof(wc));
    wc.lpfnWndProc   = setup_wnd_proc;
    wc.hInstance     = g_inst;
    wc.hIcon         = LoadIconW(g_inst, (const WCHAR *)(uintptr_t)1u);
    wc.hCursor       = LoadCursorW(0, IDC_ARROW);
    wc.hbrBackground = g_br_face;
    wc.lpszClassName = u"YL8089_SETUP_CLS";
    RegisterClassW(&wc);

    WNDCLASSW nwc;
    yl_zero(&nwc, sizeof(nwc));
    nwc.lpfnWndProc   = ncpa_wnd_proc;
    nwc.hInstance     = g_inst;
    nwc.hIcon         = wc.hIcon;
    nwc.hCursor       = wc.hCursor;
    nwc.hbrBackground = g_br_face;
    nwc.lpszClassName = u"YL8089_NCPA_CLS";
    RegisterClassW(&nwc);

    INT sw = GetSystemMetrics(SM_CXSCREEN);
    INT sh = GetSystemMetrics(SM_CYSCREEN);
    INT ww = 672, wh = 377;
    g_hwnd = CreateWindowExW(0u, u"YL8089_SETUP_CLS", u"逸珑 8089B 驱动安装程序",
                             WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN | WS_VISIBLE,
                             (sw - ww) / 2, (sh - wh) / 2, ww, wh, 0, 0, g_inst, 0);
    ShowWindow(g_hwnd, SW_SHOWNORMAL);
    UpdateWindow(g_hwnd);

    MSG m;
    while (GetMessageW(&m, 0, 0u, 0u) > 0) {
        if (m.message == WM_SYSKEYDOWN) {
            UINT k = m.wParam;
            if (g_ncpa_wnd) {
                if (k == 'O') { SendMessageW(g_ncpa_wnd, WM_COMMAND, ID_NCPA_OPEN, 0); continue; }
            } else {
                if (k == 'N') { show_ncpa_helper(); continue; }
                if (k == 'I' && IsWindowEnabled(g_btn_install)) { run_installation(); continue; }
                if (k == 'R' && IsWindowEnabled(g_btn_reboot))  { SendMessageW(g_hwnd, WM_COMMAND, ID_BTN_REBOOT, 0); continue; }
            }
        } else if (m.message == WM_KEYDOWN) {
            UINT k = m.wParam;
            if (g_ncpa_wnd) {
                if (k == 0x1Bu) { SendMessageW(g_ncpa_wnd, WM_CLOSE, 0, 0); continue; }
                if (k == 0x0Du) { SendMessageW(g_ncpa_wnd, WM_COMMAND, ID_NCPA_OPEN, 0); continue; }
            } else {
                if (k >= '1' && k <= '7') {
                    g_checked[k - '1'] = !g_checked[k - '1'];
                    InvalidateRect(g_hwnd, 0, 0);
                    continue;
                }
                if (k == 0x0Du && IsWindowEnabled(g_btn_install)) {
                    run_installation();
                    continue;
                }
            }
        }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    ExitProcess((UINT)m.wParam);
}
