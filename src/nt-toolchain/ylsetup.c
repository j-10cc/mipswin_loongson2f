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

#define ITEM_COUNT      6

static HANDLE  g_inst;
static HWND    g_hwnd;
static HWND    g_ncpa_wnd;
static HWND    g_btn_ncpa;
static HWND    g_btn_install;
static HWND    g_btn_reboot;
static HFONT   g_font;
static HFONT   g_font_bold;
static HBRUSH  g_br_face;

static WCHAR   g_pkg_dir[260];
static WCHAR   g_win_dir[260];
static WCHAR   g_log_line[200];
static WCHAR   g_status_line[200];
static BOOL    g_checked[ITEM_COUNT] = { 1u, 1u, 1u, 1u, 1u, 1u };
static DWORD   g_prog_cur = 0u;
static DWORD   g_prog_max = 20u;

static const WCHAR * const g_item_names[ITEM_COUNT] = {
    u"SM712 显示驱动 (1024×600, 65536色 60Hz)",
    u"CS5536 AC'97 音频驱动",
    u"KB3310B 电源、背光与软关机驱动",
    u"USB 1.1/2.0 驱动 (键鼠 + S:/U:/V: 存储)",
    u"RTL8139 有线网卡与 RTL8187B 无线网卡驱动",
    u"控制中心 + 程序组"
};

static const BOOL g_item_reboot[ITEM_COUNT] = { 1u, 0u, 0u, 1u, 1u, 0u };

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

static BOOL copy_pkg_file(const WCHAR *rel_src, const WCHAR *abs_dst)
{
    WCHAR src[260];
    build_path2(src, g_pkg_dir, rel_src);
    if (!file_exists_w(src)) {
        /* Fallback 1: 8.3 DOS-truncated directory name (e.g. M1_DISPL\SM712.SYS or M1_DIS~1\SM712.SYS) */
        DWORD sep = 0xffffffffu;
        for (DWORD i = 0u; rel_src[i]; ++i) {
            if (rel_src[i] == '\\') { sep = i; break; }
        }
        if (sep != 0xffffffffu && sep > 8u) {
            WCHAR rel8[128];
            for (DWORD j = 0u; j < 8u; ++j) rel8[j] = rel_src[j];
            rel8[8] = 0u;
            yl_wcat(rel8, &rel_src[sep], 128u);
            build_path2(src, g_pkg_dir, rel8);
            if (!file_exists_w(src)) {
                rel8[6] = '~'; rel8[7] = '1';
                build_path2(src, g_pkg_dir, rel8);
            }
        }
    }
    if (!file_exists_w(src)) {
        /* Fallback 2: running from System32 or flattened folder */
        const WCHAR *leaf = rel_src;
        for (DWORD i = 0u; rel_src[i]; ++i) {
            if (rel_src[i] == '\\') leaf = &rel_src[i + 1u];
        }
        build_path2(src, g_pkg_dir, leaf);
    }
    if (file_exists_w(abs_dst)) {
        WCHAR bak[260];
        yl_wcpy(bak, abs_dst, 252u);
        yl_wcat_ascii(bak, ".old", 260u);
        DeleteFileW(bak);
        if (MoveFileW(abs_dst, bak))
            MoveFileExW(bak, 0, 0x00000004u /* MOVEFILE_DELAY_UNTIL_REBOOT */);
    }
    BOOL ok = CopyFileW(src, abs_dst, 0);
    if (ok) {
        HANDLE hf = CreateFileW(abs_dst, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                0, OPEN_EXISTING, 0u, 0);
        if (hf != INVALID_HANDLE_VALUE) {
            FlushFileBuffers(hf);
            CloseHandle(hf);
        }
    }
    return ok;
}

static void reg_set_dword(HKEY hk, const WCHAR *name, DWORD val)
{
    RegSetValueExW(hk, name, 0u, REG_DWORD, (const BYTE *)&val, 4u);
}

static void reg_set_sz(HKEY hk, const WCHAR *name, const WCHAR *val)
{
    DWORD cb = (yl_wlen(val) + 1u) * 2u;
    RegSetValueExW(hk, name, 0u, REG_SZ, (const BYTE *)val, cb);
}

