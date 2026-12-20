/* YLPANEL.EXE — 8089B Control Center / 8089B 控制中心 (Windows NT 4.0 MIPS)
 *
 * Design Guarantees:
 *   1. Defaults to crisp pure-English UI (MS Sans Serif + Courier New, ANSI_CHARSET) so it
 *      displays 100% cleanly regardless of whether Chinese fonts/NLS are installed.
 *   2. Automatically detects Simplified Chinese Display Support at runtime (SimSun TrueType
 *      face selectable by GDI + CP936/c_936.nls registered).
 *   3. Provides a live UI Language selector on the 'Advanced' / '高级' tab to switch
 *      dynamically between English and Simplified Chinese (persisted per-user in HKCU)
 *      when Simplified Chinese Display Support is installed.
 */
#include "ylpanel_backend.h"

#define TAB_PWR   0
#define TAB_WIFI  1
#define TAB_USB   2
#define TAB_AUD   3
#define TAB_ADV   4
#define TAB_COUNT 5

#define LANG_EN   0u
#define LANG_ZH   1u

/* Control IDs */
#define ID_PWR_REFRESH   101
#define ID_PWR_BRT_DN    102
#define ID_PWR_BRT_UP    103
#define ID_PWR_OFF       104
#define ID_PWR_REBOOT    105

#define ID_WIFI_RF       201
#define ID_WIFI_SCAN     202
#define ID_WIFI_LIST     203
#define ID_WIFI_HIDDEN   204
#define ID_WIFI_SSID     205
#define ID_WIFI_SEC      206
#define ID_WIFI_PSK      207
#define ID_WIFI_CONN     208
#define ID_WIFI_DISC     209
#define ID_WIFI_SAVE     210
#define ID_WIFI_FORGET   211

#define ID_USB_MODE      301
#define ID_USB_RELOAD    302
#define ID_USB_SLOT      303
#define ID_USB_SYNC      304
#define ID_USB_EJECT     305
#define ID_USB_REMLIST   306
#define ID_USB_PULL      307
#define ID_USB_PUSH      308
#define ID_USB_LOCCHG    309
#define ID_USB_LOCLIST   310

#define ID_AUD_TONE      401
#define ID_AUD_PATH      402
#define ID_AUD_BROWSE    403
#define ID_AUD_PLAY      404
#define ID_AUD_PAUSE     405
#define ID_AUD_RESUME    406
#define ID_AUD_STOP      407

#define ID_ADV_WDG_SHOW  501
#define ID_ADV_WDG_HIDE  502
#define ID_ADV_REFRESH   503
#define ID_ADV_EC_ADDR   504
#define ID_ADV_EC_VAL    505
#define ID_ADV_EC_READ   506
#define ID_ADV_EC_WRITE  507
#define ID_ADV_EC_DUMP   508
#define ID_ADV_EC_LIST   509
#define ID_ADV_LANG      510

#define ID_TREE_LIST     601
#define ID_TREE_REFRESH  602
#define ID_TREE_CLOSE    603
#define ID_TAB_MAIN      701
#define ID_STATUS_BAR    702
#define ID_PWR_PB_BAT    703
#define ID_PWR_PB_BRT    704
#define ID_AUD_PB_WAV    705

#define PAGE_OFF_X       12
#define PAGE_OFF_Y       33

#define WM_YL_WIFI_DONE  (WM_USER + 10u)
#define TIMER_UI_TICK    1u

static HANDLE g_inst;
static HWND   g_hwnd;
static HWND   g_tab;
static HWND   g_page;
static HWND   g_status;
static HWND   g_tree_wnd;
static HWND   g_tree_list;
static HWND   g_tree_btn_ref;
static HWND   g_tree_btn_cls;

static HFONT  g_font_en, g_font_en_bold, g_font_en_mono;
static HFONT  g_font_zh, g_font_zh_bold, g_font_zh_mono;
static HDC    g_hdc_zh_pin;
static HFONT  g_font, g_font_bold, g_font_mono;
static HBRUSH g_br_face;
static HBRUSH g_br_white;

static DWORD  g_lang = LANG_EN;      /* Always defaults to English (0) */
static BOOL   g_zh_installed = 0u;
static BOOL   g_updating_lang_cb = 0u;

static INT    g_cur_tab = TAB_PWR;
static WCHAR  g_status_txt[220];
static WCHAR  g_win_dir[260];

typedef struct { HWND h; INT tab; INT id; BYTE font_kind; /* 0=norm, 1=bold, 2=mono */ } TAB_CTRL;
static TAB_CTRL g_ctrls[56];
static DWORD    g_ctrl_cnt = 0u;

static HWND g_btn_pwr_ref, g_btn_brt_dn, g_btn_brt_up, g_btn_pwr_off, g_btn_pwr_reb;
static HWND g_prog_bat, g_prog_brt, g_prog_wav;
static HWND g_btn_rf, g_btn_wscan, g_lb_wifi, g_chk_hidden, g_ed_ssid, g_cb_sec, g_ed_psk;
static HWND g_btn_wconn, g_btn_wdisc, g_btn_wsave, g_btn_wforget;
static HWND g_btn_umode, g_btn_ureload, g_cb_slot, g_btn_usync, g_btn_ueject;
static HWND g_lb_rem, g_btn_upull, g_btn_upush, g_btn_ulocchg, g_lb_loc;
static HWND g_btn_atone, g_ed_wav, g_btn_abrowse, g_btn_aplay, g_btn_apause, g_btn_aresume, g_btn_astop;
static HWND g_btn_wshow, g_btn_whide, g_btn_aref, g_cb_lang;
static HWND g_ed_ec_addr, g_ed_ec_val, g_btn_ec_rd, g_btn_ec_wr, g_btn_ec_dmp, g_lb_ec_dump;

/* Cached hardware state */
static BOOL   g_pwr_ok = 0u;
static DWORD  g_pwr_info[16];
static BOOL   g_cache_ok = 0u;
static DWORD  g_cache_info[4];

static BOOL            g_wifi_ok = 0u;
static WIFI_STATUS_OUT g_wifi_st;
static WIFI_BSS_INFO   g_wifi_bss[WIFI_MAX_BSS];
static DWORD           g_wifi_bss_map[WIFI_MAX_BSS];
static DWORD           g_wifi_bss_cnt = 0u;
static volatile BOOL   g_wifi_busy = 0u;

static BOOL               g_usb_ok = 0u;
static USB8089_STATUS_OUT g_usb_st;
static USB8089_DEV_INFO   g_usb_devs[USB8089_MAX_DEVS];
static USB8089_SLOT_INFO  g_usb_slots[USB8089_MAX_SLOTS];
static BOOL               g_usb_slot_fat32[USB8089_MAX_SLOTS];
static USB8089_HID_DIAG   g_usb_hids[USB8089_MAX_HID_INFO];
static USB_M0_DIAG_SHARED g_m0_diag;
static BOOL               g_diag_ok = 0u;
static BOOL               g_banner_shown = 0u;

/* USB Dual-Pane File Browser state */
static DWORD             g_cur_slot = 0u;
static YL_FAT_BROWSE_CTX g_rem_bctx[3];
static WCHAR             g_rem_dir_disp[3][120];
static YL_FAT_DIRENT     g_rem_items[YL_MAX_DIR_ITEMS];
static DWORD             g_rem_cnt = 0u;

static void reset_rem_slot_to_root(DWORD sl)
{
    if (sl >= 3u) return;
    yl_zero(&g_rem_bctx[sl], sizeof(g_rem_bctx[sl]));
    g_rem_dir_disp[sl][0] = 0u;
    if (sl == g_cur_slot) g_rem_cnt = 0u;
}

typedef struct {
    BOOL  is_dir;
    DWORD size;
    WCHAR name[128];
} LOC_ITEM;

static WCHAR    g_loc_dir[260];
static LOC_ITEM g_loc_items[YL_MAX_DIR_ITEMS];
static DWORD    g_loc_cnt = 0u;

/* Audio state */
static BOOL    g_aud_ok = 0u;
static DWORD   g_aud_st[5];
static WCHAR   g_mme_name[48];
static HANDLE  g_hwo = 0;
static WAVEHDR g_whdr;
static BYTE    g_wav_buf[524288];
static DWORD   g_wav_data_len = 0u;
static DWORD   g_wav_cur_bytes = 0u;
static DWORD   g_wav_state = 0u;

#define LTXT(en, zh) ((g_lang == LANG_ZH) ? (zh) : (en))

static const WCHAR *tab_title(INT idx)
{
    static const WCHAR * const t_en[TAB_COUNT] = {
        u"Power", u"Wi-Fi", u"USB", u"Audio", u"Advanced"
    };
    static const WCHAR * const t_zh[TAB_COUNT] = {
        u"电源", u"无线网络", u"USB", u"音频", u"高级"
    };
    return (g_lang == LANG_ZH) ? t_zh[idx] : t_en[idx];
}

static UINT active_mb_cp(void)
{
    return (g_zh_installed && IsValidCodePage(936u)) ? 936u : 0u;
}

/* ============================================================================
 * Simplified Chinese Display Support Detection & Persistent Language Switch
 * ============================================================================ */
static BOOL detect_zh_support(void)
{
    if (g_zh_installed) return 1u;

    /* 1. Verify CP936 NLS is either active in kernel or staged in Registry + System32 */
    BOOL cp_ok = IsValidCodePage(936u) ? 1u : 0u;
    if (!cp_ok) {
        HKEY hk = 0;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                          u"SYSTEM\\CurrentControlSet\\Control\\Nls\\CodePage",
                          0u, KEY_READ, &hk) == 0) {
            BYTE val[128];
            DWORD typ = 0u, cb = sizeof(val);
            if (RegQueryValueExW(hk, u"936", 0, &typ, val, &cb) == 0 && cb > 2u) {
                WCHAR nls_p[260];
                yl_wcpy(nls_p, g_win_dir, 260u);
                yl_wcat_ascii(nls_p, "\\System32\\c_936.nls", 260u);
                DWORD attr = GetFileAttributesW(nls_p);
                if (attr != 0xffffffffu && !(attr & FILE_ATTRIBUTE_DIRECTORY))
                    cp_ok = 1u;
            }
            RegCloseKey(hk);
        }
    }
    if (!cp_ok) return 0u;

    /* 2. Verify GDI actually selects SimSun, and KEEP the realized HFONT cached! */
    HDC hdc = GetDC(0);
    if (!hdc) return 0u;
    HFONT hf = g_font_zh ? g_font_zh
                         : CreateFontW(-12, 0, 0, 0, 400, 0u, 0u, 0u, GB2312_CHARSET, 0u, 0u, 0u, 0u, u"SimSun");
    BOOL font_ok = 0u;
    if (hf) {
        HGDIOBJ old = SelectObject(hdc, hf);
        WCHAR face[64];
        yl_zero(face, sizeof(face));
        if (GetTextFaceW(hdc, 62, face) > 0) {
            if (yl_weq_ci(face, u"SimSun") || yl_weq_ci(face, u"宋体"))
                font_ok = 1u;
        }
        SelectObject(hdc, old);
        if (font_ok) {
            g_font_zh = hf;
            if (!g_hdc_zh_pin) {
                g_hdc_zh_pin = CreateCompatibleDC(0);
                if (g_hdc_zh_pin)
                    SelectObject(g_hdc_zh_pin, g_font_zh);
            }
        } else if (hf != g_font_zh) {
            DeleteObject(hf);
        }
    }
    ReleaseDC(0, hdc);
    return font_ok;
}

static DWORD load_saved_lang_pref(void)
{
    HKEY hk = 0;
    DWORD val = LANG_EN;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      u"Software\\Yeeloong8089B\\ControlCenter",
                      0u, KEY_READ, &hk) == 0) {
        DWORD typ = 0u, cb = 4u, d = 0u;
        if (RegQueryValueExW(hk, u"Language", 0, &typ, (BYTE *)&d, &cb) == 0 && typ == REG_DWORD)
            val = (d == LANG_ZH) ? LANG_ZH : LANG_EN;
        RegCloseKey(hk);
    }
    return val;
}