static void install_or_update_service(const WCHAR *svc_name, const WCHAR *disp_name,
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
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, key_path, 0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        reg_set_dword(hk, u"Type", SERVICE_KERNEL_DRIVER);
        reg_set_dword(hk, u"Start", start_type);
        reg_set_dword(hk, u"ErrorControl", err_ctl);
        reg_set_sz(hk, u"ImagePath", bin_path);
        reg_set_sz(hk, u"DisplayName", disp_name);
        if (load_group)
            reg_set_sz(hk, u"Group", load_group);
        RegCloseKey(hk);
    }
}

static BOOL step_install_sm712(void)
{
    WCHAR dst[260];
    build_path2(dst, g_win_dir, u"System32\\drivers\\sm712.sys");
    BOOL ok = copy_pkg_file(u"M1_Display\\SM712.SYS", dst);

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
    BOOL ok1 = copy_pkg_file(u"M2_Audio_CS5536AC\\CS5536AC.SYS", d_sys);
    BOOL ok2 = copy_pkg_file(u"M2_Audio_CS5536AC\\CS5536AC.DLL", d_dll);

    install_or_update_service(u"cs5536ac", u"AMD CS5536 AC'97 Audio (Yeeloong 8089B)",
                              SERVICE_SYSTEM_START, SERVICE_ERROR_NORMAL,
                              u"\\SystemRoot\\System32\\drivers\\cs5536ac.sys", 0, 1u);

    HKEY hk = 0;
    DWORD disp = 0u;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Drivers32",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        reg_set_sz(hk, u"wave", u"cs5536ac.dll");
        RegCloseKey(hk);
    }
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\drivers.desc",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        reg_set_sz(hk, u"cs5536ac.dll", u"AMD CS5536 AC'97 Audio (ALC203)");
        RegCloseKey(hk);
    }
    return ok1 && ok2;
}

static BOOL step_install_power(void)
{
    WCHAR d_sys[260];
    build_path2(d_sys, g_win_dir, u"System32\\drivers\\ylpower.sys");
    BOOL ok = copy_pkg_file(u"M25_Power_KB3310B\\YLPOWER.SYS", d_sys);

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
    BOOL ok = copy_pkg_file(u"M4_USB\\USB8089.SYS", d_sys);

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
    BOOL ok1 = copy_pkg_file(u"M2_Ethernet_RTL8139\\RTL8139.SYS", dst);

    build_path2(dst, g_win_dir, u"System32\\OEMNADRL.INF");
    copy_pkg_file(u"M2_Ethernet_RTL8139\\OEMNADRL.INF", dst);

    build_path2(dst, g_win_dir, u"System32\\drivers\\rtl8187b.sys");
    BOOL ok2 = copy_pkg_file(u"M4_WiFi_RTL8187B\\RTL8187B.SYS", dst);

    build_path2(dst, g_win_dir, u"System32\\OEMNADWL.INF");
    copy_pkg_file(u"M4_WiFi_RTL8187B\\OEMNADWL.INF", dst);

    /* Stage clean fallback directories on C:\DRV8089 for NCPA media prompts */
    CreateDirectoryW(u"C:\\DRV8089", 0);
    CreateDirectoryW(u"C:\\DRV8089\\RTL8139", 0);
    CreateDirectoryW(u"C:\\DRV8089\\RTL8187B", 0);
    copy_pkg_file(u"M2_Ethernet_RTL8139\\RTL8139.SYS", u"C:\\DRV8089\\RTL8139\\RTL8139.SYS");
    copy_pkg_file(u"M2_Ethernet_RTL8139\\OEMNADRL.INF", u"C:\\DRV8089\\RTL8139\\OEMSETUP.INF");
    copy_pkg_file(u"M4_WiFi_RTL8187B\\RTL8187B.SYS", u"C:\\DRV8089\\RTL8187B\\RTL8187B.SYS");
    copy_pkg_file(u"M4_WiFi_RTL8187B\\OEMSETUP.INF", u"C:\\DRV8089\\RTL8187B\\OEMSETUP.INF");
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
    BOOL ok = copy_pkg_file(u"YLPANEL.EXE", dst_panel);
    copy_pkg_file(u"YLSETUP.EXE", dst_setup);

    /* Silently archive CLI fallback utilities if present in package */
    CreateDirectoryW(u"C:\\DRV8089", 0);
    CreateDirectoryW(u"C:\\DRV8089\\CLI", 0);
    copy_pkg_file(u"CLI\\ACTEST.EXE",  u"C:\\DRV8089\\CLI\\ACTEST.EXE");
    copy_pkg_file(u"CLI\\WAVTEST.EXE", u"C:\\DRV8089\\CLI\\WAVTEST.EXE");
    copy_pkg_file(u"CLI\\ECCTL.EXE",   u"C:\\DRV8089\\CLI\\ECCTL.EXE");
    copy_pkg_file(u"CLI\\USBCTL.EXE",  u"C:\\DRV8089\\CLI\\USBCTL.EXE");
    copy_pkg_file(u"CLI\\WIFICTL.EXE", u"C:\\DRV8089\\CLI\\WIFICTL.EXE");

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

    RegFlushKey(HKEY_LOCAL_MACHINE);
    SetCursor(old_cur);
    EnableWindow(g_btn_install, 1);
    EnableWindow(g_btn_reboot, 1);
    SetForegroundWindow(g_hwnd);

    if (all_ok) {
        set_ui_status(u"安装完成！已在程序管理器创建「逸珑 8089B」程序组，请重启计算机使全部驱动生效。",
                      u"全部勾选组件安装成功！首次使用网卡可点左下角「网络配置...」绑定协议。", 20u);
    } else {
        set_ui_status(u"部分文件未在当前目录找到，已完成可用组件的注册配置。",
                      u"提示：请确保从完整发布包目录运行安装程序。", 20u);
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
                                     162, 266, 114, 25, hwnd, (HMENU)(uintptr_t)ID_BTN_NCPA, g_inst, 0);
        g_btn_install = CreateWindowExW(0u, u"BUTTON", u"开始安装(&I)",
                                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                        430, 266, 108, 25, hwnd, (HMENU)(uintptr_t)ID_BTN_INSTALL, g_inst, 0);
        g_btn_reboot = CreateWindowExW(0u, u"BUTTON", u"立即重启(&R)...",
                                       WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_DISABLED | BS_PUSHBUTTON,
                                       546, 266, 108, 25, hwnd, (HMENU)(uintptr_t)ID_BTN_REBOOT, g_inst, 0);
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
                RECT rc = { 170, 28, 646, 168 };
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

        /* Left OEM Banner (x=10..150, y=10..291) */
        yl_fill_rect_clr(hdc, 10, 10, 140, 281, YL_CLR_NAVY);
        yl_fill_rect_clr(hdc, 10, 140, 140, 151, YL_CLR_NAVY2);
        yl_draw_bevel(hdc, 10, 10, 140, 281, 1, 1);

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
        SetTextColor(hdc, YL_CLR_FACE);
        yl_text_out(hdc, 20, 268, u"版本 1.0");

        /* Right Top Group: Component Checklist */
        yl_draw_group(hdc, 162, 10, 492, 166, u"选择要安装的组件", g_font);
        yl_fill_rect_clr(hdc, 172, 28, 472, 138, YL_CLR_WHITE);
        yl_draw_bevel(hdc, 172, 28, 472, 138, 1, 1);
        SelectObject(hdc, g_font);
        for (INT i = 0; i < ITEM_COUNT; ++i) {
            draw_checkbox_row(hdc, 180, 33 + i * 21, 458, g_checked[i], g_item_names[i], g_item_reboot[i]);
        }

        /* Right Middle Group: Progress */
        yl_draw_group(hdc, 162, 184, 492, 72, u"安装进度", g_font);
        yl_draw_seg_bar(hdc, 172, 204, 472, 18, g_prog_cur, g_prog_max);
        SelectObject(hdc, g_font);
        SetTextColor(hdc, YL_CLR_DKSHADOW);
        TextOutW(hdc, 174, 230, g_log_line, (INT)yl_wlen(g_log_line));

        /* Bottom Sunken Status Bar */
        yl_draw_status_bar(hdc, crc.right, 300, g_status_line, u"Loongson-2F MIPS", g_font);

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

    GetModuleFileNameW(0, g_pkg_dir, 256u);
    DWORD last_sep = 0u;
    for (DWORD i = 0u; g_pkg_dir[i]; ++i) {
        if (g_pkg_dir[i] == '\\') last_sep = i;
    }
    g_pkg_dir[last_sep] = 0u;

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
    INT ww = 672, wh = 356;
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
                if (k >= '1' && k <= '6') {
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