static void save_lang_pref(DWORD lang)
{
    HKEY hk = 0;
    DWORD disp = 0u;
    if (RegCreateKeyExW(HKEY_CURRENT_USER,
                        u"Software\\Yeeloong8089B\\ControlCenter",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        RegSetValueExW(hk, u"Language", 0u, REG_DWORD, (const BYTE *)&lang, 4u);
        RegCloseKey(hk);
    }
}

static void ensure_zh_fonts_created(void)
{
    if (!g_font_zh)
        g_font_zh = CreateFontW(-12, 0, 0, 0, 400, 0u, 0u, 0u, GB2312_CHARSET, 0u, 0u, 0u, 0u, u"SimSun");
    if (g_font_zh && !g_hdc_zh_pin) {
        g_hdc_zh_pin = CreateCompatibleDC(0);
        if (g_hdc_zh_pin)
            SelectObject(g_hdc_zh_pin, g_font_zh);
    }
    /* Share the single realized 12px EBDT bitmap SimSun HFONT across normal/bold/mono
     * so switching languages takes 0 ms (no extra 8.6 MB RFONT outline realizations)
     * and preserves razor-sharp 12x12 embedded SimSun bitmap glyphs! */
    g_font_zh_bold = g_font_zh;
    g_font_zh_mono = g_font_zh;
}

static void select_active_fonts(void)
{
    if (g_lang == LANG_ZH && g_zh_installed) {
        ensure_zh_fonts_created();
        g_font      = g_font_zh;
        g_font_bold = g_font_zh_bold;
        g_font_mono = g_font_zh_mono;
    } else {
        g_lang      = LANG_EN;
        g_font      = g_font_en;
        g_font_bold = g_font_en_bold;
        if (g_zh_installed) {
            ensure_zh_fonts_created();
            g_font_mono = g_font_zh ? g_font_zh : g_font_en_mono;
        } else {
            g_font_mono = g_font_en_mono;
        }
    }
}

static HWND add_tab_ctrl(INT tab, const WCHAR *cls, const WCHAR *txt, DWORD style,
                         INT x, INT y, INT w, INT h, INT id, BYTE font_kind)
{
    DWORD vis = (tab == g_cur_tab) ? WS_VISIBLE : 0u;
    DWORD ex  = 0u;
    if (yl_weq_ci(cls, u"EDIT") || yl_weq_ci(cls, u"LISTBOX")) {
        ex = WS_EX_CLIENTEDGE;
        style &= ~WS_BORDER;
    }
    HWND parent = g_page ? g_page : g_hwnd;
    HWND hw = CreateWindowExW(ex, cls, txt, WS_CHILD | vis | style,
                              x - PAGE_OFF_X, y - PAGE_OFF_Y, w, h,
                              parent, (HMENU)(uintptr_t)id, g_inst, 0);
    HFONT hf = (font_kind == 1u) ? g_font_bold : ((font_kind == 2u) ? g_font_mono : g_font);
    SendMessageW(hw, WM_SETFONT, (UINT)(uintptr_t)hf, 1);
    if (g_ctrl_cnt < 56u) {
        g_ctrls[g_ctrl_cnt].h         = hw;
        g_ctrls[g_ctrl_cnt].tab       = tab;
        g_ctrls[g_ctrl_cnt].id        = id;
        g_ctrls[g_ctrl_cnt].font_kind = font_kind;
        g_ctrl_cnt++;
    }
    return hw;
}

static void set_status_bar(const WCHAR *msg)
{
    yl_wcpy(g_status_txt, msg, 220u);
    if (g_status)
        SendMessageW(g_status, SB_SETTEXTW, 0u, (LONG)(uintptr_t)g_status_txt);
}

static HANDLE open_drv(const char *dev_path)
{
    return CreateFileA(dev_path, GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0u, 0);
}

/* ============================================================================
 * Tab 0 & Tab 4: Power / Backlight / M3 Cache / EC Helpers
 * ============================================================================ */
static void sync_power_bars(void)
{
    DWORD bat_pct = 0u, brt_lvl = 0u;
    if (g_pwr_ok && !(g_pwr_info[3] == 0xffu && g_pwr_info[8] == 0xffu && g_pwr_info[11] == 0xffffu)) {
        DWORD cap = g_pwr_info[13], full = g_pwr_info[14];
        bat_pct = (full > 0u) ? ((cap * 100u) / full) : 0u;
        if (bat_pct > 100u) bat_pct = 100u;
        brt_lvl = (g_pwr_info[1] > 8u) ? 8u : g_pwr_info[1];
    }
    if (g_prog_bat) SendMessageW(g_prog_bat, PBM_SETPOS, bat_pct, 0);
    if (g_prog_brt) SendMessageW(g_prog_brt, PBM_SETPOS, brt_lvl, 0);
}

static void query_power_and_cache(void)
{
    HANDLE h = open_drv("\\\\.\\YLPOWER0");
    if (h == INVALID_HANDLE_VALUE) {
        g_pwr_ok = 0u;
        g_cache_ok = 0u;
        sync_power_bars();
        return;
    }
    DWORD ret = 0u;
    g_pwr_ok = DeviceIoControl(h, IOCTL_YLPWR_GET_INFO, 0, 0u, g_pwr_info, sizeof(g_pwr_info), &ret, 0) &&
               (ret >= sizeof(g_pwr_info));
    DWORD ci[4];
    yl_zero(ci, sizeof(ci));
    if (DeviceIoControl(h, IOCTL_YLPWR_GET_CACHE, 0, 0u, ci, sizeof(ci), &ret, 0) && ret >= sizeof(ci) && ci[0]) {
        yl_copy(g_cache_info, ci, sizeof(ci));
        g_cache_ok = 1u;
    } else {
        g_cache_ok = 0u;
    }
    CloseHandle(h);
    sync_power_bars();
}

static void step_backlight(INT delta)
{
    query_power_and_cache();
    if (!g_pwr_ok) {
        set_status_bar(LTXT(u"YLPOWER0 driver is not loaded. Run Yeeloong 8089B Setup first.",
                            u"未能打开 YLPOWER0 驱动，请先运行驱动安装程序。"));
        return;
    }
    INT cur = (INT)g_pwr_info[1] + delta;
    if (cur < 0) cur = 0;
    if (cur > 8) cur = 8;
    DWORD lvl = (DWORD)cur, ret = 0u;
    HANDLE h = open_drv("\\\\.\\YLPOWER0");
    if (h != INVALID_HANDLE_VALUE) {
        DeviceIoControl(h, IOCTL_YLPWR_SET_BRIGHT, &lvl, 4u, 0, 0u, &ret, 0);
        CloseHandle(h);
    }
    query_power_and_cache();
    WCHAR msg[96];
    yl_wcpy(msg, LTXT(u"LCD backlight brightness set to level ",
                      u"已设置 LCD 背光亮度等级 = "), 96u);
    yl_wcat_u32(msg, g_pwr_info[1], 96u);
    set_status_bar(msg);
    if (g_page) InvalidateRect(g_page, 0, 0);
}

static void refresh_ec_dump(DWORD start_addr)
{
    if (!g_lb_ec_dump) return;
    SendMessageW(g_lb_ec_dump, WM_SETREDRAW, 0u, 0);
    SendMessageW(g_lb_ec_dump, LB_RESETCONTENT, 0u, 0);
    HANDLE h = open_drv("\\\\.\\YLPOWER0");
    if (h == INVALID_HANDLE_VALUE) {
        SendMessageW(g_lb_ec_dump, LB_ADDSTRING, 0u,
                     (LONG)(uintptr_t)LTXT(u"[YLPOWER driver not loaded]", u"[YLPOWER 驱动未加载]"));
        SendMessageW(g_lb_ec_dump, WM_SETREDRAW, 1u, 0);
        if (g_cur_tab == TAB_ADV) InvalidateRect(g_lb_ec_dump, 0, 1);
        return;
    }
    DWORD req[2];
    req[0] = start_addr & 0xfff0u;
    req[1] = 64u;
    BYTE data[64];
    DWORD ret = 0u;
    if (!DeviceIoControl(h, IOCTL_YLPWR_EC_READ, req, 8u, data, 64u, &ret, 0) || ret != 64u) {
        SendMessageW(g_lb_ec_dump, LB_ADDSTRING, 0u,
                     (LONG)(uintptr_t)LTXT(u"[Failed to read EC registers]", u"[读取 EC 寄存器失败]"));
        CloseHandle(h);
        SendMessageW(g_lb_ec_dump, WM_SETREDRAW, 1u, 0);
        if (g_cur_tab == TAB_ADV) InvalidateRect(g_lb_ec_dump, 0, 1);
        return;
    }
    CloseHandle(h);
    for (DWORD r = 0u; r < 64u; r += 16u) {
        WCHAR line[96];
        line[0] = 0u;
        yl_wcat_hex(line, (req[0] + r) & 0xffffu, 4u, 96u);
        yl_wcat_ascii(line, ": ", 96u);
        for (DWORD c = 0u; c < 16u; ++c) {
            yl_wcat_hex(line, data[r + c], 2u, 96u);
            if (c < 15u) yl_wcat_ascii(line, " ", 96u);
        }
        SendMessageW(g_lb_ec_dump, LB_ADDSTRING, 0u, (LONG)(uintptr_t)line);
    }
    SendMessageW(g_lb_ec_dump, WM_SETREDRAW, 1u, 0);
    if (g_cur_tab == TAB_ADV) InvalidateRect(g_lb_ec_dump, 0, 1);
}

/* ============================================================================
 * Tab 1: Wi-Fi Helpers & Background Scan/Connect Workers
 * ============================================================================ */
static void update_rf_btn_text(void)
{
    if (!g_btn_rf) return;
    if (g_wifi_ok && g_wifi_st.rf_on)
        SetWindowTextW(g_btn_rf, LTXT(u"Radio: ON", u"射频: 开启"));
    else
        SetWindowTextW(g_btn_rf, LTXT(u"Radio: OFF", u"射频: 关闭"));
}

static void query_wifi_status(void)
{
    HANDLE h = open_drv("\\\\.\\RTL8187B");
    if (h == INVALID_HANDLE_VALUE) {
        g_wifi_ok = 0u;
    } else {
        DWORD ret = 0u;
        g_wifi_ok = DeviceIoControl(h, IOCTL_WIFI_GET_STATUS, 0, 0u, &g_wifi_st, sizeof(g_wifi_st), &ret, 0) &&
                    (ret >= sizeof(g_wifi_st));
        CloseHandle(h);
    }
    update_rf_btn_text();
}

static void populate_wifi_listbox(void)
{
    if (!g_lb_wifi) return;
    SendMessageW(g_lb_wifi, WM_SETREDRAW, 0u, 0);
    SendMessageW(g_lb_wifi, LB_RESETCONTENT, 0u, 0);
    g_wifi_bss_cnt = 0u;
    if (!g_wifi_ok) {
        SendMessageW(g_lb_wifi, LB_ADDSTRING, 0u,
                     (LONG)(uintptr_t)LTXT(u"[RTL8187B not active - add adapter in Control Panel -> Network]",
                                           u"[未检测到 RTL8187B 驱动，请先在控制面板->网络中添加适配卡]"));
        SendMessageW(g_lb_wifi, WM_SETREDRAW, 1u, 0);
        if (g_cur_tab == TAB_WIFI) InvalidateRect(g_lb_wifi, 0, 1);
        return;
    }
    if (!g_wifi_st.rf_on) {
        SendMessageW(g_lb_wifi, LB_ADDSTRING, 0u,
                     (LONG)(uintptr_t)LTXT(u"[Hardware RF switch is OFF - click 'Radio' above to enable]",
                                           u"[硬件射频开关已关闭 - 点击右上角「射频」按钮开启]"));
        SendMessageW(g_lb_wifi, WM_SETREDRAW, 1u, 0);
        if (g_cur_tab == TAB_WIFI) InvalidateRect(g_lb_wifi, 0, 1);
        return;
    }
    UINT cp = active_mb_cp();
    for (DWORD i = 0u; i < WIFI_MAX_BSS; ++i) {
        if (!g_wifi_bss[i].valid) continue;
        g_wifi_bss_map[g_wifi_bss_cnt++] = i;
        WCHAR row[128], wssid[40];
        row[0] = 0u;
        yl_zero(wssid, sizeof(wssid));
        MultiByteToWideChar(cp, 0u, g_wifi_bss[i].ssid, -1, wssid, 38);
        if (!wssid[0]) yl_wcpy(wssid, LTXT(u"<Hidden SSID>", u"<隐藏网络>"), 40u);
        yl_wcat(row, wssid, 128u);
        DWORD cur_len = yl_wlen(row);
        while (cur_len < 18u) { yl_wcat_ascii(row, " ", 128u); cur_len++; }
        yl_wcat_ascii(row, " Ch", 128u);
        if (g_wifi_bss[i].channel < 10u) yl_wcat_ascii(row, " ", 128u);
        yl_wcat_u32(row, g_wifi_bss[i].channel, 128u);
        yl_wcat_ascii(row, "  ", 128u);
        yl_wcat_s32(row, g_wifi_bss[i].rssi_dbm, 128u);
        yl_wcat_ascii(row, "dBm  [", 128u);
        if (g_wifi_bss[i].sec_mode == WIFI_SEC_OPEN) yl_wcat_ascii(row, "OPEN", 128u);
        else if (g_wifi_bss[i].sec_mode == WIFI_SEC_WEP) yl_wcat_ascii(row, "WEP", 128u);
        else if (g_wifi_bss[i].group_cipher == WIFI_CIPHER_TKIP) yl_wcat_ascii(row, "WPA2+TKIP", 128u);
        else yl_wcat_ascii(row, "WPA2-CCMP", 128u);
        yl_wcat_ascii(row, "]", 128u);
        SendMessageW(g_lb_wifi, LB_ADDSTRING, 0u, (LONG)(uintptr_t)row);
    }
    if (g_wifi_bss_cnt == 0u) {
        SendMessageW(g_lb_wifi, LB_ADDSTRING, 0u,
                     (LONG)(uintptr_t)LTXT(u"(Click 'Scan APs' to scan 2.4GHz channels 1..13)",
                                           u"(点击「扫描热点」搜索周边 1~13 信道无线网络)"));
    }
    SendMessageW(g_lb_wifi, WM_SETREDRAW, 1u, 0);
    if (g_cur_tab == TAB_WIFI) InvalidateRect(g_lb_wifi, 0, 1);
}

static DWORD wifi_scan_thread(PVOID param)
{
    (void)param;
    HANDLE h = open_drv("\\\\.\\RTL8187B");
    ULONG ok = 0u;
    if (h != INVALID_HANDLE_VALUE) {
        ULONG active = 1u;
        DWORD ret = 0u;
        yl_zero(g_wifi_bss, sizeof(g_wifi_bss));
        if (DeviceIoControl(h, IOCTL_WIFI_SCAN, &active, 4u, g_wifi_bss, sizeof(g_wifi_bss), &ret, 0))
            ok = 1u;
        CloseHandle(h);
    }
    g_wifi_busy = 0u;
    PostMessageW(g_hwnd, WM_YL_WIFI_DONE, 1u, (LONG)ok);
    return 0u;
}

typedef struct {
    char  ssid[36];
    char  psk[68];
    DWORD sec_sel;
} WIFI_CONN_JOB;

static WIFI_CONN_JOB g_conn_job;

static DWORD wifi_conn_thread(PVOID param)
{
    (void)param;
    HANDLE h = open_drv("\\\\.\\RTL8187B");
    if (h == INVALID_HANDLE_VALUE) {
        g_wifi_busy = 0u;
        PostMessageW(g_hwnd, WM_YL_WIFI_DONE, 2u, -1);
        return 0u;
    }

    WIFI_CONNECT_REQ req;
    yl_zero(&req, sizeof(req));
    DWORD slen = c_strlen(g_conn_job.ssid);
    if (slen > 32u) slen = 32u;
    yl_copy(req.ssid, g_conn_job.ssid, slen);
    DWORD plen = c_strlen(g_conn_job.psk);

    if (g_conn_job.sec_sel == 2u || plen == 0u) {
        req.sec_mode = WIFI_SEC_OPEN;
        req.key_len  = 0u;
    } else if (g_conn_job.sec_sel == 1u) {
        req.sec_mode = WIFI_SEC_WEP;
        if (plen == 5u || plen == 13u) {
            req.key_len = plen;
            yl_copy(req.key, g_conn_job.psk, plen);
        } else if (plen == 10u && parse_hex_bytes_a(g_conn_job.psk, 10u, req.key)) {
            req.key_len = 5u;
        } else if (plen == 26u && parse_hex_bytes_a(g_conn_job.psk, 26u, req.key)) {
            req.key_len = 13u;
        } else {
            CloseHandle(h);
            g_wifi_busy = 0u;
            PostMessageW(g_hwnd, WM_YL_WIFI_DONE, 2u, -2);
            return 0u;
        }
    } else {
        req.sec_mode = WIFI_SEC_WPA2_PSK;
        req.key_len  = 32u;
        if (plen == 64u && parse_hex_bytes_a(g_conn_job.psk, 64u, req.key)) {
            /* 64-hex raw PMK */
        } else if (plen >= 8u && plen <= 63u) {
            yl_pbkdf2_wpa2_pmk(g_conn_job.psk, plen, g_conn_job.ssid, slen, req.key);
        } else {
            CloseHandle(h);
            g_wifi_busy = 0u;
            PostMessageW(g_hwnd, WM_YL_WIFI_DONE, 2u, -3);
            return 0u;
        }
    }

    DWORD ret = 0u;
    if (!DeviceIoControl(h, IOCTL_WIFI_CONNECT, &req, sizeof(req), 0, 0u, &ret, 0)) {
        CloseHandle(h);
        g_wifi_busy = 0u;
        PostMessageW(g_hwnd, WM_YL_WIFI_DONE, 2u, -4);
        return 0u;
    }

    LONG outcome = 0;
    for (DWORD w = 0u; w < 52u; ++w) {
        Sleep(150u);
        WIFI_STATUS_OUT st;
        if (!DeviceIoControl(h, IOCTL_WIFI_GET_STATUS, 0, 0u, &st, sizeof(st), &ret, 0))
            break;
        if (st.state == WIFI_STATE_CONNECTED) { outcome = 1; break; }
        if (w >= 4u && st.state == WIFI_STATE_DISCONNECTED && st.last_reason != 0u) { outcome = -5; break; }
    }
    CloseHandle(h);
    g_wifi_busy = 0u;
    PostMessageW(g_hwnd, WM_YL_WIFI_DONE, 2u, outcome);
    return 0u;
}

/* ============================================================================
 * Tab 2 & Tab 4: USB Bus, Popup Topology Detail & Dual-Pane Storage
 * ============================================================================ */
static void query_usb_all(void)
{
    HANDLE h = open_drv("\\\\.\\USB8089");
    if (h == INVALID_HANDLE_VALUE) {
        g_usb_ok = 0u;
        g_diag_ok = 0u;
        for (DWORD i = 0u; i < 3u; ++i) reset_rem_slot_to_root(i);
        return;
    }
    DWORD ret = 0u;
    g_usb_ok = DeviceIoControl(h, IOCTL_USB8089_GET_STATUS, 0, 0u, &g_usb_st, sizeof(g_usb_st), &ret, 0) &&
               (ret >= sizeof(g_usb_st));
    yl_zero(g_usb_devs, sizeof(g_usb_devs));
    DeviceIoControl(h, IOCTL_USB8089_GET_DEVICES, 0, 0u, g_usb_devs, sizeof(g_usb_devs), &ret, 0);
    yl_zero(g_usb_slots, sizeof(g_usb_slots));
    DeviceIoControl(h, IOCTL_USB8089_GET_SLOTS, 0, 0u, g_usb_slots, sizeof(g_usb_slots), &ret, 0);
    for (DWORD i = 0u; i < USB8089_MAX_SLOTS; ++i) {
        g_usb_slot_fat32[i] = yl_slot_is_fat32(h, &g_usb_slots[i]);
        if (!g_usb_ok || !g_usb_slots[i].dev_present || !g_usb_slots[i].media_present ||
            g_usb_slots[i].media_id == 0u ||
            (g_rem_bctx[i].media_id != 0u && g_usb_slots[i].media_id != g_rem_bctx[i].media_id)) {
            reset_rem_slot_to_root(i);
        }
    }
    yl_zero(g_usb_hids, sizeof(g_usb_hids));
    DeviceIoControl(h, IOCTL_USB8089_GET_HID_INFO, 0, 0u, g_usb_hids, sizeof(g_usb_hids), &ret, 0);
    yl_zero(&g_m0_diag, sizeof(g_m0_diag));
    g_diag_ok = DeviceIoControl(h, IOCTL_USB8089_DIAG_CTRL, 0, 0u, &g_m0_diag, sizeof(g_m0_diag), &ret, 0) &&
                (g_m0_diag.magic == 0x44494147u);
    CloseHandle(h);
}

static void refresh_slot_combo(void)
{
    if (!g_cb_slot) return;
    static const WCHAR * const pfx_en[3] = {
        u"S: Onboard SD Card", u"U: USB Flash #1", u"V: USB Flash #2"
    };
    static const WCHAR * const pfx_zh[3] = {
        u"S: 板载 SD 读卡器", u"U: 外接 U 盘 #1", u"V: 外接 U 盘 #2"
    };
    SendMessageW(g_cb_slot, CB_RESETCONTENT, 0u, 0);
    if (g_usb_ok && !g_usb_slots[g_cur_slot].media_present) {
        for (DWORD i = 0u; i < 3u; ++i) {
            if (g_usb_slots[i].dev_present && g_usb_slots[i].media_present) {
                g_cur_slot = i;
                break;
            }
        }
    }
    for (DWORD i = 0u; i < 3u; ++i) {
        WCHAR lbl[128];
        yl_wcpy(lbl, (g_lang == LANG_ZH) ? pfx_zh[i] : pfx_en[i], 128u);
        if (!g_usb_ok || !g_usb_slots[i].dev_present || !g_usb_slots[i].media_present) {
            yl_wcat(lbl, LTXT(u" (No Media)", u" (未插入介质)"), 128u);
        } else {
            DWORD mb = g_usb_slots[i].total_sectors / 2048u;
            yl_wcat_ascii(lbl, " (", 128u);
            yl_wcat_u32(lbl, mb, 128u);
            yl_wcat_ascii(lbl, " MB ", 128u);
            yl_wcat_ascii(lbl, g_usb_slot_fat32[i] ? "FAT32)" : "FAT16)", 128u);
        }
        SendMessageW(g_cb_slot, CB_ADDSTRING, 0u, (LONG)(uintptr_t)lbl);
    }
    SendMessageW(g_cb_slot, CB_SETCURSEL, g_cur_slot, 0);
}

static void refresh_rem_dir(void)
{
    if (!g_lb_rem) return;
    SendMessageW(g_lb_rem, WM_SETREDRAW, 0u, 0);
    SendMessageW(g_lb_rem, LB_RESETCONTENT, 0u, 0);
    g_rem_cnt = 0u;
    if (!g_usb_ok || !g_usb_slots[g_cur_slot].dev_present || !g_usb_slots[g_cur_slot].media_present) {
        reset_rem_slot_to_root(g_cur_slot);
        SendMessageW(g_lb_rem, LB_ADDSTRING, 0u,
                     (LONG)(uintptr_t)LTXT(u"[Empty slot - insert media & click 'Rescan']",
                                           u"[空槽位 - 插入后点「重新加载」]"));
        SendMessageW(g_lb_rem, WM_SETREDRAW, 1u, 0);
        if (g_cur_tab == TAB_USB) InvalidateRect(g_lb_rem, 0, 1);
        return;
    }
    HANDLE h = open_drv("\\\\.\\USB8089");
    if (h == INVALID_HANDLE_VALUE) {
        reset_rem_slot_to_root(g_cur_slot);
        SendMessageW(g_lb_rem, WM_SETREDRAW, 1u, 0);
        return;
    }
    DWORD mid = 0u;
    YL_FAT_VOL v;
    if (!yl_query_slot_media_id(h, g_cur_slot, &mid) || mid == 0u ||
        !yl_fat_mount_vol_bound(h, g_cur_slot, mid, &v)) {
        g_fat_active_mid = 0u;
        reset_rem_slot_to_root(g_cur_slot);
        CloseHandle(h);
        SendMessageW(g_lb_rem, LB_ADDSTRING, 0u,
                     (LONG)(uintptr_t)LTXT(u"[Unrecognized volume format]", u"[无法识别的分区格式]"));
        SendMessageW(g_lb_rem, WM_SETREDRAW, 1u, 0);
        if (g_cur_tab == TAB_USB) InvalidateRect(g_lb_rem, 0, 1);
        return;
    }
    if (g_rem_bctx[g_cur_slot].media_id != 0u && g_rem_bctx[g_cur_slot].media_id != mid) {
        reset_rem_slot_to_root(g_cur_slot);
    }
    DWORD dclus = 0u;
    if (!yl_fat_resolve_dir_path(h, &v, g_rem_bctx[g_cur_slot].dir_path, &dclus)) {
        g_rem_bctx[g_cur_slot].dir_path[0] = 0u;
        g_rem_dir_disp[g_cur_slot][0] = 0u;
        dclus = v.is_fat32 ? v.root_clus : 0u;
    }
    g_rem_bctx[g_cur_slot].media_id = mid;
    g_rem_bctx[g_cur_slot].dir_clus = dclus;
    yl_fat_scan_dir(h, &v, dclus, 0, 0, g_rem_items, YL_MAX_DIR_ITEMS, &g_rem_cnt, 0);
    g_fat_active_mid = 0u;
    CloseHandle(h);

    for (DWORD i = 0u; i < g_rem_cnt; ++i) {
        WCHAR row[300];
        row[0] = 0u;
        const WCHAR *wn = g_rem_items[i].wname;
        if (g_rem_items[i].attr & 0x10u) {
            yl_wcat(row, LTXT(u"[DIR] ", u"[目录] "), 300u);
            yl_wcat(row, wn, 300u);
        } else {
            yl_wcat(row, wn, 300u);
            yl_wcat_ascii(row, "  (", 300u);
            yl_wcat_u32(row, g_rem_items[i].file_size, 300u);
            yl_wcat_ascii(row, " B)", 300u);
        }
        SendMessageW(g_lb_rem, LB_ADDSTRING, 0u, (LONG)(uintptr_t)row);
    }
    if (g_rem_cnt == 0u)
        SendMessageW(g_lb_rem, LB_ADDSTRING, 0u, (LONG)(uintptr_t)LTXT(u"(Directory is empty)", u"(当前目录为空)"));
    else
        SendMessageW(g_lb_rem, LB_SETCURSEL, 0u, 0);
    SendMessageW(g_lb_rem, WM_SETREDRAW, 1u, 0);
    if (g_cur_tab == TAB_USB) InvalidateRect(g_lb_rem, 0, 1);
}

static void refresh_loc_dir(void)
{
    if (!g_lb_loc) return;
    SendMessageW(g_lb_loc, WM_SETREDRAW, 0u, 0);
    SendMessageW(g_lb_loc, LB_RESETCONTENT, 0u, 0);
    g_loc_cnt = 0u;

    WCHAR pat[280];
    yl_wcpy(pat, g_loc_dir, 280u);
    DWORD n = yl_wlen(pat);
    if (n > 0u && pat[n - 1u] != '\\') yl_wcat_ascii(pat, "\\", 280u);
    yl_wcat_ascii(pat, "*.*", 280u);

    WIN32_FIND_DATAW fd;
    yl_zero(&fd, sizeof(fd));
    HANDLE hf = FindFirstFileW(pat, &fd);
    if (hf != INVALID_HANDLE_VALUE) {
        do {
            if (fd.cFileName[0] == '.' && fd.cFileName[1] == 0u) continue;
            if (g_loc_cnt >= YL_MAX_DIR_ITEMS) break;
            LOC_ITEM *it = &g_loc_items[g_loc_cnt++];
            it->is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? 1u : 0u;
            it->size   = fd.nFileSizeLow;
            yl_wcpy(it->name, fd.cFileName, 128u);

            WCHAR row[160];
            row[0] = 0u;
            if (it->is_dir) {
                yl_wcat(row, LTXT(u"[DIR] ", u"[目录] "), 160u);
                yl_wcat(row, it->name, 160u);
            } else {
                yl_wcat(row, it->name, 160u);
                yl_wcat_ascii(row, "  (", 160u);
                yl_wcat_u32(row, it->size, 160u);
                yl_wcat_ascii(row, " B)", 160u);
            }
            SendMessageW(g_lb_loc, LB_ADDSTRING, 0u, (LONG)(uintptr_t)row);
        } while (FindNextFileW(hf, &fd));
        FindClose(hf);
    }
    if (g_loc_cnt > 0u)
        SendMessageW(g_lb_loc, LB_SETCURSEL, 0u, 0);
    SendMessageW(g_lb_loc, WM_SETREDRAW, 1u, 0);
    if (g_cur_tab == TAB_USB) InvalidateRect(g_lb_loc, 0, 1);
}

static void populate_usb_tree_popup(void)
{
    if (!g_tree_list) return;
    SendMessageW(g_tree_list, LB_RESETCONTENT, 0u, 0);
    query_usb_all();
    if (g_cur_tab == TAB_USB && g_rem_bctx[g_cur_slot].media_id == 0u) {
        refresh_slot_combo();
        refresh_rem_dir();
        if (g_page) InvalidateRect(g_page, 0, 0);
    }
    if (!g_usb_ok) {
        SendMessageW(g_tree_list, LB_ADDSTRING, 0u,
                     (LONG)(uintptr_t)LTXT(u"[USB8089.SYS driver not loaded]", u"[USB8089.SYS 驱动未加载]"));
        return;
    }
    for (DWORD i = 0u; i < g_usb_st.hc_count && i < USB8089_MAX_HCS; ++i) {
        const USB8089_HC_INFO *hc = &g_usb_st.hcs[i];
        WCHAR line[180];
        yl_wcpy(line, u"[HC", 180u);
        yl_wcat_u32(line, i, 180u);
        yl_wcat_ascii(line, "] ", 180u);
        yl_wcat_ascii(line, (hc->vendor_dev == 0x20941022u || hc->vendor_dev == 0x20951022u) ? "CS5536 " : "NEC ", 180u);
        yl_wcat_ascii(line, (hc->type == 2u) ? "EHCI 2.0" : "OHCI 1.1", 180u);
        yl_wcat_ascii(line, "  BAR0=0x", 180u);
        yl_wcat_hex(line, hc->bar0, 8u, 180u);
        yl_wcat_ascii(line, "  IRQ=", 180u);
        yl_wcat_u32(line, hc->irq_count, 180u);
        yl_wcat(line, LTXT(u"  Ports=", u"  端口数="), 180u);
        yl_wcat_u32(line, hc->num_ports, 180u);
        SendMessageW(g_tree_list, LB_ADDSTRING, 0u, (LONG)(uintptr_t)line);

        for (DWORD d = 0u; d < USB8089_MAX_DEVS; ++d) {
            const USB8089_DEV_INFO *dv = &g_usb_devs[d];
            if (!dv->active || dv->hc_index != i) continue;
            WCHAR dl[180], prod[40];
            yl_wcpy(dl, u"  +- Port ", 180u);
            yl_wcat_u32(dl, dv->port, 180u);
            yl_wcat_ascii(dl, (dv->speed == 2u) ? " [480M] Addr " : ((dv->speed == 0u) ? " [1.5M] Addr " : " [12M]  Addr "), 180u);
            yl_wcat_u32(dl, dv->usb_addr, 180u);
            yl_wcat_ascii(dl, "  ", 180u);
            yl_wcat_hex(dl, (dv->vid_pid >> 16) & 0xffffu, 4u, 180u);
            yl_wcat_ascii(dl, ":", 180u);
            yl_wcat_hex(dl, dv->vid_pid & 0xffffu, 4u, 180u);
            yl_wcat_ascii(dl, "  ", 180u);
            yl_zero(prod, sizeof(prod));
            MultiByteToWideChar(0u, 0u, dv->product, -1, prod, 38);
            yl_wcat(dl, prod[0] ? prod : u"USB Device", 180u);
            if (dv->driver_role == 1u) yl_wcat(dl, LTXT(u" -> USB Hub", u" -> USB 集线器"), 180u);
            else if (dv->driver_role == 2u) yl_wcat(dl, LTXT(u" -> HID Keyboard", u" -> HID 键盘"), 180u);
            else if (dv->driver_role == 3u) yl_wcat(dl, LTXT(u" -> HID Mouse", u" -> HID 鼠标"), 180u);
            else if (dv->driver_role == 4u && dv->slot_assigned < 3u) {
                yl_wcat(dl, LTXT(u" -> Storage ", u" -> 存储槽位 "), 180u);
                yl_wcat_ascii(dl, (dv->slot_assigned == 0u) ? "S:" : ((dv->slot_assigned == 1u) ? "U:" : "V:"), 180u);
            } else if (dv->driver_role == 5u || dv->vid_pid == 0x0bda8189u) {
                yl_wcat(dl, LTXT(u" -> Wireless LAN", u" -> 无线网卡"), 180u);
            }
            SendMessageW(g_tree_list, LB_ADDSTRING, 0u, (LONG)(uintptr_t)dl);
        }
    }
}

static LONG usb_tree_wnd_proc(HWND hwnd, UINT msg, UINT wp, LONG lp)
{
    if (msg == WM_CREATE) {
        g_tree_list = CreateWindowExW(WS_EX_CLIENTEDGE, u"LISTBOX", u"",
                                      WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOINTEGRALHEIGHT,
                                      12, 32, 540, 168, hwnd, (HMENU)(uintptr_t)ID_TREE_LIST, g_inst, 0);
        g_tree_btn_ref = CreateWindowExW(0u, u"BUTTON", LTXT(u"Re&fresh", u"刷新(&F)"),
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                         380, 208, 82, 24, hwnd, (HMENU)(uintptr_t)ID_TREE_REFRESH, g_inst, 0);
        g_tree_btn_cls = CreateWindowExW(0u, u"BUTTON", LTXT(u"&Close", u"关闭(&C)"),
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                         470, 208, 82, 24, hwnd, (HMENU)(uintptr_t)ID_TREE_CLOSE, g_inst, 0);
        SendMessageW(g_tree_list, WM_SETFONT, (UINT)(uintptr_t)g_font_mono, 1);
        SendMessageW(g_tree_btn_ref, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);
        SendMessageW(g_tree_btn_cls, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);
        populate_usb_tree_popup();
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        FillRect(hdc, &ps.rcPaint, g_br_face);
        HGDIOBJ oldf = SelectObject(hdc, g_font);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, GetSysColor(COLOR_BTNTEXT));
        yl_text_out(hdc, 12, 11, LTXT(u"Enumerated PCI USB Host Controllers & Attached Device Topology:",
                                      u"已枚举的 PCI 主机控制器与各端口挂载的 USB 设备拓扑："));
        SelectObject(hdc, oldf);
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_COMMAND) {
        WORD id = (WORD)(wp & 0xffffu);
        if (id == ID_TREE_REFRESH) { populate_usb_tree_popup(); return 0; }
        if (id == ID_TREE_CLOSE || id == 2u) {
            DestroyWindow(hwnd);
            g_tree_wnd = 0; g_tree_list = 0; g_tree_btn_ref = 0; g_tree_btn_cls = 0;
            return 0;
        }
    }
    if (msg == WM_CLOSE) {
        DestroyWindow(hwnd);
        g_tree_wnd = 0; g_tree_list = 0; g_tree_btn_ref = 0; g_tree_btn_cls = 0;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void show_usb_tree_popup(void)
{
    if (g_tree_wnd) {
        populate_usb_tree_popup();
        ShowWindow(g_tree_wnd, SW_SHOW);
        return;
    }
    INT sw = GetSystemMetrics(SM_CXSCREEN);
    INT sh = GetSystemMetrics(SM_CYSCREEN);
    g_tree_wnd = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE,
                                 u"YL8089_NT4_USBTREE_CLS",
                                 u"8089B USB Bus & Device Topology",
                                 WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                 (sw - 572) / 2, (sh - 270) / 2, 572, 270,
                                 g_hwnd, 0, g_inst, 0);
    yl_bind_window_icons(g_tree_wnd, g_inst);
}

/* ============================================================================
 * Tab 3: Audio Helpers (ACTEST + Async MME WaveOut Player)
 * ============================================================================ */
static void query_audio_status(void)
{
    HANDLE h = open_drv("\\\\.\\CS5536AC0");
    if (h != INVALID_HANDLE_VALUE) {
        DWORD ret = 0u;
        g_aud_ok = DeviceIoControl(h, IOCTL_CS5536_GET_STATUS, 0, 0u, g_aud_st, sizeof(g_aud_st), &ret, 0) &&
                   (ret >= sizeof(g_aud_st));
        CloseHandle(h);
    } else {
        g_aud_ok = 0u;
    }
    WAVEOUTCAPSW caps;
    yl_zero(&caps, sizeof(caps));
    if (waveOutGetNumDevs() > 0u && waveOutGetDevCapsW(0u, &caps, sizeof(caps)) == 0u) {
        yl_wcpy(g_mme_name, caps.szPname, 48u);
    } else {
        yl_wcpy(g_mme_name, LTXT(u"(No MME audio device registered)", u"(未注册 MME 音频设备)"), 48u);
    }
}

static void stop_wav_playback(void)
{
    if (g_hwo) {
        waveOutReset(g_hwo);
        if (g_whdr.dwFlags & WHDR_PREPARED)
            waveOutUnprepareHeader(g_hwo, &g_whdr, sizeof(g_whdr));
        waveOutClose(g_hwo);
        g_hwo = 0;
    }
    g_wav_state = 0u;
    g_wav_cur_bytes = 0u;
    if (g_prog_wav) SendMessageW(g_prog_wav, PBM_SETPOS, 0u, 0);
}

static BOOL start_wav_playback(const WCHAR *path)
{
    stop_wav_playback();
    HANDLE hf = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (hf == INVALID_HANDLE_VALUE) return 0u;
    DWORD sz = GetFileSize(hf, 0);
    if (sz < 44u) { CloseHandle(hf); return 0u; }
    if (sz > sizeof(g_wav_buf)) sz = sizeof(g_wav_buf);
    DWORD rd = 0u;
    if (!ReadFile(hf, g_wav_buf, sz, &rd, 0) || rd < 44u) { CloseHandle(hf); return 0u; }
    CloseHandle(hf);

    if (yl_rd32(&g_wav_buf[0]) != 0x46464952u /* RIFF */ ||
        yl_rd32(&g_wav_buf[8]) != 0x45564157u /* WAVE */)
        return 0u;

    WAVEFORMATEX wfx;
    yl_zero(&wfx, sizeof(wfx));
    DWORD pos = 12u, data_off = 0u, data_len = 0u;
    while (pos + 8u <= rd) {
        DWORD cid = yl_rd32(&g_wav_buf[pos]);
        DWORD csz = yl_rd32(&g_wav_buf[pos + 4u]);
        pos += 8u;
        if (cid == 0x20746d66u /* 'fmt ' */ && csz >= 16u && pos + 16u <= rd) {
            wfx.wFormatTag      = yl_rd16(&g_wav_buf[pos + 0u]);
            wfx.nChannels       = yl_rd16(&g_wav_buf[pos + 2u]);
            wfx.nSamplesPerSec  = yl_rd32(&g_wav_buf[pos + 4u]);
            wfx.nAvgBytesPerSec = yl_rd32(&g_wav_buf[pos + 8u]);
            wfx.nBlockAlign     = yl_rd16(&g_wav_buf[pos + 12u]);
            wfx.wBitsPerSample  = yl_rd16(&g_wav_buf[pos + 14u]);
        } else if (cid == 0x61746164u /* 'data' */) {
            data_off = pos;
            data_len = (pos + csz <= rd) ? csz : (rd - pos);
            break;
        }
        pos += (csz + 1u) & ~1u;
    }
    if (wfx.wFormatTag != 1u || data_off == 0u || data_len == 0u)
        return 0u;

    if (waveOutOpen(&g_hwo, 0xffffffffu /* WAVE_MAPPER */, &wfx, 0u, 0u, 0u) != 0u) {
        if (waveOutOpen(&g_hwo, 0u, &wfx, 0u, 0u, 0u) != 0u)
            return 0u;
    }
    yl_zero(&g_whdr, sizeof(g_whdr));
    g_whdr.lpData         = (char *)&g_wav_buf[data_off];
    g_whdr.dwBufferLength = data_len;
    g_wav_data_len        = data_len;
    g_wav_cur_bytes       = 0u;

    if (waveOutPrepareHeader(g_hwo, &g_whdr, sizeof(g_whdr)) != 0u ||
        waveOutWrite(g_hwo, &g_whdr, sizeof(g_whdr)) != 0u) {
        stop_wav_playback();
        return 0u;
    }
    g_wav_state = 1u;
    return 1u;
}

/* ============================================================================
 * Dynamic UI Language Refresh Across All Controls & Tabs
 * ============================================================================ */
static void refresh_sec_combo(void)
{
    if (!g_cb_sec) return;
    LONG cur = SendMessageW(g_cb_sec, CB_GETCURSEL, 0u, 0);
    if (cur < 0) cur = 0;
    SendMessageW(g_cb_sec, CB_RESETCONTENT, 0u, 0);
    SendMessageW(g_cb_sec, CB_ADDSTRING, 0u,
                 (LONG)(uintptr_t)LTXT(u"Auto / WPA2-PSK (AES/TKIP)", u"自动 / WPA2-PSK (AES/TKIP)"));
    SendMessageW(g_cb_sec, CB_ADDSTRING, 0u,
                 (LONG)(uintptr_t)u"WEP-40 / WEP-104");
    SendMessageW(g_cb_sec, CB_ADDSTRING, 0u,
                 (LONG)(uintptr_t)LTXT(u"Open Network (No Password)", u"开放网络 (无密码)"));
    SendMessageW(g_cb_sec, CB_SETCURSEL, (UINT)cur, 0);
}

static void refresh_lang_combo(void)
{
    if (!g_cb_lang) return;
    g_updating_lang_cb = 1u;
    SendMessageW(g_cb_lang, CB_RESETCONTENT, 0u, 0);
    if (g_zh_installed) {
        SendMessageW(g_cb_lang, CB_ADDSTRING, 0u, (LONG)(uintptr_t)u"English (Default)");
        SendMessageW(g_cb_lang, CB_ADDSTRING, 0u, (LONG)(uintptr_t)u"简体中文 (Simplified Chinese)");
        SendMessageW(g_cb_lang, CB_SETCURSEL, (g_lang == LANG_ZH) ? 1u : 0u, 0);
        EnableWindow(g_cb_lang, 1);
    } else {
        SendMessageW(g_cb_lang, CB_ADDSTRING, 0u, (LONG)(uintptr_t)u"English (Chinese pack not installed)");
        SendMessageW(g_cb_lang, CB_SETCURSEL, 0u, 0);
        EnableWindow(g_cb_lang, 0);
    }
    g_updating_lang_cb = 0u;
}

static void apply_control_texts_and_fonts(void)
{
    /* Keep OS non-client window titlebar pure ASCII so English NT 4.0 CaptionFont
     * (MS Sans Serif, ACP 1252) never renders missing-glyph bars in titlebar/taskbar! */
    SetWindowTextW(g_hwnd, u"8089B Control Center");

    /* Update native SysTabControl32 titles & font */
    if (g_tab) {
        SendMessageW(g_tab, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);
        for (INT i = 0; i < TAB_COUNT; ++i) {
            TC_ITEMW ti;
            yl_zero(&ti, sizeof(ti));
            ti.mask    = TCIF_TEXT;
            ti.pszText = (WCHAR *)tab_title(i);
            SendMessageW(g_tab, TCM_SETITEMW, (UINT)i, (LONG)(uintptr_t)&ti);
        }
    }

    if (g_status) {
        SendMessageW(g_status, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);
        SendMessageW(g_status, SB_SETTEXTW, 0u, (LONG)(uintptr_t)g_status_txt);
        SendMessageW(g_status, SB_SETTEXTW, 1u,
                     (LONG)(uintptr_t)LTXT(u"8089B Control Center", u"8089B 控制中心"));
        SendMessageW(g_status, SB_SETTEXTW, 2u, (LONG)(uintptr_t)u"Loongson-2F MIPS");
    }

    for (DWORD i = 0u; i < g_ctrl_cnt; ++i) {
        BYTE fk = g_ctrls[i].font_kind;
        HFONT hf = (fk == 1u) ? g_font : ((fk == 2u) ? g_font_mono : g_font);
        SendMessageW(g_ctrls[i].h, WM_SETFONT, (UINT)(uintptr_t)hf,
                     (g_ctrls[i].tab == g_cur_tab) ? 1 : 0);
    }

    /* Tab 0 */
    SetWindowTextW(g_btn_pwr_ref, LTXT(u"Re&fresh", u"刷新状态(&F)"));
    SetWindowTextW(g_btn_brt_dn,  LTXT(u"- Darker (&D)", u"调暗一级(&D)"));
    SetWindowTextW(g_btn_brt_up,  LTXT(u"+ Brighter (&U)", u"调亮一级(&U)"));
    SetWindowTextW(g_btn_pwr_off, LTXT(u"Soft &Power-Off...", u"软关机断电(&P)..."));
    SetWindowTextW(g_btn_pwr_reb, LTXT(u"EC Hard Re&boot...", u"EC 硬件重启(&B)..."));

    /* Tab 1 */
    update_rf_btn_text();
    SetWindowTextW(g_btn_wscan,   LTXT(u"&Scan APs", u"扫描热点(&S)"));
    SetWindowTextW(g_chk_hidden,  LTXT(u"Hidden", u"隐藏网络"));
    SetWindowTextW(g_btn_wconn,   LTXT(u"&Connect", u"连接网络(&C)"));
    SetWindowTextW(g_btn_wdisc,   LTXT(u"&Disconnect", u"断开连接(&D)"));
    SetWindowTextW(g_btn_wsave,   LTXT(u"Sa&ve Boot Profile", u"保存自连(&V)"));
    SetWindowTextW(g_btn_wforget, LTXT(u"&Forget Profile", u"清除配置(&F)"));
    if (g_cur_tab == TAB_WIFI) {
        refresh_sec_combo();
        populate_wifi_listbox();
    }

    /* Tab 2 */
    SetWindowTextW(g_btn_umode,   LTXT(u"&Mode", u"切换模式(&M)"));
    SetWindowTextW(g_btn_ureload, LTXT(u"&Rescan", u"重新加载(&R)"));
    SetWindowTextW(g_btn_usync,   LTXT(u"S&ync Cache", u"刷新缓存(&Y)"));
    SetWindowTextW(g_btn_ueject,  LTXT(u"&Eject", u"安全弹出(&E)"));
    SetWindowTextW(g_btn_upull,   LTXT(u"<- Copy In", u"<- 拷入本地"));
    SetWindowTextW(g_btn_upush,   LTXT(u"Copy Out ->", u"拷入U盘 ->"));
    SetWindowTextW(g_btn_ulocchg, LTXT(u"Dir...", u"切换..."));
    if (g_cur_tab == TAB_USB) {
        refresh_slot_combo();
        refresh_rem_dir();
        refresh_loc_dir();
    }

    /* Tab 3 */
    SetWindowTextW(g_btn_atone,   LTXT(u"Play 440Hz+880Hz &Tone", u"播放 440Hz+880Hz 测试音(&T)"));
    SetWindowTextW(g_btn_abrowse, LTXT(u"Browse...", u"浏览..."));
    SetWindowTextW(g_btn_aplay,   LTXT(u"&Play", u"播放(&P)"));
    SetWindowTextW(g_btn_apause,  LTXT(u"Pa&use", u"暂停(&U)"));
    SetWindowTextW(g_btn_aresume, LTXT(u"&Resume", u"继续(&G)"));
    SetWindowTextW(g_btn_astop,   LTXT(u"&Stop", u"停止(&S)"));
    if (g_cur_tab == TAB_AUD)
        query_audio_status();

    /* Tab 4 */
    SetWindowTextW(g_btn_wshow,  LTXT(u"Show Banner", u"显示顶部横幅"));
    SetWindowTextW(g_btn_whide,  LTXT(u"Hide Banner", u"关闭顶部横幅"));
    SetWindowTextW(g_btn_aref,   LTXT(u"Refresh", u"刷新"));
    SetWindowTextW(g_btn_ec_rd,  LTXT(u"Read", u"读"));
    SetWindowTextW(g_btn_ec_wr,  LTXT(u"Write", u"写"));
    SetWindowTextW(g_btn_ec_dmp, u"Dump");
    if (g_cur_tab == TAB_ADV) {
        refresh_lang_combo();
        WCHAR wa[24]; yl_zero(wa, sizeof(wa));
        if (g_ed_ec_addr) GetWindowTextW(g_ed_ec_addr, wa, 20);
        refresh_ec_dump(wa[0] ? parse_hex_w(wa) : 0xF450u);
    }

    if (g_tree_wnd) {
        SetWindowTextW(g_tree_wnd, u"8089B USB Bus & Device Topology");
        if (g_tree_list) SendMessageW(g_tree_list, WM_SETFONT, (UINT)(uintptr_t)g_font_mono, 1);
        if (g_tree_btn_ref) {
            SendMessageW(g_tree_btn_ref, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);
            SetWindowTextW(g_tree_btn_ref, LTXT(u"Re&fresh", u"刷新(&F)"));
        }
        if (g_tree_btn_cls) {
            SendMessageW(g_tree_btn_cls, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);
            SetWindowTextW(g_tree_btn_cls, LTXT(u"&Close", u"关闭(&C)"));
        }
        populate_usb_tree_popup();
        InvalidateRect(g_tree_wnd, 0, 1);
        UpdateWindow(g_tree_wnd);
    }

    if (g_tab)  InvalidateRect(g_tab, 0, 1);
    if (g_page) { InvalidateRect(g_page, 0, 1); UpdateWindow(g_page); }
    InvalidateRect(g_hwnd, 0, 1);
    UpdateWindow(g_hwnd);
}

static void apply_ui_language(DWORD new_lang)
{
    g_zh_installed = detect_zh_support();
    if (new_lang == LANG_ZH && !g_zh_installed) {
        new_lang = LANG_EN;
        MessageBoxW(g_hwnd,
                    u"Simplified Chinese Display Support is not installed.\r\n"
                    u"Run 'Yeeloong 8089B Setup' and install 'Simplified Chinese Display Support' first.",
                    u"8089B Control Center", MB_OK | MB_ICONINFORMATION);
    }
    g_lang = new_lang;
    save_lang_pref(g_lang);
    select_active_fonts();
    apply_control_texts_and_fonts();
    set_status_bar(LTXT(u"UI language switched to English.",
                        u"界面语言已切换为简体中文。"));
}

/* ============================================================================
 * Tab Switching & Native Win32 4.0 Rendering
 * ============================================================================ */
static void switch_tab(INT new_tab)
{
    if (new_tab < 0 || new_tab >= TAB_COUNT || new_tab == g_cur_tab) return;
    g_cur_tab = new_tab;
    if (g_tab && (INT)SendMessageW(g_tab, TCM_GETCURSEL, 0u, 0) != new_tab)
        SendMessageW(g_tab, TCM_SETCURSEL, (UINT)new_tab, 0);

    for (DWORD i = 0u; i < g_ctrl_cnt; ++i)
        ShowWindow(g_ctrls[i].h, (g_ctrls[i].tab == g_cur_tab) ? SW_SHOW : SW_HIDE);

    if (new_tab == TAB_PWR)  query_power_and_cache();
    if (new_tab == TAB_WIFI) { query_wifi_status(); refresh_sec_combo(); populate_wifi_listbox(); }
    if (new_tab == TAB_USB)  { query_usb_all(); refresh_slot_combo(); refresh_rem_dir(); refresh_loc_dir(); }
    if (new_tab == TAB_AUD)  query_audio_status();
    if (new_tab == TAB_ADV)  {
        g_zh_installed = detect_zh_support();
        refresh_lang_combo();
        query_power_and_cache();
        query_usb_all();
        WCHAR wa[24]; yl_zero(wa, sizeof(wa));
        if (g_ed_ec_addr) GetWindowTextW(g_ed_ec_addr, wa, 20);
        refresh_ec_dump(wa[0] ? parse_hex_w(wa) : 0xF450u);
    }

    WCHAR msg[96];
    if (g_lang == LANG_ZH) {
        yl_wcpy(msg, u"当前选项卡：「", 96u);
        yl_wcat(msg, tab_title(new_tab), 96u);
        yl_wcat(msg, u"」", 96u);
    } else {
        yl_wcpy(msg, u"Active tab: ", 96u);
        yl_wcat(msg, tab_title(new_tab), 96u);
    }
    set_status_bar(msg);
    if (g_page) {
        InvalidateRect(g_page, 0, 1);
        UpdateWindow(g_page);
    }
}

static void paint_tab_pwr(HDC hdc)
{
    yl_draw_group(hdc, 18, 40, 332, 264,
                  LTXT(u"Battery & Thermal Status", u"电池供电与散热状态"), g_font);
    yl_draw_group(hdc, 360, 40, 338, 128,
                  LTXT(u"LCD Backlight Brightness (0..8)", u"LCD 屏幕背光亮度调节 (0 ~ 8 级)"), g_font);
    yl_draw_group(hdc, 360, 178, 338, 126,
                  LTXT(u"Notebook Hardware Power Control", u"笔记本硬件电源控制"), g_font);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, YL_CLR_DKSHADOW);
    SelectObject(hdc, g_font);

    if (!g_pwr_ok) {
        yl_text_out(hdc, 30, 68, LTXT(u"Status: YLPOWER driver not loaded (run Setup first)",
                                      u"状态：未检测到 YLPOWER 驱动（请先运行安装程序）"));
    } else if (g_pwr_info[3] == 0xffu && g_pwr_info[8] == 0xffu && g_pwr_info[11] == 0xffffu) {
        yl_text_out(hdc, 30, 64, LTXT(u"AC Adapter:", u"外接适配器 (AC)："));
        SetTextColor(hdc, YL_CLR_NAVY);
        yl_text_out(hdc, 152, 64, LTXT(u"AC Direct (No physical EC chip)", u"交流直供 (未检测到物理 EC 芯片)"));
        SetTextColor(hdc, YL_CLR_DKSHADOW);
        yl_text_out(hdc, 30, 88,  LTXT(u"Battery Charge:", u"电池剩余电量："));
        yl_text_out(hdc, 152, 88, u"N/A");
        yl_text_out(hdc, 30, 138, LTXT(u"Battery Voltage:", u"电池端电压："));
        yl_text_out(hdc, 152, 138, u"-- mV");
        yl_text_out(hdc, 30, 162, LTXT(u"Battery Current:", u"充放电电流："));
        yl_text_out(hdc, 152, 162, u"-- mA");
        yl_text_out(hdc, 30, 186, LTXT(u"CPU Temperature:", u"处理器温度："));
        yl_text_out(hdc, 152, 186, u"-- C");
        yl_text_out(hdc, 30, 210, LTXT(u"Cooling Fan:", u"散热风扇状态："));
        yl_text_out(hdc, 152, 210, LTXT(u"No physical EC", u"未连接物理 EC"));

        yl_text_out(hdc, 374, 66, LTXT(u"Current Level:", u"当前背光等级："));
        SetTextColor(hdc, YL_CLR_NAVY);
        yl_text_out(hdc, 492, 66, LTXT(u"N/A (Simulated environment)", u"N/A (无物理 EC 背光)"));
        SetTextColor(hdc, YL_CLR_DKSHADOW);
    } else {
        BOOL ac_on = (g_pwr_info[8] & 1u) ? 1u : 0u;
        BOOL chg   = (g_pwr_info[10] != 0u) ? 1u : 0u;
        yl_text_out(hdc, 30, 64, LTXT(u"AC Adapter:", u"外接适配器 (AC)："));
        SetTextColor(hdc, YL_CLR_NAVY);
        if (ac_on) {
            yl_text_out(hdc, 152, 64, chg ? LTXT(u"Plugged In / Charging", u"已接入 / 正在充电")
                                          : LTXT(u"Plugged In", u"已接入"));
        } else {
            yl_text_out(hdc, 152, 64, LTXT(u"On Battery Power", u"未接入 (电池供电)"));
        }
        SetTextColor(hdc, YL_CLR_DKSHADOW);

        DWORD cap = g_pwr_info[13], full = g_pwr_info[14];
        DWORD pct = (full > 0u) ? ((cap * 100u) / full) : 0u;
        if (pct > 100u) pct = 100u;
        WCHAR btxt[80];
        btxt[0] = 0u;
        yl_wcat_u32(btxt, pct, 80u);
        yl_wcat_ascii(btxt, " % (", 80u);
        yl_wcat_u32(btxt, cap, 80u);
        yl_wcat_ascii(btxt, " / ", 80u);
        yl_wcat_u32(btxt, full, 80u);
        yl_wcat_ascii(btxt, ")", 80u);
        yl_text_out(hdc, 30, 88, LTXT(u"Battery Charge:", u"电池剩余电量："));
        SetTextColor(hdc, YL_CLR_NAVY);
        yl_text_out(hdc, 152, 88, btxt);
        SetTextColor(hdc, YL_CLR_DKSHADOW);

        WCHAR vtxt[64];
        vtxt[0] = 0u; yl_wcat_u32(vtxt, g_pwr_info[11], 64u); yl_wcat_ascii(vtxt, " mV", 64u);
        yl_text_out(hdc, 30, 138, LTXT(u"Battery Voltage:", u"电池端电压："));
        yl_text_out(hdc, 152, 138, vtxt);

        vtxt[0] = 0u; yl_wcat_s32(vtxt, (LONG)(int16_t)(g_pwr_info[12] & 0xffffu), 64u); yl_wcat_ascii(vtxt, " mA", 64u);
        yl_text_out(hdc, 30, 162, LTXT(u"Battery Current:", u"充放电电流："));
        yl_text_out(hdc, 152, 162, vtxt);

        vtxt[0] = 0u; yl_wcat_u32(vtxt, g_pwr_info[3], 64u); yl_wcat_ascii(vtxt, " C", 64u);
        yl_text_out(hdc, 30, 186, LTXT(u"CPU Temperature:", u"处理器温度："));
        SetTextColor(hdc, YL_CLR_NAVY);
        yl_text_out(hdc, 152, 186, vtxt);
        SetTextColor(hdc, YL_CLR_DKSHADOW);

        yl_text_out(hdc, 30, 210, LTXT(u"Cooling Fan:", u"散热风扇状态："));
        yl_text_out(hdc, 152, 210, g_pwr_info[4] ? LTXT(u"EC Auto Thermal", u"EC 自动温控")
                                                 : LTXT(u"Manual Mode", u"手动模式"));

        WCHAR blbl[64];
        if (g_lang == LANG_ZH) {
            yl_wcpy(blbl, u"第 ", 64u);
            yl_wcat_u32(blbl, g_pwr_info[1], 64u);
            yl_wcat(blbl, u" 级 (共 8 级)", 64u);
        } else {
            yl_wcpy(blbl, u"Level ", 64u);
            yl_wcat_u32(blbl, g_pwr_info[1], 64u);
            yl_wcat_ascii(blbl, " of 8", 64u);
        }
        yl_text_out(hdc, 374, 66, LTXT(u"Current Level:", u"当前背光等级："));
        SetTextColor(hdc, YL_CLR_NAVY);
        yl_text_out(hdc, 492, 66, blbl);
        SetTextColor(hdc, YL_CLR_DKSHADOW);
    }

    yl_text_out(hdc, 374, 206, LTXT(u"Immediate GPIO0 soft power-off or KB3310B EC reset:",
                                    u"直接切断整机电源或执行 EC 硬件复位重启："));
}

static void paint_tab_wifi(HDC hdc)
{
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, YL_CLR_DKSHADOW);
    SelectObject(hdc, g_font);
    yl_text_out(hdc, 18, 46, LTXT(u"Nearby 2.4GHz APs (Ch 1..13):", u"周边 2.4GHz 热点 (信道 1~13)："));

    yl_fill_rect_clr(hdc, 18, 275, 390, 24, YL_CLR_LIGHTBG);
    yl_draw_bevel(hdc, 18, 275, 390, 24, 1, 0);

    WCHAR ltxt[128];
    if (!g_wifi_ok) {
        yl_wcpy(ltxt, LTXT(u"RTL8187B Wireless LAN driver not active", u"未检测到 RTL8187B 无线网卡"), 128u);
    } else if (!g_wifi_st.rf_on) {
        yl_wcpy(ltxt, LTXT(u"Hardware RF radio switch is OFF", u"硬件射频电源已关闭"), 128u);
    } else if (g_wifi_st.state == WIFI_STATE_CONNECTED) {
        WCHAR ws[40]; yl_zero(ws, sizeof(ws));
        MultiByteToWideChar(active_mb_cp(), 0u, g_wifi_st.ssid, -1, ws, 38);
        yl_wcpy(ltxt, LTXT(u"Connected \"", u"已连接 \""), 128u);
        yl_wcat(ltxt, ws, 128u);
        yl_wcat_ascii(ltxt, "\" | Ch ", 128u);
        yl_wcat_u32(ltxt, g_wifi_st.cur_channel, 128u);
        yl_wcat_ascii(ltxt, " | ", 128u);
        yl_wcat_s32(ltxt, g_wifi_st.rssi_dbm, 128u);
        yl_wcat_ascii(ltxt, "dBm | TX:", 128u);
        yl_wcat_u32(ltxt, g_wifi_st.tx_pkts, 128u);
        yl_wcat_ascii(ltxt, " RX:", 128u);
        yl_wcat_u32(ltxt, g_wifi_st.rx_pkts, 128u);
    } else {
        yl_wcpy(ltxt, LTXT(u"Disconnected (select AP above or enter hidden SSID)",
                           u"未连接 (射频已开启，可从列表选择或输入隐藏 SSID)"), 128u);
    }
    yl_text_out(hdc, 24, 281, ltxt);

    yl_draw_group(hdc, 418, 40, 280, 196,
                  LTXT(u"Connection & Boot Auto-Connect", u"热点连接与开机自动重连"), g_font);
    yl_text_out(hdc, 428, 64, LTXT(u"Network SSID:", u"网络名称 (SSID)："));
    yl_text_out(hdc, 428, 114, LTXT(u"Security Mode:", u"安全类型："));
    yl_text_out(hdc, 428, 166, LTXT(u"Passphrase / Key:", u"无线密钥："));
}

static void paint_tab_usb(HDC hdc)
{
    yl_fill_rect_clr(hdc, 18, 40, 680, 28, YL_CLR_LIGHTBG);
    yl_draw_bevel(hdc, 18, 40, 680, 28, 1, 0);

    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, g_font);
    SetTextColor(hdc, YL_CLR_DKSHADOW);
    yl_text_out(hdc, 26, 48, LTXT(u"USB Bus:", u"总线状态:"));

    WCHAR bsum[128];
    if (!g_usb_ok) {
        yl_wcpy(bsum, LTXT(u"USB8089 not loaded [Details]", u"USB8089 驱动未加载 [查看详情]"), 128u);
    } else {
        bsum[0] = 0u;
        yl_wcat_u32(bsum, g_usb_st.hc_count, 128u);
        yl_wcat(bsum, LTXT(u" HCs / ", u" 控制器 / "), 128u);
        yl_wcat_u32(bsum, g_usb_st.dev_count, 128u);
        yl_wcat(bsum, LTXT(u" Devs [Details]", u" 设备在线 [查看详情]"), 128u);
    }
    SetTextColor(hdc, YL_CLR_NAVY);
    yl_text_out(hdc, 90, 48, bsum);

    SetTextColor(hdc, YL_CLR_DKSHADOW);
    yl_text_out(hdc, 304, 48, LTXT(u"| Mode:", u"| 模式:"));
    SetTextColor(hdc, YL_CLR_NAVY);
    yl_text_out(hdc, 354, 48, (g_usb_ok && g_usb_st.force_ohci)
                              ? LTXT(u"OHCI 1.1 Only", u"兼容 (OHCI 1.1)")
                              : LTXT(u"Auto (EHCI+OHCI)", u"高速 (EHCI+OHCI)"));
    SetTextColor(hdc, YL_CLR_DKSHADOW);

    yl_text_out(hdc, 18, 80, LTXT(u"Storage Slot:", u"存储槽位："));

    WCHAR rhdr[112];
    yl_wcpy(rhdr, LTXT(u"USB/SD Folder (", u"USB/SD 目录 ("), 112u);
    yl_wcat_ascii(rhdr, (g_cur_slot == 0u) ? "S:" : ((g_cur_slot == 1u) ? "U:" : "V:"), 112u);
    yl_wcat(rhdr, g_rem_dir_disp[g_cur_slot][0] ? g_rem_dir_disp[g_cur_slot] : u"\\", 112u);
    yl_wcat_ascii(rhdr, ")", 112u);
    yl_text_out(hdc, 18, 108, rhdr);

    WCHAR lhdr[128];
    yl_wcpy(lhdr, LTXT(u"Local Folder (", u"本地目录 ("), 128u);
    yl_wcat(lhdr, g_loc_dir, 128u);
    yl_wcat_ascii(lhdr, ")", 128u);
    yl_text_out(hdc, 412, 108, lhdr);
}

static void paint_tab_aud(HDC hdc)
{
    yl_draw_group(hdc, 18, 40, 332, 172,
                  LTXT(u"CS5536 AC'97 Kernel & Codec Status", u"CS5536 AC'97 内核与 Codec 状态"), g_font);
    yl_draw_group(hdc, 18, 222, 332, 82,
                  LTXT(u"Kernel DMA Direct Tone Test", u"内核 DMA 直通蜂鸣自检"), g_font);
    yl_draw_group(hdc, 360, 40, 338, 264,
                  LTXT(u"MME WaveOut PCM Playback Test", u"MME 波形文件回放测试"), g_font);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, YL_CLR_DKSHADOW);
    SelectObject(hdc, g_font);

    yl_text_out(hdc, 30, 68, u"AC'97 Codec:");
    SetTextColor(hdc, YL_CLR_NAVY);
    if (g_aud_ok && ((g_aud_st[1] >> 8) == 0x00414c47u))
        yl_text_out(hdc, 148, 68, u"Realtek ALC203 (0x414C4760)");
    else if (g_aud_ok)
        yl_text_out(hdc, 148, 68, LTXT(u"AC'97 Codec Online", u"AC'97 Codec 在线"));
    else
        yl_text_out(hdc, 148, 68, LTXT(u"CS5536AC driver not loaded", u"未检测到 CS5536AC 驱动"));
    SetTextColor(hdc, YL_CLR_DKSHADOW);

    yl_text_out(hdc, 30, 96, u"MME WaveOut:");
    yl_text_out(hdc, 148, 96, g_mme_name);

    yl_text_out(hdc, 30, 124, LTXT(u"Hardware Sample Rate:", u"硬件定频采样率："));
    yl_text_out(hdc, 160, 124, LTXT(u"48,000 Hz (16-bit Stereo)", u"48,000 Hz (16-bit 立体声)"));

    WCHAR cnts[80];
    yl_wcpy(cnts, u"IRQ=", 80u);
    yl_wcat_u32(cnts, g_aud_ok ? g_aud_st[2] : 0u, 80u);
    yl_wcat_ascii(cnts, " / ", 80u);
    yl_wcat_u32(cnts, g_aud_ok ? g_aud_st[3] : 0u, 80u);
    yl_wcat_ascii(cnts, " B", 80u);
    yl_text_out(hdc, 30, 152, LTXT(u"IRQs / Played Bytes:", u"中断 / 已播字节："));
    yl_text_out(hdc, 160, 152, cnts);

    yl_text_out(hdc, 30, 254, LTXT(u"Speaker Self-Test:", u"测试扬声器通路："));

    yl_text_out(hdc, 374, 66, LTXT(u"WAV Audio File:", u"WAV 音频文件："));

    WCHAR ptxt[64];
    DWORD pct = (g_wav_data_len > 0u) ? ((g_wav_cur_bytes * 100u) / g_wav_data_len) : 0u;
    if (pct > 100u) pct = 100u;
    if (g_wav_state == 1u)      yl_wcpy(ptxt, LTXT(u"Playing (", u"播放中 ("), 64u);
    else if (g_wav_state == 2u) yl_wcpy(ptxt, LTXT(u"Paused (",  u"已暂停 ("), 64u);
    else                        yl_wcpy(ptxt, LTXT(u"Stopped (", u"已停止 ("), 64u);
    yl_wcat_u32(ptxt, pct, 64u);
    yl_wcat_ascii(ptxt, "%)", 64u);

    yl_text_out(hdc, 374, 126, LTXT(u"DMA Playback Position:", u"硬件 DMA 播放位置："));
    yl_text_out(hdc, 570, 126, ptxt);

    yl_text_out(hdc, 374, 258, LTXT(u"Supports in-place pause/resume & system tray volume.",
                                    u"支持播放中途原地暂停、无缝续播与托盘音量调节。"));
}

static void paint_tab_adv(HDC hdc)
{
    yl_draw_group(hdc, 18, 40, 332, 108,
                  LTXT(u"Page-Color Cache (Loongson-2F M3.2)", u"同色缓存遥测 (Loongson-2F M3.2)"), g_font);
    yl_draw_group(hdc, 18, 154, 332, 96,
                  LTXT(u"Hardware Watchdog (CPU IP7)", u"常驻硬件看门狗 (CPU IP7)"), g_font);
    yl_draw_group(hdc, 18, 256, 332, 52,
                  LTXT(u"UI Language", u"界面语言 (UI Language)"), g_font);
    yl_draw_group(hdc, 360, 40, 338, 96,
                  LTXT(u"USB HID Input Status", u"USB 键鼠状态 (HID 通道)"), g_font);
    yl_draw_group(hdc, 360, 144, 338, 164,
                  LTXT(u"KB3310B EC Register R/W & Dump", u"KB3310B EC 寄存器读写 / Dump"), g_font);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, YL_CLR_DKSHADOW);
    SelectObject(hdc, g_font);

    if (!g_cache_ok) {
        yl_text_out(hdc, 30, 66, LTXT(u"Status: Load YLPOWER to read cache telemetry",
                                      u"状态：无法读取缓存统计 (需加载 YLPOWER)"));
    } else {
        DWORD c3 = g_cache_info[2], c2 = g_cache_info[3], tot = c3 + c2;
        DWORD pct = 0u;
        if (tot > 0u)
            pct = (c3 > 40000000u) ? (c3 / ((tot / 100u) ? (tot / 100u) : 1u)) : ((c3 * 100u) / tot);

        yl_text_out(hdc, 30, 58, LTXT(u"Cache Mode:", u"缓存模式："));
        SetTextColor(hdc, YL_CLR_NAVY);
        yl_text_out(hdc, 174, 58, (g_cache_info[1] == 2u)
                                  ? LTXT(u"Mode 2 (Same-Color WB)", u"Mode 2 (同色感知 WB)")
                                  : u"Mode 0/1");
        SetTextColor(hdc, YL_CLR_DKSHADOW);

        WCHAR buf[48];
        buf[0] = 0u; yl_wcat_u32(buf, c3, 48u);
        yl_text_out(hdc, 30, 78, LTXT(u"Same-Color (CCA=3):", u"同色可缓存 (CCA=3)："));
        yl_text_out(hdc, 174, 78, buf);

        buf[0] = 0u; yl_wcat_u32(buf, c2, 48u);
        yl_text_out(hdc, 30, 98, LTXT(u"Uncached Fallback (2):", u"无缓存降级 (CCA=2)："));
        yl_text_out(hdc, 174, 98, buf);

        buf[0] = 0u; yl_wcat_u32(buf, pct, 48u); yl_wcat_ascii(buf, " %", 48u);
        yl_text_out(hdc, 30, 118, LTXT(u"Cached Fill Ratio:", u"同色装填比例："));
        SetTextColor(hdc, YL_CLR_NAVY);
        yl_text_out(hdc, 174, 118, buf);
        SetTextColor(hdc, YL_CLR_DKSHADOW);
    }

    if (!g_diag_ok) {
        yl_text_out(hdc, 30, 180, LTXT(u"Status: Load USB8089 to read IP7 watchdog",
                                       u"状态：需要加载 USB8089 读取看门狗状态"));
    } else {
        WCHAR w1[96], w2[96];
        yl_wcpy(w1, u"IP7=", 96u); yl_wcat_u32(w1, g_m0_diag.ip7_ticks, 96u);
        yl_wcat_ascii(w1, "  IP6=", 96u); yl_wcat_u32(w1, g_m0_diag.ip6_irqs, 96u);
        yl_wcat_ascii(w1, "  IP2=", 96u); yl_wcat_u32(w1, g_m0_diag.ip2_irqs, 96u);
        yl_text_out(hdc, 30, 174, w1);

        SelectObject(hdc, g_font_bold);
        SetTextColor(hdc, (g_m0_diag.freeze_latched || g_m0_diag.bugcheck_code) ? YL_RGB(180, 0, 0) : YL_CLR_GREEN);
        yl_text_out(hdc, 294, 174, (g_m0_diag.freeze_latched || g_m0_diag.bugcheck_code)
                                   ? LTXT(u"ALERT", u"告警")
                                   : LTXT(u"OK", u"正常"));
        SetTextColor(hdc, YL_CLR_DKSHADOW);
        SelectObject(hdc, g_font);

        yl_wcpy(w2, u"Storm=", 96u); yl_wcat_u32(w2, g_m0_diag.storm_events, 96u);
        yl_wcat_ascii(w2, "  Freeze=", 96u); yl_wcat_u32(w2, g_m0_diag.freeze_latched, 96u);
        yl_wcat(w2, LTXT(u"  Banner: ", u"  横幅:"), 96u);
        yl_wcat(w2, g_banner_shown ? LTXT(u"Visible", u"显示中") : LTXT(u"Hidden", u"隐藏"), 96u);
        yl_text_out(hdc, 30, 194, w2);
    }

    /* UI Language Label */
    yl_text_out(hdc, 28, 279, LTXT(u"Language:", u"当前语言:"));

    /* USB HID Status */
    WCHAR hk[96], hm[96], hp[96];
    yl_wcpy(hk, LTXT(u"Keyboard: ", u"键盘: "), 96u);
    yl_wcat(hk, (g_usb_ok && g_usb_st.kbd_connected) ? LTXT(u"Online", u"在线") : LTXT(u"None", u"未连接"), 96u);
    yl_wcat(hk, LTXT(u"   Events = ", u"   事件计数 = "), 96u);
    yl_wcat_u32(hk, g_usb_ok ? g_usb_st.hid_kbd_events : 0u, 96u);
    yl_text_out(hdc, 372, 62, hk);

    yl_wcpy(hm, LTXT(u"Mouse: ", u"鼠标: "), 96u);
    yl_wcat(hm, (g_usb_ok && g_usb_st.mou_connected) ? LTXT(u"Online", u"在线") : LTXT(u"None", u"未连接"), 96u);
    yl_wcat(hm, LTXT(u"   Events = ", u"   事件计数 = "), 96u);
    yl_wcat_u32(hm, g_usb_ok ? g_usb_st.hid_mou_events : 0u, 96u);
    yl_text_out(hdc, 372, 84, hm);

    yl_wcpy(hp, LTXT(u"Last Report: ", u"末包报告: "), 96u);
    BOOL found_pkt = 0u;
    for (DWORD i = 0u; g_usb_ok && i < USB8089_MAX_HID_INFO; ++i) {
        if (g_usb_hids[i].in_use && g_usb_hids[i].last_len > 0u) {
            for (DWORD b = 0u; b < g_usb_hids[i].last_len && b < 8u; ++b) {
                yl_wcat_hex(hp, g_usb_hids[i].last_pkt[b], 2u, 96u);
                yl_wcat_ascii(hp, " ", 96u);
            }
            found_pkt = 1u;
            break;
        }
    }
    if (!found_pkt) yl_wcat_ascii(hp, "00 00 00 00 00 00 00 00", 96u);
    yl_text_out(hdc, 372, 106, hp);

    /* EC Register Read/Write/Dump Labels */
    yl_text_out(hdc, 370, 170, LTXT(u"Addr:", u"地址:"));
    yl_text_out(hdc, 464, 170, LTXT(u"Val:", u"值:"));
}

/* ============================================================================
 * Control Creation & Command Dispatch
 * ============================================================================ */
static void create_all_controls(void)
{
    /* Tab 0: Power */
    g_prog_bat    = add_tab_ctrl(TAB_PWR, PROGRESS_CLASSW, u"", 0u, 30, 108, 306, 16, ID_PWR_PB_BAT, 0);
    SendMessageW(g_prog_bat, PBM_SETRANGE, 0u, (LONG)(100u << 16));
    g_prog_brt    = add_tab_ctrl(TAB_PWR, PROGRESS_CLASSW, u"", 0u, 374, 90, 310, 16, ID_PWR_PB_BRT, 0);
    SendMessageW(g_prog_brt, PBM_SETRANGE, 0u, (LONG)(8u << 16));
    g_btn_pwr_ref = add_tab_ctrl(TAB_PWR, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 244, 268, 94, 24, ID_PWR_REFRESH, 0);
    g_btn_brt_dn  = add_tab_ctrl(TAB_PWR, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 374, 126, 148, 26, ID_PWR_BRT_DN, 0);
    g_btn_brt_up  = add_tab_ctrl(TAB_PWR, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 536, 126, 148, 26, ID_PWR_BRT_UP, 0);
    g_btn_pwr_off = add_tab_ctrl(TAB_PWR, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 374, 246, 148, 28, ID_PWR_OFF, 0);
    g_btn_pwr_reb = add_tab_ctrl(TAB_PWR, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 536, 246, 148, 28, ID_PWR_REBOOT, 0);

    /* Tab 1: Wi-Fi */
    g_btn_rf     = add_tab_ctrl(TAB_WIFI, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 224, 41, 88, 22, ID_WIFI_RF, 0);
    g_btn_wscan  = add_tab_ctrl(TAB_WIFI, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 318, 41, 90, 22, ID_WIFI_SCAN, 0);
    g_lb_wifi    = add_tab_ctrl(TAB_WIFI, u"LISTBOX", u"", WS_BORDER | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
                                18, 68, 390, 200, ID_WIFI_LIST, 2);
    g_chk_hidden = add_tab_ctrl(TAB_WIFI, u"BUTTON", u"", BS_AUTOCHECKBOX | WS_TABSTOP, 606, 61, 82, 18, ID_WIFI_HIDDEN, 0);
    g_ed_ssid    = add_tab_ctrl(TAB_WIFI, u"EDIT", u"", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 428, 84, 258, 22, ID_WIFI_SSID, 0);
    g_cb_sec     = add_tab_ctrl(TAB_WIFI, u"COMBOBOX", u"", WS_VSCROLL | WS_TABSTOP | CBS_DROPDOWNLIST, 428, 132, 258, 110, ID_WIFI_SEC, 0);
    g_ed_psk     = add_tab_ctrl(TAB_WIFI, u"EDIT", u"", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL | ES_PASSWORD, 428, 186, 258, 22, ID_WIFI_PSK, 0);
    g_btn_wconn   = add_tab_ctrl(TAB_WIFI, u"BUTTON", u"", BS_DEFPUSHBUTTON | WS_TABSTOP, 418, 244, 136, 24, ID_WIFI_CONN, 1);
    g_btn_wdisc   = add_tab_ctrl(TAB_WIFI, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 562, 244, 136, 24, ID_WIFI_DISC, 0);
    g_btn_wsave   = add_tab_ctrl(TAB_WIFI, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 418, 274, 136, 24, ID_WIFI_SAVE, 0);
    g_btn_wforget = add_tab_ctrl(TAB_WIFI, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 562, 274, 136, 24, ID_WIFI_FORGET, 0);

    /* Tab 2: USB */
    g_btn_umode   = add_tab_ctrl(TAB_USB, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 512, 43, 86, 22, ID_USB_MODE, 0);
    g_btn_ureload = add_tab_ctrl(TAB_USB, u"BUTTON", u"", BS_DEFPUSHBUTTON | WS_TABSTOP, 604, 43, 86, 22, ID_USB_RELOAD, 1);
    g_cb_slot     = add_tab_ctrl(TAB_USB, u"COMBOBOX", u"", WS_VSCROLL | WS_TABSTOP | CBS_DROPDOWNLIST, 98, 75, 294, 100, ID_USB_SLOT, 0);
    g_btn_usync   = add_tab_ctrl(TAB_USB, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 502, 75, 96, 22, ID_USB_SYNC, 0);
    g_btn_ueject  = add_tab_ctrl(TAB_USB, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 604, 75, 86, 22, ID_USB_EJECT, 0);
    g_lb_rem      = add_tab_ctrl(TAB_USB, u"LISTBOX", u"", WS_BORDER | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
                                 18, 126, 282, 176, ID_USB_REMLIST, 0);
    g_btn_upull   = add_tab_ctrl(TAB_USB, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 308, 178, 96, 26, ID_USB_PULL, 0);
    g_btn_upush   = add_tab_ctrl(TAB_USB, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 308, 216, 96, 26, ID_USB_PUSH, 0);
    g_btn_ulocchg = add_tab_ctrl(TAB_USB, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 638, 104, 58, 19, ID_USB_LOCCHG, 0);
    g_lb_loc      = add_tab_ctrl(TAB_USB, u"LISTBOX", u"", WS_BORDER | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
                                 412, 126, 284, 176, ID_USB_LOCLIST, 0);

    /* Tab 3: Audio */
    g_btn_atone = add_tab_ctrl(TAB_AUD, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 148, 248, 190, 26, ID_AUD_TONE, 0);
    WCHAR def_wav[260];
    yl_wcpy(def_wav, g_win_dir, 260u);
    yl_wcat_ascii(def_wav, "\\Media\\TADA.WAV", 260u);
    if (GetFileAttributesW(def_wav) == 0xffffffffu) {
        yl_wcpy(def_wav, g_win_dir, 260u);
        yl_wcat_ascii(def_wav, "\\TADA.WAV", 260u);
    }
    g_ed_wav      = add_tab_ctrl(TAB_AUD, u"EDIT", def_wav, WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 374, 86, 244, 22, ID_AUD_PATH, 0);
    g_btn_abrowse = add_tab_ctrl(TAB_AUD, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 624, 85, 62, 24, ID_AUD_BROWSE, 0);
    g_prog_wav    = add_tab_ctrl(TAB_AUD, PROGRESS_CLASSW, u"", 0u, 374, 146, 310, 18, ID_AUD_PB_WAV, 0);
    SendMessageW(g_prog_wav, PBM_SETRANGE, 0u, (LONG)(100u << 16));
    g_btn_aplay   = add_tab_ctrl(TAB_AUD, u"BUTTON", u"", BS_DEFPUSHBUTTON | WS_TABSTOP, 374, 190, 72, 26, ID_AUD_PLAY, 1);
    g_btn_apause  = add_tab_ctrl(TAB_AUD, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 452, 190, 72, 26, ID_AUD_PAUSE, 0);
    g_btn_aresume = add_tab_ctrl(TAB_AUD, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 530, 190, 72, 26, ID_AUD_RESUME, 0);
    g_btn_astop   = add_tab_ctrl(TAB_AUD, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 608, 190, 76, 26, ID_AUD_STOP, 0);

    /* Tab 4: Advanced + UI Language Switcher */
    g_btn_wshow  = add_tab_ctrl(TAB_ADV, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 28, 218, 104, 23, ID_ADV_WDG_SHOW, 0);
    g_btn_whide  = add_tab_ctrl(TAB_ADV, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 138, 218, 104, 23, ID_ADV_WDG_HIDE, 0);
    g_btn_aref   = add_tab_ctrl(TAB_ADV, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 248, 218, 90, 23, ID_ADV_REFRESH, 0);
    g_cb_lang    = add_tab_ctrl(TAB_ADV, u"COMBOBOX", u"", WS_VSCROLL | WS_TABSTOP | CBS_DROPDOWNLIST,
                                96, 274, 244, 90, ID_ADV_LANG, 0);
    g_ed_ec_addr = add_tab_ctrl(TAB_ADV, u"EDIT", u"0xF450", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 406, 167, 52, 20, ID_ADV_EC_ADDR, 2);
    g_ed_ec_val  = add_tab_ctrl(TAB_ADV, u"EDIT", u"0x00", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 490, 167, 40, 20, ID_ADV_EC_VAL, 2);
    g_btn_ec_rd  = add_tab_ctrl(TAB_ADV, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 536, 166, 44, 22, ID_ADV_EC_READ, 0);
    g_btn_ec_wr  = add_tab_ctrl(TAB_ADV, u"BUTTON", u"", BS_PUSHBUTTON | WS_TABSTOP, 584, 166, 44, 22, ID_ADV_EC_WRITE, 0);
    g_btn_ec_dmp = add_tab_ctrl(TAB_ADV, u"BUTTON", u"Dump", BS_PUSHBUTTON | WS_TABSTOP, 632, 166, 56, 22, ID_ADV_EC_DUMP, 0);
    g_lb_ec_dump = add_tab_ctrl(TAB_ADV, u"LISTBOX", u"", WS_BORDER | LBS_NOINTEGRALHEIGHT,
                                366, 195, 324, 102, ID_ADV_EC_LIST, 2);
}

static const WCHAR *g_cfm_l1;
static const WCHAR *g_cfm_l2;
static INT          g_cfm_res;
static BOOL         g_cfm_done;

static LONG confirm_wnd_proc(HWND hwnd, UINT msg, UINT wp, LONG lp)
{
    if (msg == WM_CREATE) {
        HWND by = CreateWindowExW(0u, u"BUTTON", LTXT(u"&Yes", u"确认(&Y)"),
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                  196, 86, 86, 24, hwnd, (HMENU)(uintptr_t)6, g_inst, 0);
        HWND bn = CreateWindowExW(0u, u"BUTTON", LTXT(u"&No", u"取消(&N)"),
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                  290, 86, 86, 24, hwnd, (HMENU)(uintptr_t)7, g_inst, 0);
        SendMessageW(by, WM_SETFONT, (UINT)(uintptr_t)g_font_bold, 1);
        SendMessageW(bn, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        FillRect(hdc, &ps.rcPaint, g_br_face);
        HGDIOBJ oldf = SelectObject(hdc, g_font);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, YL_CLR_DKSHADOW);
        if (g_cfm_l1) yl_text_out(hdc, 18, 22, g_cfm_l1);
        if (g_cfm_l2) yl_text_out(hdc, 18, 46, g_cfm_l2);
        SelectObject(hdc, oldf);
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_COMMAND) {
        WORD id = (WORD)(wp & 0xffffu);
        if (id == 6u || id == 7u || id == 2u) {
            g_cfm_res = (id == 6u) ? IDYES : 0;
            g_cfm_done = 1u;
            DestroyWindow(hwnd);
            return 0;
        }
    }
    if (msg == WM_CLOSE) {
        g_cfm_res = 0;
        g_cfm_done = 1u;
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static BOOL yl_confirm_dlg(HWND owner, const WCHAR *line1, const WCHAR *line2, const char *ascii_title)
{
    if (g_hwnd) owner = g_hwnd;
    WCHAR wtitle[64];
    wtitle[0] = 0u;
    yl_wcat_ascii(wtitle, ascii_title, 64u);
    g_cfm_l1 = line1;
    g_cfm_l2 = line2;
    g_cfm_res = 0;
    g_cfm_done = 0u;

    INT sw = GetSystemMetrics(SM_CXSCREEN);
    INT sh = GetSystemMetrics(SM_CYSCREEN);
    EnableWindow(owner, 0);
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE,
                               u"YL8089_NT4_CFM_CLS", wtitle,
                               WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                               (sw - 398) / 2, (sh - 148) / 2, 398, 148,
                               owner, 0, g_inst, 0);
    yl_bind_window_icons(dlg, g_inst);
    MSG m;
    while (!g_cfm_done && GetMessageW(&m, 0, 0u, 0u) > 0) {
        if (m.message == WM_KEYDOWN) {
            if (m.wParam == 0x1Bu) { SendMessageW(dlg, WM_CLOSE, 0, 0); continue; }
            if (m.wParam == 0x0Du) { SendMessageW(dlg, WM_COMMAND, 6u, 0); continue; }
        }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    EnableWindow(owner, 1);
    SetForegroundWindow(owner);
    return (g_cfm_res == IDYES) ? 1u : 0u;
}

static void handle_command(HWND hwnd, WORD id, WORD code)
{
    /* --- Tab 4 Language Dropdown --- */
    if (id == ID_ADV_LANG && code == CBN_SELCHANGE) {
        if (g_updating_lang_cb) return;
        LONG sel = SendMessageW(g_cb_lang, CB_GETCURSEL, 0u, 0);
        if (sel >= 0) {
            DWORD want = (sel == 1) ? LANG_ZH : LANG_EN;
            if (want != g_lang)
                apply_ui_language(want);
        }
        return;
    }

    /* --- Tab 0: Power --- */
    if (id == ID_PWR_REFRESH) {
        query_power_and_cache();
        set_status_bar(LTXT(u"Refreshed battery and thermal status.", u"已刷新电池供电与散热状态。"));
        InvalidateRect(hwnd, 0, 0);
        return;
    }
    if (id == ID_PWR_BRT_DN) { step_backlight(-1); return; }
    if (id == ID_PWR_BRT_UP) { step_backlight(1);  return; }
    if (id == ID_PWR_OFF) {
        if (yl_confirm_dlg(hwnd,
                           LTXT(u"Power off the notebook immediately via GPIO0?",
                                u"确认立即关闭计算机并切断主机电源吗？"),
                           LTXT(u"Please save all open work before continuing.",
                                u"请先保存所有未完成的工作。"),
                           "Confirm Soft Power-Off")) {
            HANDLE h = open_drv("\\\\.\\YLPOWER0");
            if (h != INVALID_HANDLE_VALUE) {
                DWORD ret = 0u;
                DeviceIoControl(h, IOCTL_YLPWR_POWEROFF, 0, 0u, 0, 0u, &ret, 0);
                CloseHandle(h);
            }
        }
        return;
    }
    if (id == ID_PWR_REBOOT) {
        if (yl_confirm_dlg(hwnd,
                           LTXT(u"Perform an immediate KB3310B EC hardware cold reset?",
                                u"确认立即执行 KB3310B EC 硬件冷重启吗？"),
                           LTXT(u"Unsaved data in running programs will be lost.",
                                u"未保存的数据将会丢失。"),
                           "Confirm EC Hard Reboot")) {
            HANDLE h = open_drv("\\\\.\\YLPOWER0");
            if (h != INVALID_HANDLE_VALUE) {
                DWORD ret = 0u;
                DeviceIoControl(h, IOCTL_YLPWR_REBOOT, 0, 0u, 0, 0u, &ret, 0);
                CloseHandle(h);
            }
        }
        return;
    }

    /* --- Tab 1: Wi-Fi --- */
    if (id == ID_WIFI_HIDDEN) {
        if (SendMessageW(g_chk_hidden, BM_GETCHECK, 0u, 0) == BST_CHECKED) {
            set_status_bar(LTXT(u"Hidden SSID mode: enter the exact SSID and passphrase, then click 'Connect'.",
                                u"已启用隐藏网络模式：请直接输入热点的准确 SSID 与密码后点击「连接网络」。"));
        }
        return;
    }
    if (id == ID_WIFI_LIST && code == LBN_SELCHANGE) {
        LONG sel = SendMessageW(g_lb_wifi, LB_GETCURSEL, 0u, 0);
        if (sel >= 0 && (DWORD)sel < g_wifi_bss_cnt) {
            DWORD bi = g_wifi_bss_map[(DWORD)sel];
            WCHAR ws[40]; yl_zero(ws, sizeof(ws));
            MultiByteToWideChar(active_mb_cp(), 0u, g_wifi_bss[bi].ssid, -1, ws, 38);
            SetWindowTextW(g_ed_ssid, ws);
            if (g_wifi_bss[bi].sec_mode == WIFI_SEC_OPEN) SendMessageW(g_cb_sec, CB_SETCURSEL, 2u, 0);
            else if (g_wifi_bss[bi].sec_mode == WIFI_SEC_WEP) SendMessageW(g_cb_sec, CB_SETCURSEL, 1u, 0);
            else SendMessageW(g_cb_sec, CB_SETCURSEL, 0u, 0);
        }
        return;
    }
    if (id == ID_WIFI_RF) {
        HANDLE h = open_drv("\\\\.\\RTL8187B");
        if (h == INVALID_HANDLE_VALUE) {
            set_status_bar(LTXT(u"RTL8187B Wireless LAN driver not found.", u"未找到 RTL8187B 无线网卡驱动。"));
            return;
        }
        ULONG target = (g_wifi_ok && g_wifi_st.rf_on) ? 0u : 1u;
        ULONG out_v = 0u; DWORD ret = 0u;
        DeviceIoControl(h, IOCTL_WIFI_RF_CTRL, &target, 4u, &out_v, 4u, &ret, 0);
        CloseHandle(h);
        Sleep(target ? 400u : 120u);
        query_wifi_status();
        populate_wifi_listbox();
        set_status_bar(target ? LTXT(u"Hardware Wi-Fi RF radio enabled.", u"已开启硬件无线射频电源。")
                              : LTXT(u"Hardware Wi-Fi RF radio disabled.", u"已关闭硬件无线射频电源。"));
        InvalidateRect(hwnd, 0, 0);
        return;
    }
    if (id == ID_WIFI_SCAN) {
        if (g_wifi_busy) return;
        query_wifi_status();
        if (!g_wifi_ok || !g_wifi_st.rf_on) {
            set_status_bar(LTXT(u"Ensure the Wi-Fi adapter is installed and RF radio is ON first.",
                                u"请先确认无线网卡已安装并开启射频开关！"));
            return;
        }
        g_wifi_busy = 1u;
        DWORD tid = 0u;
        set_status_bar(LTXT(u"Scanning 2.4GHz channels 1..13 in background...",
                            u"正在后台扫描 1~13 信道无线网络..."));
        HANDLE th = CreateThread(0, 0u, wifi_scan_thread, 0, 0u, &tid);
        if (th) CloseHandle(th);
        else g_wifi_busy = 0u;
        return;
    }
    if (id == ID_WIFI_CONN) {
        if (g_wifi_busy) return;
        WCHAR wssid[40], wpwd[72];
        yl_zero(wssid, sizeof(wssid)); yl_zero(wpwd, sizeof(wpwd));
        GetWindowTextW(g_ed_ssid, wssid, 36);
        GetWindowTextW(g_ed_psk, wpwd, 66);
        yl_zero(&g_conn_job, sizeof(g_conn_job));
        WideCharToMultiByte(active_mb_cp(), 0u, wssid, -1, g_conn_job.ssid, 35, 0, 0);
        WideCharToMultiByte(0u, 0u, wpwd, -1, g_conn_job.psk, 66, 0, 0);
        if (!g_conn_job.ssid[0]) {
            set_status_bar(LTXT(u"Please select or enter a wireless network SSID first.",
                                u"请先选择或输入无线网络名称 (SSID)。"));
            return;
        }
        LONG cs = SendMessageW(g_cb_sec, CB_GETCURSEL, 0u, 0);
        g_conn_job.sec_sel = (cs >= 0) ? (DWORD)cs : 0u;
        g_wifi_busy = 1u;
        DWORD tid = 0u;
        set_status_bar(LTXT(u"Deriving key and performing 802.11 authentication & handshake...",
                            u"正在后台派生密钥并执行 802.11 关联与握手..."));
        HANDLE th = CreateThread(0, 0u, wifi_conn_thread, 0, 0u, &tid);
        if (th) CloseHandle(th);
        else g_wifi_busy = 0u;
        return;
    }
    if (id == ID_WIFI_DISC) {
        HANDLE h = open_drv("\\\\.\\RTL8187B");
        if (h != INVALID_HANDLE_VALUE) {
            DWORD ret = 0u;
            DeviceIoControl(h, IOCTL_WIFI_DISCONNECT, 0, 0u, 0, 0u, &ret, 0);
            CloseHandle(h);
        }
        Sleep(80u);
        query_wifi_status();
        set_status_bar(LTXT(u"Disconnected from wireless network.", u"已断开无线网络连接。"));
        InvalidateRect(hwnd, 0, 0);
        return;
    }
    if (id == ID_WIFI_SAVE || id == ID_WIFI_FORGET) {
        HANDLE h = open_drv("\\\\.\\RTL8187B");
        if (h != INVALID_HANDLE_VALUE) {
            ULONG cmd = (id == ID_WIFI_SAVE) ? 1u : 2u;
            DWORD ret = 0u;
            BOOL ok = DeviceIoControl(h, IOCTL_WIFI_PROFILE, &cmd, 4u, 0, 0u, &ret, 0);
            CloseHandle(h);
            if (id == ID_WIFI_SAVE) {
                set_status_bar(ok ? LTXT(u"Saved current Wi-Fi profile for automatic connection at boot.",
                                         u"已保存当前无线配置，下次开机自动连接。")
                                  : LTXT(u"Save failed: connect to a Wi-Fi network first.",
                                         u"保存失败：请先成功连接到无线网络。"));
            } else {
                set_status_bar(LTXT(u"Cleared saved boot auto-connect Wi-Fi profile.",
                                    u"已清除已保存的开机自动连接配置。"));
            }
        }
        return;
    }

    /* --- Tab 2: USB & Dual-Pane Storage --- */
    if (id == ID_USB_SLOT && code == CBN_SELCHANGE) {
        LONG s = SendMessageW(g_cb_slot, CB_GETCURSEL, 0u, 0);
        if (s >= 0 && s < 3) {
            g_cur_slot = (DWORD)s;
            refresh_rem_dir();
            InvalidateRect(hwnd, 0, 0);
        }
        return;
    }
    if (id == ID_USB_MODE) {
        HANDLE h = open_drv("\\\\.\\USB8089");
        if (h == INVALID_HANDLE_VALUE) return;
        if (yl_flush_slot_volume(h, 0u) < 0 || yl_flush_slot_volume(h, 1u) < 0 || yl_flush_slot_volume(h, 2u) < 0) {
            CloseHandle(h);
            set_status_bar(LTXT(u"Mounted drive cache flush failed; aborted controller mode switch.",
                                u"有已挂载盘符缓存刷写失败，已中止切换控制器模式。"));
            return;
        }
        DWORD m = g_usb_st.force_ohci ? 0u : 1u, ret = 0u;
        DeviceIoControl(h, IOCTL_USB8089_SET_MODE, &m, 4u, 0, 0u, &ret, 0);
        CloseHandle(h);
        Sleep(200u);
        query_usb_all();
        refresh_slot_combo();
        refresh_rem_dir();
        set_status_bar(m ? LTXT(u"Switched to OHCI 1.1 compatibility mode.", u"已切换至纯兼容模式 (OHCI 1.1)。")
                         : LTXT(u"Switched to high-speed Auto (EHCI+OHCI) mode.", u"已切换至高速自动模式 (EHCI+OHCI)。"));
        InvalidateRect(hwnd, 0, 0);
        return;
    }
    if (id == ID_USB_RELOAD) {
        HANDLE h = open_drv("\\\\.\\USB8089");
        if (h != INVALID_HANDLE_VALUE) {
            DWORD ret = 0u;
            DeviceIoControl(h, IOCTL_USB8089_RESCAN, 0, 0u, 0, 0u, &ret, 0);
            CloseHandle(h);
        }
        for (DWORD i = 0u; i < 3u; ++i) reset_rem_slot_to_root(i);
        query_usb_all();
        refresh_slot_combo();
        refresh_rem_dir();
        refresh_loc_dir();
        if (g_tree_wnd) populate_usb_tree_popup();
        set_status_bar(LTXT(u"Rescanned USB bus and removable storage slots.", u"已重新加载 USB 总线与存储介质。"));
        InvalidateRect(hwnd, 0, 0);
        return;
    }
    if (id == ID_USB_SYNC) {
        HANDLE h = open_drv("\\\\.\\USB8089");
        if (h != INVALID_HANDLE_VALUE) {
            int fr = yl_flush_slot_volume(h, g_cur_slot);
            CloseHandle(h);
            set_status_bar((fr < 0)
                           ? LTXT(u"Volume cache flush failed (close open files first).",
                                  u"刷写卷缓存失败（可能有文件正被占用）。")
                           : LTXT(u"Flushed write cache for selected storage slot.",
                                  u"已完成当前槽位写入缓存刷新。"));
        }
        return;
    }
    if (id == ID_USB_EJECT) {
        HANDLE h = open_drv("\\\\.\\USB8089");
        if (h != INVALID_HANDLE_VALUE) {
            if (yl_flush_slot_volume(h, g_cur_slot) < 0) {
                CloseHandle(h);
                set_status_bar(LTXT(u"Cache flush failed; close open files or check media before ejecting.",
                                    u"卷缓存刷写失败，请检查介质或关闭占用的文件后再弹出。"));
                return;
            }
            DWORD sl = g_cur_slot, ret = 0u;
            BOOL ej_ok = DeviceIoControl(h, IOCTL_USB8089_EJECT_SLOT, &sl, 4u, 0, 0u, &ret, 0);
            CloseHandle(h);
            if (ej_ok) reset_rem_slot_to_root(sl);
            query_usb_all();
            refresh_slot_combo();
            refresh_rem_dir();
            set_status_bar(ej_ok
                           ? LTXT(u"Storage slot safely ejected (Explorer icon removed automatically).",
                                  u"已安全弹出存储槽位（桌面盘符图标已自动移除）。")
                           : LTXT(u"Device cache sync failed; eject aborted to prevent data loss.",
                                  u"设备级缓存落盘失败，已中止安全弹出以防丢失数据。"));
            InvalidateRect(hwnd, 0, 0);
        }
        return;
    }
    if (id == ID_USB_REMLIST && code == LBN_DBLCLK) {
        LONG sel = SendMessageW(g_lb_rem, LB_GETCURSEL, 0u, 0);
        if (sel >= 0 && (DWORD)sel < g_rem_cnt && (g_rem_items[(DWORD)sel].attr & 0x10u)) {
            const WCHAR *wn = g_rem_items[(DWORD)sel].wname;
            if (wn[0] == '.' && wn[1] == '.' && wn[2] == 0u) {
                WCHAR *p = g_rem_bctx[g_cur_slot].dir_path;
                DWORD last_sep = 0u;
                BOOL has_sep = 0u;
                for (DWORD i = 0u; p[i] != 0u; ++i) {
                    if (p[i] == '\\' || p[i] == '/') { last_sep = i; has_sep = 1u; }
                }
                if (has_sep) p[last_sep] = 0u;
                else p[0] = 0u;
                yl_wcpy(g_rem_dir_disp[g_cur_slot], p, 120u);
            } else if (!(wn[0] == '.' && wn[1] == 0u)) {
                DWORD cur_len = yl_wlen(g_rem_bctx[g_cur_slot].dir_path);
                DWORD seg_len = yl_wlen(wn);
                if (seg_len == 0u || cur_len + 1u + seg_len >= 258u) {
                    set_status_bar(LTXT(u"Directory path too deep.", u"目录层级路径过长。"));
                    return;
                }
                yl_wcat_ascii(g_rem_bctx[g_cur_slot].dir_path, "\\", 260u);
                yl_wcat(g_rem_bctx[g_cur_slot].dir_path, wn, 260u);
                yl_wcpy(g_rem_dir_disp[g_cur_slot], g_rem_bctx[g_cur_slot].dir_path, 120u);
            }
            /* Keep g_rem_bctx[g_cur_slot].media_id untouched so refresh_rem_dir() detects any media swap
             * and re-resolves dir_path cleanly from volume root! */
            refresh_rem_dir();
            InvalidateRect(hwnd, 0, 0);
        }
        return;
    }
    if (id == ID_USB_LOCLIST && code == LBN_DBLCLK) {
        LONG sel = SendMessageW(g_lb_loc, LB_GETCURSEL, 0u, 0);
        if (sel >= 0 && (DWORD)sel < g_loc_cnt && g_loc_items[(DWORD)sel].is_dir) {
            WCHAR next[260];
            yl_wcpy(next, g_loc_dir, 260u);
            DWORD n = yl_wlen(next);
            if (n > 0u && next[n - 1u] != '\\') yl_wcat_ascii(next, "\\", 260u);
            yl_wcat(next, g_loc_items[(DWORD)sel].name, 260u);
            if (SetCurrentDirectoryW(next)) {
                GetCurrentDirectoryW(256u, g_loc_dir);
                refresh_loc_dir();
                InvalidateRect(hwnd, 0, 0);
            }
        }
        return;
    }
    if (id == ID_USB_LOCCHG) {
        WCHAR picked[260];
        yl_zero(picked, sizeof(picked));
        OPENFILENAMEW ofn;
        yl_zero(&ofn, sizeof(ofn));
        ofn.lStructSize     = sizeof(ofn);
        ofn.hwndOwner       = hwnd;
        ofn.lpstrFilter     = LTXT(u"All Files (*.*)\0*.*\0", u"所有文件 (*.*)\0*.*\0");
        ofn.lpstrFile       = picked;
        ofn.nMaxFile        = 256u;
        ofn.lpstrInitialDir = g_loc_dir;
        ofn.lpstrTitle      = LTXT(u"Select any file inside the desired local folder",
                                   u"选择本地工作目录中的任意文件以切换目录");
        ofn.Flags           = OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
        if (GetOpenFileNameW(&ofn) && picked[0]) {
            DWORD last = 0u;
            for (DWORD i = 0u; picked[i]; ++i) if (picked[i] == '\\') last = i;
            if (last > 0u) {
                picked[last] = 0u;
                if (last == 2u && picked[1] == ':') { picked[2] = '\\'; picked[3] = 0u; }
                yl_wcpy(g_loc_dir, picked, 260u);
                refresh_loc_dir();
                InvalidateRect(hwnd, 0, 0);
            }
        }
        return;
    }
    if (id == ID_USB_PULL) {
        LONG sel = SendMessageW(g_lb_rem, LB_GETCURSEL, 0u, 0);
        if (sel < 0 || (DWORD)sel >= g_rem_cnt || (g_rem_items[(DWORD)sel].attr & 0x10u)) {
            set_status_bar(LTXT(u"Select a file in the left USB/SD list first.",
                                u"请先在左侧列表选中要拷入本地的文件。"));
            return;
        }
        WCHAR dst[260];
        DWORD dir_n = yl_wlen(g_loc_dir);
        DWORD leaf_n = yl_wlen(g_rem_items[(DWORD)sel].wname);
        if (leaf_n == 0u || dir_n + 1u + leaf_n >= 259u) {
            set_status_bar(LTXT(u"Target path too long; copy aborted.", u"目标路径过长，已取消拷入本地。"));
            return;
        }
        yl_wcpy(dst, g_loc_dir, 260u);
        DWORD n = yl_wlen(dst);
        if (n > 0u && dst[n - 1u] != '\\') yl_wcat_ascii(dst, "\\", 260u);
        yl_wcat(dst, g_rem_items[(DWORD)sel].wname, 260u);

        HCURSOR oc = SetCursor(LoadCursorW(0, IDC_WAIT));
        HANDLE h = open_drv("\\\\.\\USB8089");
        int rc = -1;
        BOOL cancelled = 0u;
        if (h != INVALID_HANDLE_VALUE) {
            YL_LOCAL_OVERWRITE_TOKEN ltok;
            yl_zero(&ltok, sizeof(ltok));
            rc = yl_fat_pull_entry(h, g_cur_slot, &g_rem_bctx[g_cur_slot], &g_rem_items[(DWORD)sel], dst, 0u, &ltok);
            if (rc == YL_FAT_ERR_EXISTS) {
                SetCursor(oc);
                if (MessageBoxW(hwnd,
                                LTXT(u"A local file with the same name already exists. Overwrite it?",
                                     u"本地目录已存在同名文件，是否覆盖？"),
                                LTXT(u"Confirm Overwrite", u"确认覆盖"),
                                MB_YESNO | MB_ICONQUESTION) == IDYES) {
                    oc = SetCursor(LoadCursorW(0, IDC_WAIT));
                    rc = yl_fat_pull_entry(h, g_cur_slot, &g_rem_bctx[g_cur_slot], &g_rem_items[(DWORD)sel], dst, 1u, &ltok);
                } else {
                    cancelled = 1u;
                }
            }
            CloseHandle(h);
        }
        SetCursor(oc);
        refresh_loc_dir();
        if (cancelled) {
            set_status_bar(LTXT(u"Copy cancelled.", u"已取消覆盖。"));
        } else if (rc == 0) {
            set_status_bar(LTXT(u"File copied to local folder.", u"文件已成功拷入本地目录。"));
        } else if (rc == YL_FAT_ERR_CHANGED) {
            reset_rem_slot_to_root(g_cur_slot);
            query_usb_all();
            refresh_slot_combo();
            refresh_rem_dir();
            if (g_lb_rem) SendMessageW(g_lb_rem, LB_SETCURSEL, (UINT)-1, 0);
            InvalidateRect(hwnd, 0, 0);
            set_status_bar(LTXT(u"Media or file changed; copy cancelled and USB list refreshed.",
                                u"存储介质或文件已变更，已取消拷入并刷新介质目录。"));
        } else {
            set_status_bar(LTXT(u"Copy failed; check removable media or local disk.", u"拷入本地失败，请检查介质连接或本地磁盘。"));
        }
        return;
    }
    if (id == ID_USB_PUSH) {
        LONG sel = SendMessageW(g_lb_loc, LB_GETCURSEL, 0u, 0);
        if (sel < 0 || (DWORD)sel >= g_loc_cnt || g_loc_items[(DWORD)sel].is_dir) {
            set_status_bar(LTXT(u"Select a local file in the right list first.",
                                u"请先在右侧列表选中要拷入U盘的本地文件。"));
            return;
        }
        if (!g_usb_ok || !g_usb_slots[g_cur_slot].media_present) {
            set_status_bar(LTXT(u"No storage media in the selected slot.", u"当前槽位未插入存储介质。"));
            return;
        }
        const WCHAR *push_leaf = g_loc_items[(DWORD)sel].name;
        if (yl_wlen(push_leaf) > 255u) {
            set_status_bar(LTXT(u"Filename exceeds 255 characters; write aborted.", u"文件名超过 255 字符，已取消写入。"));
            return;
        }
        WCHAR src[260];
        yl_wcpy(src, g_loc_dir, 260u);
        DWORD n = yl_wlen(src);
        if (n > 0u && src[n - 1u] != '\\') yl_wcat_ascii(src, "\\", 260u);
        yl_wcat(src, push_leaf, 260u);

        HCURSOR oc = SetCursor(LoadCursorW(0, IDC_WAIT));
        int prc = -1;
        BOOL cancelled = 0u;
        HANDLE h = open_drv("\\\\.\\USB8089");
        if (h != INVALID_HANDLE_VALUE) {
            if (!g_usb_slot_fat32[g_cur_slot]) {
                WCHAR dst16[260];
                const WCHAR *rel = g_rem_bctx[g_cur_slot].dir_path;
                DWORD rel_len = yl_wlen(rel);
                DWORD leaf_len = yl_wlen(push_leaf);
                if (2u + (rel_len ? rel_len : 0u) + 1u + leaf_len >= 259u) {
                    CloseHandle(h);
                    SetCursor(oc);
                    set_status_bar(LTXT(u"Target path too long; write aborted.", u"目标路径过长，已取消写入。"));
                    return;
                }
                dst16[0] = (g_cur_slot == 0u) ? 'S' : ((g_cur_slot == 1u) ? 'U' : 'V');
                dst16[1] = ':';
                dst16[2] = 0u;
                if (rel_len > 0u) yl_wcat(dst16, rel, 260u);
                yl_wcat_ascii(dst16, "\\", 260u);
                yl_wcat(dst16, push_leaf, 260u);
                YL_FAT16_OVERWRITE_TOKEN tok16;
                yl_zero(&tok16, sizeof(tok16));
                prc = yl_fat16_push_file_w(h, g_cur_slot, &g_rem_bctx[g_cur_slot], src, dst16, 0u, &tok16);
                if (prc == YL_FAT_ERR_EXISTS) {
                    SetCursor(oc);
                    if (MessageBoxW(hwnd,
                                    LTXT(u"A file with the same name already exists on removable storage. Overwrite it?",
                                         u"移动介质上已存在同名文件，是否覆盖？"),
                                    LTXT(u"Confirm Overwrite", u"确认覆盖"),
                                    MB_YESNO | MB_ICONQUESTION) == IDYES) {
                        oc = SetCursor(LoadCursorW(0, IDC_WAIT));
                        prc = yl_fat16_push_file_w(h, g_cur_slot, &g_rem_bctx[g_cur_slot], src, dst16, 1u, &tok16);
                    } else {
                        cancelled = 1u;
                    }
                }
            } else {
                char leaf_a[128];
                yl_zero(leaf_a, sizeof(leaf_a));
                WideCharToMultiByte(active_mb_cp(), 0u, push_leaf, -1, leaf_a, 126, 0, 0);
                YL_FAT_OVERWRITE_TOKEN tok32;
                yl_zero(&tok32, sizeof(tok32));
                prc = yl_fat32_push_file_w(h, g_cur_slot, &g_rem_bctx[g_cur_slot], src, leaf_a, push_leaf, 0u, &tok32);
                if (prc == YL_FAT_ERR_EXISTS) {
                    SetCursor(oc);
                    if (MessageBoxW(hwnd,
                                    LTXT(u"A file with the same name already exists on removable storage. Overwrite it?",
                                         u"移动介质上已存在同名文件，是否覆盖？"),
                                    LTXT(u"Confirm Overwrite", u"确认覆盖"),
                                    MB_YESNO | MB_ICONQUESTION) == IDYES) {
                        oc = SetCursor(LoadCursorW(0, IDC_WAIT));
                        prc = yl_fat32_push_file_w(h, g_cur_slot, &g_rem_bctx[g_cur_slot], src, leaf_a, push_leaf, 1u, &tok32);
                    } else {
                        cancelled = 1u;
                    }
                }
            }
            CloseHandle(h);
        }
        SetCursor(oc);
        if (prc == YL_FAT_ERR_CHANGED) {
            reset_rem_slot_to_root(g_cur_slot);
            query_usb_all();
            refresh_slot_combo();
            refresh_rem_dir();
            if (g_lb_rem) SendMessageW(g_lb_rem, LB_SETCURSEL, (UINT)-1, 0);
            InvalidateRect(hwnd, 0, 0);
        } else {
            refresh_rem_dir();
        }
        if (cancelled) {
            set_status_bar(LTXT(u"Write cancelled.", u"已取消写入。"));
        } else if (prc == 0) {
            set_status_bar(LTXT(u"File written to removable storage.", u"文件已安全写入存储介质。"));
        } else if (prc == YL_FAT_ERR_CHANGED) {
            set_status_bar(LTXT(u"Media, directory, or target file changed; write cancelled and list refreshed.",
                                u"存储介质、目录或目标文件已变更，已取消写入并刷新介质根目录。"));
        } else if (prc == YL_FAT_ERR_UNKNOWN) {
            set_status_bar(LTXT(u"Write state uncertain; reload media to verify result.",
                                u"写入状态未确认，请重新加载介质核对结果。"));
        } else {
            set_status_bar(LTXT(u"Write failed (check write-protect or free space).",
                                u"写入失败（请检查写保护或剩余空间）。"));
        }
        return;
    }

    /* --- Tab 3: Audio --- */
    if (id == ID_AUD_TONE) {
        HANDLE h = open_drv("\\\\.\\CS5536AC0");
        if (h == INVALID_HANDLE_VALUE) {
            set_status_bar(LTXT(u"CS5536AC0 audio driver not found.", u"未检测到 CS5536AC0 声卡驱动。"));
            return;
        }
        DWORD t1[2], t2[2], ret = 0u;
        t1[0] = 440u; t1[1] = 320u;
        t2[0] = 880u; t2[1] = 320u;
        DeviceIoControl(h, IOCTL_CS5536_PLAY_TONE, t1, sizeof(t1), 0, 0u, &ret, 0);
        DeviceIoControl(h, IOCTL_CS5536_PLAY_TONE, t2, sizeof(t2), 0, 0u, &ret, 0);
        CloseHandle(h);
        query_audio_status();
        set_status_bar(LTXT(u"Completed 440Hz + 880Hz DMA tone playback.", u"已完成 440Hz + 880Hz 测试音回放。"));
        InvalidateRect(hwnd, 0, 0);
        return;
    }
    if (id == ID_AUD_BROWSE) {
        WCHAR picked[260];
        yl_zero(picked, sizeof(picked));
        GetWindowTextW(g_ed_wav, picked, 256);
        OPENFILENAMEW ofn;
        yl_zero(&ofn, sizeof(ofn));
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner   = g_hwnd ? g_hwnd : hwnd;
        ofn.lpstrFilter = LTXT(u"Wave Audio (*.WAV)\0*.WAV\0All Files (*.*)\0*.*\0",
                               u"波形声音 (*.WAV)\0*.WAV\0所有文件 (*.*)\0*.*\0");
        ofn.lpstrFile   = picked;
        ofn.nMaxFile    = 256u;
        ofn.lpstrTitle  = LTXT(u"Select a WAV audio file to play", u"选择要测试播放的 WAV 音频文件");
        ofn.Flags       = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
        if (GetOpenFileNameW(&ofn) && picked[0])
            SetWindowTextW(g_ed_wav, picked);
        return;
    }
    if (id == ID_AUD_PLAY) {
        WCHAR wp[260];
        yl_zero(wp, sizeof(wp));
        GetWindowTextW(g_ed_wav, wp, 256);
        if (start_wav_playback(wp))
            set_status_bar(LTXT(u"Playing WAV audio stream...", u"正在播放 WAV 波形文件..."));
        else
            set_status_bar(LTXT(u"Playback failed: check WAV path and MME audio driver.",
                                u"播放失败：请检查 WAV 文件路径及 MME 音频驱动。"));
        InvalidateRect(hwnd, 0, 0);
        return;
    }
    if (id == ID_AUD_PAUSE) {
        if (g_hwo && g_wav_state == 1u) {
            waveOutPause(g_hwo);
            g_wav_state = 2u;
            set_status_bar(LTXT(u"Paused audio playback.", u"已原地暂停音频回放。"));
            InvalidateRect(hwnd, 0, 0);
        }
        return;
    }
    if (id == ID_AUD_RESUME) {
        if (g_hwo && g_wav_state == 2u) {
            waveOutRestart(g_hwo);
            g_wav_state = 1u;
            set_status_bar(LTXT(u"Resumed audio playback.", u"已继续音频回放。"));
            InvalidateRect(hwnd, 0, 0);
        }
        return;
    }
    if (id == ID_AUD_STOP) {
        stop_wav_playback();
        query_audio_status();
        set_status_bar(LTXT(u"Stopped audio playback.", u"已停止音频回放。"));
        InvalidateRect(hwnd, 0, 0);
        return;
    }

    /* --- Tab 4: Advanced --- */
    if (id == ID_ADV_WDG_SHOW || id == ID_ADV_WDG_HIDE) {
        HANDLE h = open_drv("\\\\.\\USB8089");
        if (h != INVALID_HANDLE_VALUE) {
            USB_M0_DIAG_SHARED d;
            yl_zero(&d, sizeof(d));
            *(ULONG *)&d = (id == ID_ADV_WDG_SHOW) ? 1u : 2u;
            DWORD ret = 0u;
            DeviceIoControl(h, IOCTL_USB8089_DIAG_CTRL, &d, 4u, &d, sizeof(d), &ret, 0);
            CloseHandle(h);
            g_banner_shown = (id == ID_ADV_WDG_SHOW) ? 1u : 0u;
            Sleep(30u);
            query_usb_all();
            set_status_bar((id == ID_ADV_WDG_SHOW)
                           ? LTXT(u"Enabled top-of-screen IP7 watchdog banner.", u"已开启屏幕顶部看门狗诊断横幅。")
                           : LTXT(u"Cleared top-of-screen IP7 watchdog banner.", u"已关闭屏幕顶部看门狗诊断横幅。"));
            InvalidateRect(hwnd, 0, 0);
        }
        return;
    }
    if (id == ID_ADV_REFRESH) {
        query_power_and_cache();
        query_usb_all();
        g_zh_installed = detect_zh_support();
        refresh_lang_combo();
        set_status_bar(LTXT(u"Refreshed cache telemetry, watchdog, HID and language status.",
                            u"已刷新缓存遥测、看门狗与 USB 键鼠统计。"));
        InvalidateRect(hwnd, 0, 0);
        return;
    }
    if (id == ID_ADV_EC_READ) {
        WCHAR wa[24]; yl_zero(wa, sizeof(wa));
        GetWindowTextW(g_ed_ec_addr, wa, 20);
        DWORD req[2];
        req[0] = parse_hex_w(wa) & 0xffffu;
        req[1] = 1u;
        BYTE val = 0u; DWORD ret = 0u;
        HANDLE h = open_drv("\\\\.\\YLPOWER0");
        if (h != INVALID_HANDLE_VALUE &&
            DeviceIoControl(h, IOCTL_YLPWR_EC_READ, req, 8u, &val, 1u, &ret, 0) && ret == 1u) {
            CloseHandle(h);
            WCHAR wv[16], msg[64];
            yl_wcpy(wv, u"0x", 16u); yl_wcat_hex(wv, val, 2u, 16u);
            SetWindowTextW(g_ed_ec_val, wv);
            yl_wcpy(msg, LTXT(u"Read EC[0x", u"已读取 EC[0x"), 64u);
            yl_wcat_hex(msg, req[0], 4u, 64u);
            yl_wcat_ascii(msg, "] = ", 64u);
            yl_wcat(msg, wv, 64u);
            set_status_bar(msg);
        } else {
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
            set_status_bar(LTXT(u"Failed to read EC register.", u"读取 EC 寄存器失败。"));
        }
        return;
    }
    if (id == ID_ADV_EC_WRITE) {
        WCHAR wa[24], wv[24];
        yl_zero(wa, sizeof(wa)); yl_zero(wv, sizeof(wv));
        GetWindowTextW(g_ed_ec_addr, wa, 20);
        GetWindowTextW(g_ed_ec_val, wv, 20);
        DWORD addr = parse_hex_w(wa) & 0xffffu;
        DWORD val  = parse_hex_w(wv) & 0xffu;
        WCHAR ask[120];
        if (g_lang == LANG_ZH) {
            yl_wcpy(ask, u"确认向 EC[0x", 120u);
            yl_wcat_hex(ask, addr, 4u, 120u);
            yl_wcat(ask, u"] 写入 0x", 120u);
            yl_wcat_hex(ask, val, 2u, 120u);
            yl_wcat(ask, u" 吗？", 120u);
        } else {
            yl_wcpy(ask, u"Write 0x", 120u);
            yl_wcat_hex(ask, val, 2u, 120u);
            yl_wcat_ascii(ask, " to EC[0x", 120u);
            yl_wcat_hex(ask, addr, 4u, 120u);
            yl_wcat_ascii(ask, "]?", 120u);
        }
        if (yl_confirm_dlg(hwnd,
                           LTXT(u"Warning: writing KB3310B EC registers may affect fan/power.",
                                u"警告：直接写入 KB3310B EC 寄存器可能影响风扇或供电状态。"),
                           ask, "Confirm EC Register Write")) {
            HANDLE h = open_drv("\\\\.\\YLPOWER0");
            if (h != INVALID_HANDLE_VALUE) {
                DWORD req[2], ret = 0u;
                req[0] = addr; req[1] = val;
                DeviceIoControl(h, IOCTL_YLPWR_EC_WRITE, req, 8u, 0, 0u, &ret, 0);
                CloseHandle(h);
                refresh_ec_dump(addr);
                set_status_bar(LTXT(u"EC register write completed.", u"已完成 EC 寄存器写入。"));
            }
        }
        return;
    }
    if (id == ID_ADV_EC_DUMP) {
        WCHAR wa[24]; yl_zero(wa, sizeof(wa));
        GetWindowTextW(g_ed_ec_addr, wa, 20);
        refresh_ec_dump(parse_hex_w(wa));
        set_status_bar(LTXT(u"Refreshed 64-byte EC hex dump.", u"已刷新 64 字节 EC 寄存器十六进制视图。"));
        return;
    }
}

static LONG page_wnd_proc(HWND hwnd, UINT msg, UINT wp, LONG lp)
{
    if (msg == WM_LBUTTONDOWN) {
        INT mx = (INT)(int16_t)(lp & 0xffff) + PAGE_OFF_X;
        INT my = (INT)(int16_t)((lp >> 16) & 0xffff) + PAGE_OFF_Y;
        if (g_cur_tab == TAB_USB && mx >= 18 && mx <= 504 && my >= 40 && my <= 68) {
            show_usb_tree_popup();
            return 0;
        }
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        FillRect(hdc, &ps.rcPaint, g_br_face);
        SetViewportOrgEx(hdc, -PAGE_OFF_X, -PAGE_OFF_Y, 0);
        HGDIOBJ oldf = SelectObject(hdc, g_font);

        if (g_cur_tab == TAB_PWR)       paint_tab_pwr(hdc);
        else if (g_cur_tab == TAB_WIFI) paint_tab_wifi(hdc);
        else if (g_cur_tab == TAB_USB)  paint_tab_usb(hdc);
        else if (g_cur_tab == TAB_AUD)  paint_tab_aud(hdc);
        else if (g_cur_tab == TAB_ADV)  paint_tab_adv(hdc);

        SelectObject(hdc, oldf);
        SetViewportOrgEx(hdc, 0, 0, 0);
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_COMMAND) {
        handle_command(hwnd, (WORD)(wp & 0xffffu), (WORD)((wp >> 16) & 0xffffu));
        return 0;
    }
    if (msg == WM_CTLCOLORBTN || msg == WM_CTLCOLORSTATIC) {
        HDC hdc = (HDC)(uintptr_t)wp;
        SetBkColor(hdc, GetSysColor(COLOR_3DFACE));
        SetTextColor(hdc, GetSysColor(COLOR_BTNTEXT));
        return (LONG)(uintptr_t)g_br_face;
    }
    if (msg == WM_CTLCOLOREDIT || msg == WM_CTLCOLORLISTBOX) {
        HDC hdc = (HDC)(uintptr_t)wp;
        SetBkColor(hdc, GetSysColor(COLOR_WINDOW));
        SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
        return (LONG)(uintptr_t)g_br_white;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static LONG panel_wnd_proc(HWND hwnd, UINT msg, UINT wp, LONG lp)
{
    if (msg == WM_CREATE) {
        g_hwnd = hwnd;

        /* Native NT 4.0 SysTabControl32 */
        g_tab = CreateWindowExW(0u, WC_TABCONTROLW, u"",
                                WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP,
                                8, 7, 700, 310, hwnd, (HMENU)(uintptr_t)ID_TAB_MAIN, g_inst, 0);
        SendMessageW(g_tab, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);
        for (INT i = 0; i < TAB_COUNT; ++i) {
            TC_ITEMW ti;
            yl_zero(&ti, sizeof(ti));
            ti.mask    = TCIF_TEXT;
            ti.pszText = (WCHAR *)tab_title(i);
            SendMessageW(g_tab, TCM_INSERTITEMW, (UINT)i, (LONG)(uintptr_t)&ti);
        }
        SendMessageW(g_tab, TCM_SETCURSEL, (UINT)g_cur_tab, 0);

        /* Child page surface inside SysTabControl32's 3D body */
        g_page = CreateWindowExW(0u, u"YL8089_NT4_PAGE_CLS", u"",
                                 WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                                 PAGE_OFF_X, PAGE_OFF_Y, 692, 280, hwnd, 0, g_inst, 0);
        SetWindowPos(g_page, (HWND)0 /* HWND_TOP */, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

        /* Native NT 4.0 msctls_statusbar32 */
        g_status = CreateWindowExW(0u, STATUSCLASSNAMEW, u"",
                                   WS_CHILD | WS_VISIBLE,
                                   0, 0, 0, 0, hwnd, (HMENU)(uintptr_t)ID_STATUS_BAR, g_inst, 0);
        INT sb_parts[3];
        sb_parts[0] = 432;
        sb_parts[1] = 578;
        sb_parts[2] = -1;
        SendMessageW(g_status, SB_SETPARTS, 3u, (LONG)(uintptr_t)sb_parts);

        create_all_controls();
        query_power_and_cache();
        query_wifi_status();
        query_usb_all();
        apply_control_texts_and_fonts();
        SetTimer(hwnd, TIMER_UI_TICK, 250u, 0);
        return 0;
    }
    if (msg == WM_NOTIFY) {
        const NMHDR *nm = (const NMHDR *)(uintptr_t)lp;
        if (nm && nm->idFrom == ID_TAB_MAIN && nm->code == TCN_SELCHANGE) {
            LONG sel = SendMessageW(g_tab, TCM_GETCURSEL, 0u, 0);
            if (sel >= 0 && sel < TAB_COUNT)
                switch_tab((INT)sel);
            return 0;
        }
    }
    if (msg == WM_FONTCHANGE) {
        BOOL prev = g_zh_installed;
        g_zh_installed = detect_zh_support();
        if (g_zh_installed != prev)
            refresh_lang_combo();
        return 0;
    }
    if (msg == WM_TIMER && wp == TIMER_UI_TICK) {
        static DWORD s_tick = 0u;
        s_tick++;
        if (!g_pwr_ok && (s_tick & 3u) == 0u) {
            query_power_and_cache();
            if (g_pwr_ok) {
                refresh_ec_dump(0xF450u);
                if (g_page && (g_cur_tab == TAB_PWR || g_cur_tab == TAB_ADV))
                    InvalidateRect(g_page, 0, 0);
            }
        }
        if (g_hwo && g_wav_state == 1u) {
            YL_MMTIME mmt;
            yl_zero(&mmt, sizeof(mmt));
            mmt.wType = TIME_BYTES;
            if (waveOutGetPosition(g_hwo, &mmt, sizeof(mmt)) == 0u)
                g_wav_cur_bytes = mmt.u_cb;
            DWORD pct = (g_wav_data_len > 0u) ? ((g_wav_cur_bytes * 100u) / g_wav_data_len) : 0u;
            if (pct > 100u) pct = 100u;
            if (g_prog_wav) SendMessageW(g_prog_wav, PBM_SETPOS, pct, 0);
            if ((s_tick & 1u) == 0u)
                query_audio_status();
            if ((g_whdr.dwFlags & WHDR_DONE) || g_wav_cur_bytes >= g_wav_data_len) {
                stop_wav_playback();
                query_audio_status();
                set_status_bar(LTXT(u"WAV playback finished.", u"WAV 波形文件播放完成。"));
            }
            if (g_page && g_cur_tab == TAB_AUD)
                InvalidateRect(g_page, 0, 0);
        }
        return 0;
    }
    if (msg == WM_YL_WIFI_DONE) {
        query_wifi_status();
        if (wp == 1u) {
            populate_wifi_listbox();
            set_status_bar(lp ? LTXT(u"Scan complete. Click a network to fill SSID.",
                                     u"信道扫描完成，点击列表项可自动填入 SSID。")
                              : LTXT(u"Scan failed; verify Wi-Fi adapter is online.",
                                     u"扫描失败，请确认无线网卡在线。"));
        } else if (wp == 2u) {
            if (lp == 1)       set_status_bar(LTXT(u"Connected to Wi-Fi network!", u"无线网络连接成功！"));
            else if (lp == -2) set_status_bar(LTXT(u"Invalid WEP key (must be 5/13 ASCII or 10/26 hex chars).",
                                                   u"WEP 密钥格式错误（需 5/13 位字符或 10/26 位十六进制）。"));
            else if (lp == -3) set_status_bar(LTXT(u"WPA2 passphrase must be 8..63 characters.",
                                                   u"WPA2 密码长度需为 8~63 个字符。"));
            else               set_status_bar(LTXT(u"Connection timed out or authentication failed.",
                                                   u"连接超时或认证失败，请检查密码与信号强度。"));
        }
        if (g_page) InvalidateRect(g_page, 0, 0);
        return 0;
    }
    if (msg == WM_COMMAND) {
        handle_command(g_page ? g_page : hwnd, (WORD)(wp & 0xffffu), (WORD)((wp >> 16) & 0xffffu));
        return 0;
    }
    if (msg == WM_DESTROY) {
        KillTimer(hwnd, TIMER_UI_TICK);
        stop_wav_playback();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void mainCRTStartup(void)
{
    SetErrorMode(0x0001u /* SEM_FAILCRITICALERRORS */);
    g_inst = GetModuleHandleW(0);
    if (!GetWindowsDirectoryW(g_win_dir, 256u))
        yl_wcpy(g_win_dir, u"C:\\WINNT", 260u);
    GetCurrentDirectoryW(256u, g_loc_dir);
    if (!g_loc_dir[0]) {
        yl_wcpy(g_loc_dir, u"C:\\", 260u);
    } else {
        /* When launched via Start Menu shortcut, Explorer sets cwd to C:\WINNT\System32;
         * default the dual-pane local file browser to C:\ instead of 950 system DLLs. */
        DWORD wn = yl_wlen(g_win_dir);
        BOOL in_win = (wn > 0u) ? 1u : 0u;
        for (DWORD i = 0u; i < wn; ++i) {
            WCHAR a = g_loc_dir[i], b = g_win_dir[i];
            if (a >= 'a' && a <= 'z') a = (WCHAR)(a - 32u);
            if (b >= 'a' && b <= 'z') b = (WCHAR)(b - 32u);
            if (a != b) { in_win = 0u; break; }
        }
        if (in_win)
            yl_wcpy(g_loc_dir, u"C:\\", 260u);
    }

    InitCommonControls();

    g_font_en      = CreateFontW(-11, 0, 0, 0, 400, 0u, 0u, 0u, ANSI_CHARSET, 0u, 0u, 0u, 0u, u"MS Sans Serif");
    g_font_en_bold = CreateFontW(-11, 0, 0, 0, 700, 0u, 0u, 0u, ANSI_CHARSET, 0u, 0u, 0u, 0u, u"MS Sans Serif");
    g_font_en_mono = CreateFontW(-11, 0, 0, 0, 400, 0u, 0u, 0u, ANSI_CHARSET, 0u, 0u, 0u, 0x31u, u"Courier New");

    /* Honor saved HKCU preference (strictly English by default!). Only realize 8.6 MB
     * SimSun at startup if saved_lang == LANG_ZH; otherwise probe lazily on Advanced tab! */
    DWORD saved_lang = load_saved_lang_pref();
    const WCHAR *cmd = GetCommandLineW();
    if (yl_whas_flag_ci(cmd, "en")) saved_lang = LANG_EN;
    if (yl_whas_flag_ci(cmd, "zh")) saved_lang = LANG_ZH;

    if (saved_lang == LANG_ZH)
        g_zh_installed = detect_zh_support();
    g_lang = (saved_lang == LANG_ZH && g_zh_installed) ? LANG_ZH : LANG_EN;
    select_active_fonts();

    yl_wcpy(g_status_txt,
            LTXT(u"Ready - 8089B Control Center", u"就绪 - 8089B 控制中心运行正常"), 220u);

    g_br_face  = GetSysColorBrush(COLOR_3DFACE);
    g_br_white = GetSysColorBrush(COLOR_WINDOW);

    WNDCLASSW pwc;
    yl_zero(&pwc, sizeof(pwc));
    pwc.lpfnWndProc   = page_wnd_proc;
    pwc.hInstance     = g_inst;
    pwc.hCursor       = LoadCursorW(0, IDC_ARROW);
    pwc.hbrBackground = g_br_face;
    pwc.lpszClassName = u"YL8089_NT4_PAGE_CLS";
    RegisterClassW(&pwc);

    WNDCLASSW wc;
    yl_zero(&wc, sizeof(wc));
    wc.lpfnWndProc   = panel_wnd_proc;
    wc.hInstance     = g_inst;
    wc.hIcon         = LoadIconW(g_inst, (const WCHAR *)(uintptr_t)1u);
    wc.hCursor       = LoadCursorW(0, IDC_ARROW);
    wc.hbrBackground = g_br_face;
    wc.lpszClassName = u"YL8089_NT4_PANEL_CLS";
    RegisterClassW(&wc);

    WNDCLASSW twc;
    yl_zero(&twc, sizeof(twc));
    twc.lpfnWndProc   = usb_tree_wnd_proc;
    twc.hInstance     = g_inst;
    twc.hIcon         = wc.hIcon;
    twc.hCursor       = wc.hCursor;
    twc.hbrBackground = g_br_face;
    twc.lpszClassName = u"YL8089_NT4_USBTREE_CLS";
    RegisterClassW(&twc);

    WNDCLASSW cwc;
    yl_zero(&cwc, sizeof(cwc));
    cwc.lpfnWndProc   = confirm_wnd_proc;
    cwc.hInstance     = g_inst;
    cwc.hIcon         = wc.hIcon;
    cwc.hCursor       = wc.hCursor;
    cwc.hbrBackground = g_br_face;
    cwc.lpszClassName = u"YL8089_NT4_CFM_CLS";
    RegisterClassW(&cwc);

    INT sw = GetSystemMetrics(SM_CXSCREEN);
    INT sh = GetSystemMetrics(SM_CYSCREEN);
    INT ww = 722, wh = 374;
    HWND hw = CreateWindowExW(WS_EX_WINDOWEDGE, u"YL8089_NT4_PANEL_CLS",
                              u"8089B Control Center",
                              WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN | WS_VISIBLE,
                              (sw - ww) / 2, (sh - wh) / 2, ww, wh, 0, 0, g_inst, 0);
    yl_bind_window_icons(hw, g_inst);
    ShowWindow(hw, SW_SHOWNORMAL);
    UpdateWindow(hw);
    SetForegroundWindow(hw);

    MSG m;
    while (GetMessageW(&m, 0, 0u, 0u) > 0) {
        if (m.message == WM_KEYDOWN) {
            UINT k = m.wParam;
            if (g_tree_wnd) {
                if (k == 0x1Bu || k == 0x0Du) {
                    SendMessageW(g_tree_wnd, WM_CLOSE, 0, 0);
                    continue;
                }
            } else {
                if (k >= 0x70u && k <= 0x74u) {
                    switch_tab((INT)(k - 0x70u));
                    continue;
                }
                if (k == 0x75u) {
                    show_usb_tree_popup();
                    continue;
                }
                if (k == 0x76u /* F7: quick toggle EN <-> ZH when on Advanced tab */ && g_cur_tab == TAB_ADV) {
                    if (g_zh_installed)
                        apply_ui_language((g_lang == LANG_EN) ? LANG_ZH : LANG_EN);
                    continue;
                }
            }
        } else if (m.message == WM_SYSKEYDOWN) {
            UINT k = m.wParam;
            HWND tgt = g_page ? g_page : hw;
            if (g_tree_wnd) {
                if (k == 'F') { SendMessageW(g_tree_wnd, WM_COMMAND, ID_TREE_REFRESH, 0); continue; }
                if (k == 'C') { SendMessageW(g_tree_wnd, WM_CLOSE, 0, 0); continue; }
            } else {
                if (k >= '1' && k <= '5') { switch_tab((INT)(k - '1')); continue; }
                if (g_cur_tab == TAB_PWR) {
                    if (k == 'F') { handle_command(tgt, ID_PWR_REFRESH, 0u); continue; }
                    if (k == 'D') { handle_command(tgt, ID_PWR_BRT_DN, 0u); continue; }
                    if (k == 'U') { handle_command(tgt, ID_PWR_BRT_UP, 0u); continue; }
                    if (k == 'P') { handle_command(tgt, ID_PWR_OFF, 0u); continue; }
                    if (k == 'B') { handle_command(tgt, ID_PWR_REBOOT, 0u); continue; }
                } else if (g_cur_tab == TAB_WIFI) {
                    if (k == 'S') { handle_command(tgt, ID_WIFI_SCAN, 0u); continue; }
                    if (k == 'C') { handle_command(tgt, ID_WIFI_CONN, 0u); continue; }
                    if (k == 'D') { handle_command(tgt, ID_WIFI_DISC, 0u); continue; }
                    if (k == 'V') { handle_command(tgt, ID_WIFI_SAVE, 0u); continue; }
                    if (k == 'F') { handle_command(tgt, ID_WIFI_FORGET, 0u); continue; }
                } else if (g_cur_tab == TAB_USB) {
                    if (k == 'M') { handle_command(tgt, ID_USB_MODE, 0u); continue; }
                    if (k == 'R') { handle_command(tgt, ID_USB_RELOAD, 0u); continue; }
                    if (k == 'Y') { handle_command(tgt, ID_USB_SYNC, 0u); continue; }
                    if (k == 'E') { handle_command(tgt, ID_USB_EJECT, 0u); continue; }
                } else if (g_cur_tab == TAB_AUD) {
                    if (k == 'T') { handle_command(tgt, ID_AUD_TONE, 0u); continue; }
                    if (k == 'P') { handle_command(tgt, ID_AUD_PLAY, 0u); continue; }
                    if (k == 'U') { handle_command(tgt, ID_AUD_PAUSE, 0u); continue; }
                    if (k == 'G') { handle_command(tgt, ID_AUD_RESUME, 0u); continue; }
                    if (k == 'S') { handle_command(tgt, ID_AUD_STOP, 0u); continue; }
                } else if (g_cur_tab == TAB_ADV) {
                    if (k == 'L' && g_zh_installed) {
                        apply_ui_language((g_lang == LANG_EN) ? LANG_ZH : LANG_EN);
                        continue;
                    }
                }
            }
        }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    ExitProcess((UINT)m.wParam);
}
