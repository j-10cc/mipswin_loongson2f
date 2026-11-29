/* YLPANEL.EXE — 8089B 控制中心 (Windows NT 3.51 MIPS Native 5-Tab Control Center)
 * Tabs:
 *   0: 电源     (Battery/AC/Temp/Fan, 0..8 LCD Backlight, Soft Power-Off & EC Reboot)
 *   1: 无线网络 (RF Switch, Channel 1..13 Scan, Open/WEP/WPA2-PSK + Hidden SSID, Boot Profile)
 *   2: USB      (Clickable Bus/Device Topology Popup, EHCI/OHCI Mode, 重新加载, Dual-Pane S:/U:/V: FAT32/16)
 *   3: 音频     (ALC203 Status, 440+880Hz Kernel Tone, Async MME WaveOut Play/Pause/Resume/Stop)
 *   4: 高级     (Loongson-2F M3.2 Cache Telemetry, IP7 Watchdog & Banner, USB HID Status, EC Read/Write/Dump)
 */
#include "ylpanel_backend.h"

#define TAB_PWR   0
#define TAB_WIFI  1
#define TAB_USB   2
#define TAB_AUD   3
#define TAB_ADV   4
#define TAB_COUNT 5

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

#define ID_TREE_LIST     601
#define ID_TREE_REFRESH  602
#define ID_TREE_CLOSE    603

#define WM_YL_WIFI_DONE  (WM_USER + 10u)
#define WM_YL_XFER_DONE  (WM_USER + 11u)
#define TIMER_UI_TICK    1u

static HANDLE g_inst;
static HWND   g_hwnd;
static HWND   g_tree_wnd;
static HWND   g_tree_list;
static HFONT  g_font;
static HFONT  g_font_bold;
static HFONT  g_font_mono;
static HBRUSH g_br_face;
static HBRUSH g_br_white;

static INT    g_cur_tab = TAB_PWR;
static WCHAR  g_status_txt[200];
static WCHAR  g_win_dir[260];

/* Child controls grouped by tab for clean show/hide */
typedef struct { HWND h; INT tab; } TAB_CTRL;
static TAB_CTRL g_ctrls[48];
static DWORD    g_ctrl_cnt = 0u;

static HWND g_btn_rf, g_btn_wscan, g_lb_wifi, g_chk_hidden, g_ed_ssid, g_cb_sec, g_ed_psk;
static HWND g_cb_slot, g_lb_rem, g_lb_loc;
static HWND g_ed_wav;
static HWND g_ed_ec_addr, g_ed_ec_val, g_lb_ec_dump;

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
static USB8089_HID_DIAG   g_usb_hids[USB8089_MAX_HID_INFO];
static USB_M0_DIAG_SHARED g_m0_diag;
static BOOL               g_diag_ok = 0u;

/* USB Dual-Pane File Browser state */
static DWORD         g_cur_slot = 0u;
static DWORD         g_rem_dir_clus[3] = { 0u, 0u, 0u };
static WCHAR         g_rem_dir_disp[3][120];
static YL_FAT_DIRENT g_rem_items[YL_MAX_DIR_ITEMS];
static DWORD         g_rem_cnt = 0u;

typedef struct {
    BOOL  is_dir;
    DWORD size;
    WCHAR name[128];
} LOC_ITEM;

static WCHAR         g_loc_dir[260];
static LOC_ITEM      g_loc_items[YL_MAX_DIR_ITEMS];
static DWORD         g_loc_cnt = 0u;

/* Audio state */
static BOOL    g_aud_ok = 0u;
static DWORD   g_aud_st[5];
static WCHAR   g_mme_name[48];
static HANDLE  g_hwo = 0;
static WAVEHDR g_whdr;
static BYTE    g_wav_buf[524288]; /* Up to 512 KiB in-memory PCM stream */
static DWORD   g_wav_data_len = 0u;
static DWORD   g_wav_cur_bytes = 0u;
static DWORD   g_wav_state = 0u; /* 0=stopped, 1=playing, 2=paused */

static const WCHAR * const g_tab_titles[TAB_COUNT] = {
    u"电源", u"无线网络", u"USB", u"音频", u"高级"
};
static const INT g_tab_widths[TAB_COUNT] = { 62, 82, 62, 62, 62 };

static HWND add_tab_ctrl(INT tab, const WCHAR *cls, const WCHAR *txt, DWORD style,
                         INT x, INT y, INT w, INT h, INT id, HFONT font)
{
    DWORD vis = (tab == g_cur_tab) ? WS_VISIBLE : 0u;
    HWND hw = CreateWindowExW(0u, cls, txt, WS_CHILD | vis | style,
                              x, y, w, h, g_hwnd, (HMENU)(uintptr_t)id, g_inst, 0);
    SendMessageW(hw, WM_SETFONT, (UINT)(uintptr_t)(font ? font : g_font), 1);
    if (g_ctrl_cnt < 48u) {
        g_ctrls[g_ctrl_cnt].h   = hw;
        g_ctrls[g_ctrl_cnt].tab = tab;
        g_ctrl_cnt++;
    }
    return hw;
}

static void set_status_bar(const WCHAR *msg)
{
    yl_wcpy(g_status_txt, msg, 200u);
    if (g_hwnd) {
        RECT r = { 0, 308, 708, 342 };
        InvalidateRect(g_hwnd, &r, 0);
    }
}

static HANDLE open_drv(const char *dev_path)
{
    return CreateFileA(dev_path, GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0u, 0);
}

/* ============================================================================
 * Tab 0 & Tab 4: Power / Backlight / M3 Cache / EC Helpers
 * ============================================================================ */
static void query_power_and_cache(void)
{
    HANDLE h = open_drv("\\\\.\\YLPOWER0");
    if (h == INVALID_HANDLE_VALUE) {
        g_pwr_ok = 0u;
        g_cache_ok = 0u;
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
}

static void step_backlight(INT delta)
{
    query_power_and_cache();
    if (!g_pwr_ok) {
        set_status_bar(u"未能打开 YLPOWER0 驱动，请先运行驱动安装程序。");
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
    yl_wcpy(msg, u"已设置 LCD 背光亮度等级 = ", 96u);
    yl_wcat_u32(msg, g_pwr_info[1], 96u);
    set_status_bar(msg);
    InvalidateRect(g_hwnd, 0, 0);
}

static void refresh_ec_dump(DWORD start_addr)
{
    if (!g_lb_ec_dump) return;
    SendMessageW(g_lb_ec_dump, LB_RESETCONTENT, 0u, 0);
    HANDLE h = open_drv("\\\\.\\YLPOWER0");
    if (h == INVALID_HANDLE_VALUE) {
        SendMessageW(g_lb_ec_dump, LB_ADDSTRING, 0u, (LONG)(uintptr_t)u"[YLPOWER 驱动未加载]");
        return;
    }
    DWORD req[2] = { start_addr & 0xfff0u, 64u };
    BYTE data[64];
    DWORD ret = 0u;
    if (!DeviceIoControl(h, IOCTL_YLPWR_EC_READ, req, 8u, data, 64u, &ret, 0) || ret != 64u) {
        SendMessageW(g_lb_ec_dump, LB_ADDSTRING, 0u, (LONG)(uintptr_t)u"[读取 EC 寄存器失败]");
        CloseHandle(h);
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
}

/* ============================================================================
 * Tab 1: Wi-Fi Helpers & Background Scan/Connect Workers
 * ============================================================================ */
static void query_wifi_status(void)
{
    HANDLE h = open_drv("\\\\.\\RTL8187B");
    if (h == INVALID_HANDLE_VALUE) {
        g_wifi_ok = 0u;
        return;
    }
    DWORD ret = 0u;
    g_wifi_ok = DeviceIoControl(h, IOCTL_WIFI_GET_STATUS, 0, 0u, &g_wifi_st, sizeof(g_wifi_st), &ret, 0) &&
                (ret >= sizeof(g_wifi_st));
    CloseHandle(h);
    if (g_btn_rf) {
        SetWindowTextW(g_btn_rf, (g_wifi_ok && g_wifi_st.rf_on) ? u"射频: 开启" : u"射频: 关闭");
    }
}

static void populate_wifi_listbox(void)
{
    if (!g_lb_wifi) return;
    SendMessageW(g_lb_wifi, LB_RESETCONTENT, 0u, 0);
    g_wifi_bss_cnt = 0u;
    if (!g_wifi_ok) {
        SendMessageW(g_lb_wifi, LB_ADDSTRING, 0u, (LONG)(uintptr_t)u"[未检测到 RTL8187B 驱动，请先在控制面板->网络中添加适配卡]");
        return;
    }
    if (!g_wifi_st.rf_on) {
        SendMessageW(g_lb_wifi, LB_ADDSTRING, 0u, (LONG)(uintptr_t)u"[硬件射频开关已关闭 ― 点击右上角「射频」按钮开启]");
        return;
    }
    for (DWORD i = 0u; i < WIFI_MAX_BSS; ++i) {
        if (!g_wifi_bss[i].valid) continue;
        g_wifi_bss_map[g_wifi_bss_cnt++] = i;
        WCHAR row[128];
        row[0] = 0u;
        WCHAR wssid[40];
        yl_zero(wssid, sizeof(wssid));
        MultiByteToWideChar(0u, 0u, g_wifi_bss[i].ssid, -1, wssid, 38);
        if (!wssid[0]) yl_wcpy(wssid, u"<隐藏网络>", 40u);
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
    if (g_wifi_bss_cnt == 0u)
        SendMessageW(g_lb_wifi, LB_ADDSTRING, 0u, (LONG)(uintptr_t)u"(点击「扫描热点」搜索周边 1~13 信道无线网络)");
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
    DWORD sec_sel; /* 0=Auto/WPA2, 1=WEP, 2=Open */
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
            /* 64-hex PMK */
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
        return;
    }
    DWORD ret = 0u;
    g_usb_ok = DeviceIoControl(h, IOCTL_USB8089_GET_STATUS, 0, 0u, &g_usb_st, sizeof(g_usb_st), &ret, 0) &&
               (ret >= sizeof(g_usb_st));
    yl_zero(g_usb_devs, sizeof(g_usb_devs));
    DeviceIoControl(h, IOCTL_USB8089_GET_DEVICES, 0, 0u, g_usb_devs, sizeof(g_usb_devs), &ret, 0);
    yl_zero(g_usb_slots, sizeof(g_usb_slots));
    DeviceIoControl(h, IOCTL_USB8089_GET_SLOTS, 0, 0u, g_usb_slots, sizeof(g_usb_slots), &ret, 0);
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
    static const WCHAR * const pfx[3] = {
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
        WCHAR lbl[120];
        yl_wcpy(lbl, pfx[i], 120u);
        if (!g_usb_ok || !g_usb_slots[i].dev_present || !g_usb_slots[i].media_present) {
            yl_wcat(lbl, u" (未插入介质)", 120u);
        } else {
            DWORD mb = g_usb_slots[i].total_sectors / 2048u;
            yl_wcat_ascii(lbl, " (", 120u);
            yl_wcat_u32(lbl, mb, 120u);
            yl_wcat_ascii(lbl, " MB ", 120u);
            yl_wcat_ascii(lbl, g_usb_slots[i].is_fat32 ? "FAT32)" : "FAT16)", 120u);
        }
        SendMessageW(g_cb_slot, CB_ADDSTRING, 0u, (LONG)(uintptr_t)lbl);
    }
    SendMessageW(g_cb_slot, CB_SETCURSEL, g_cur_slot, 0);
}

static void refresh_rem_dir(void)
{
    if (!g_lb_rem) return;
    SendMessageW(g_lb_rem, LB_RESETCONTENT, 0u, 0);
    g_rem_cnt = 0u;
    if (!g_usb_ok || !g_usb_slots[g_cur_slot].dev_present || !g_usb_slots[g_cur_slot].media_present) {
        SendMessageW(g_lb_rem, LB_ADDSTRING, 0u, (LONG)(uintptr_t)u"[空槽位 ― 插入后点「重新加载」]");
        return;
    }
    HANDLE h = open_drv("\\\\.\\USB8089");
    if (h == INVALID_HANDLE_VALUE) return;
    YL_FAT_VOL v;
    if (!yl_fat_mount_gen(h, g_cur_slot, 0u, &v)) {
        CloseHandle(h);
        SendMessageW(g_lb_rem, LB_ADDSTRING, 0u, (LONG)(uintptr_t)u"[无法识别的分区格式]");
        return;
    }
    DWORD dclus = g_rem_dir_clus[g_cur_slot];
    if (dclus == 0u && v.is_fat32) dclus = v.root_clus;
    yl_fat_scan_dir(h, &v, dclus, 0, 0, g_rem_items, YL_MAX_DIR_ITEMS, &g_rem_cnt, 0);
    CloseHandle(h);

    for (DWORD i = 0u; i < g_rem_cnt; ++i) {
        WCHAR row[160], wn[128];
        row[0] = 0u; wn[0] = 0u;
        MultiByteToWideChar(0u, 0u, g_rem_items[i].name, -1, wn, 126);
        if (g_rem_items[i].attr & 0x10u) {
            yl_wcat(row, u"[目录] ", 160u);
            yl_wcat(row, wn, 160u);
        } else {
            yl_wcat(row, wn, 160u);
            yl_wcat_ascii(row, "  (", 160u);
            yl_wcat_u32(row, g_rem_items[i].file_size, 160u);
            yl_wcat_ascii(row, " B)", 160u);
        }
        SendMessageW(g_lb_rem, LB_ADDSTRING, 0u, (LONG)(uintptr_t)row);
    }
    if (g_rem_cnt == 0u)
        SendMessageW(g_lb_rem, LB_ADDSTRING, 0u, (LONG)(uintptr_t)u"(当前目录为空)");
    else
        SendMessageW(g_lb_rem, LB_SETCURSEL, 0u, 0);
}

static void refresh_loc_dir(void)
{
    if (!g_lb_loc) return;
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
                yl_wcat(row, u"[目录] ", 160u);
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
}

/* USB Bus & Mounted Devices Detail Popup Window */
static void populate_usb_tree_popup(void)
{
    if (!g_tree_list) return;
    SendMessageW(g_tree_list, LB_RESETCONTENT, 0u, 0);
    query_usb_all();
    if (!g_usb_ok) {
        SendMessageW(g_tree_list, LB_ADDSTRING, 0u, (LONG)(uintptr_t)u"[USB8089.SYS 驱动未加载]");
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
        yl_wcat(line, u"  端口数=", 180u);
        yl_wcat_u32(line, hc->num_ports, 180u);
        SendMessageW(g_tree_list, LB_ADDSTRING, 0u, (LONG)(uintptr_t)line);

        for (DWORD d = 0u; d < USB8089_MAX_DEVS; ++d) {
            const USB8089_DEV_INFO *dv = &g_usb_devs[d];
            if (!dv->active || dv->hc_index != i) continue;
            WCHAR dl[180], prod[40];
            yl_wcpy(dl, u"  └─ Port ", 180u);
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
            if (dv->driver_role == 1u) yl_wcat(dl, u" -> USB 集线器", 180u);
            else if (dv->driver_role == 2u) yl_wcat(dl, u" -> HID 键盘", 180u);
            else if (dv->driver_role == 3u) yl_wcat(dl, u" -> HID 鼠标", 180u);
            else if (dv->driver_role == 4u && dv->slot_assigned < 3u) {
                yl_wcat(dl, u" -> 存储槽位 ", 180u);
                yl_wcat_ascii(dl, (dv->slot_assigned == 0u) ? "S:" : ((dv->slot_assigned == 1u) ? "U:" : "V:"), 180u);
            } else if (dv->driver_role == 5u || dv->vid_pid == 0x0bda8189u) {
                yl_wcat(dl, u" -> 无线网卡", 180u);
            }
            SendMessageW(g_tree_list, LB_ADDSTRING, 0u, (LONG)(uintptr_t)dl);
        }
    }
}

static LONG usb_tree_wnd_proc(HWND hwnd, UINT msg, UINT wp, LONG lp)
{
    if (msg == WM_CREATE) {
        g_tree_list = CreateWindowExW(0u, u"LISTBOX", u"",
                                      WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | LBS_NOINTEGRALHEIGHT,
                                      12, 32, 540, 168, hwnd, (HMENU)(uintptr_t)ID_TREE_LIST, g_inst, 0);
        HWND br = CreateWindowExW(0u, u"BUTTON", u"刷新(&F)",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                  380, 208, 82, 24, hwnd, (HMENU)(uintptr_t)ID_TREE_REFRESH, g_inst, 0);
        HWND bc = CreateWindowExW(0u, u"BUTTON", u"关闭(&C)",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                  470, 208, 82, 24, hwnd, (HMENU)(uintptr_t)ID_TREE_CLOSE, g_inst, 0);
        SendMessageW(g_tree_list, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);
        SendMessageW(br, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);
        SendMessageW(bc, WM_SETFONT, (UINT)(uintptr_t)g_font_bold, 1);
        populate_usb_tree_popup();
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        HGDIOBJ oldf = SelectObject(hdc, g_font);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, YL_CLR_DKSHADOW);
        yl_text_out(hdc, 12, 11, u"已枚举的 PCI 主机控制器与各端口挂载的 USB 设备拓扑：");
        yl_draw_bevel(hdc, 11, 31, 542, 170, 1, 0);
        SelectObject(hdc, oldf);
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_COMMAND) {
        WORD id = (WORD)(wp & 0xffffu);
        if (id == ID_TREE_REFRESH) { populate_usb_tree_popup(); return 0; }
        if (id == ID_TREE_CLOSE || id == 2u) { DestroyWindow(hwnd); g_tree_wnd = 0; g_tree_list = 0; return 0; }
    }
    if (msg == WM_CLOSE) {
        DestroyWindow(hwnd);
        g_tree_wnd = 0;
        g_tree_list = 0;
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
    g_tree_wnd = CreateWindowExW(0u, u"YL8089_USBTREE_CLS", u"USB 总线控制器与挂载设备详情",
                                 WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_DLGFRAME | WS_VISIBLE,
                                 (sw - 572) / 2, (sh - 270) / 2, 572, 270,
                                 g_hwnd, 0, g_inst, 0);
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
        yl_wcpy(g_mme_name, u"(未注册 MME 音频设备)", 48u);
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
 * Tab Switching & Classic NT 3.51 Rendering
 * ============================================================================ */
static void switch_tab(INT new_tab)
{
    if (new_tab < 0 || new_tab >= TAB_COUNT || new_tab == g_cur_tab) return;
    g_cur_tab = new_tab;
    for (DWORD i = 0u; i < g_ctrl_cnt; ++i) {
        ShowWindow(g_ctrls[i].h, (g_ctrls[i].tab == g_cur_tab) ? SW_SHOW : SW_HIDE);
    }
    if (new_tab == TAB_PWR)  query_power_and_cache();
    if (new_tab == TAB_WIFI) query_wifi_status();
    if (new_tab == TAB_USB)  { query_usb_all(); refresh_slot_combo(); refresh_rem_dir(); refresh_loc_dir(); }
    if (new_tab == TAB_AUD)  query_audio_status();
    if (new_tab == TAB_ADV)  { query_power_and_cache(); query_usb_all(); }

    WCHAR msg[80];
    yl_wcpy(msg, u"当前选项卡：「", 80u);
    yl_wcat(msg, g_tab_titles[new_tab], 80u);
    yl_wcat(msg, u"」", 80u);
    set_status_bar(msg);
    InvalidateRect(g_hwnd, 0, 1);
}

static void draw_folder_tabs(HDC hdc, INT bx, INT by, INT bw, INT bh)
{
    /* Main tab body frame */
    yl_draw_bevel(hdc, bx, by, bw, bh, 0, 1);

    INT tx = bx + 2;
    for (INT i = 0; i < TAB_COUNT; ++i) {
        INT tw = g_tab_widths[i];
        BOOL act = (i == g_cur_tab);
        INT ty = act ? (by - 23) : (by - 21);
        INT th = act ? 24 : 21;

        yl_fill_rect_clr(hdc, tx, ty, tw, th, YL_CLR_FACE);
        HPEN p_hi = CreatePen(PS_SOLID, 1, YL_CLR_HILIGHT);
        HPEN p_sh = CreatePen(PS_SOLID, 1, YL_CLR_SHADOW);
        HPEN p_dk = CreatePen(PS_SOLID, 1, YL_CLR_DKSHADOW);
        HGDIOBJ oldp = SelectObject(hdc, p_hi);

        MoveToEx(hdc, tx, ty + th - 1, 0);
        LineTo(hdc, tx, ty + 2);
        LineTo(hdc, tx + 2, ty);
        LineTo(hdc, tx + tw - 3, ty);

        SelectObject(hdc, p_sh);
        MoveToEx(hdc, tx + tw - 2, ty + 1, 0);
        LineTo(hdc, tx + tw - 2, ty + th - 1);
        SelectObject(hdc, p_dk);
        MoveToEx(hdc, tx + tw - 1, ty + 2, 0);
        LineTo(hdc, tx + tw - 1, ty + th - 1);

        if (act) {
            /* Erase body top highlight beneath active tab so tab merges seamlessly */
            HPEN p_fc = CreatePen(PS_SOLID, 1, YL_CLR_FACE);
            SelectObject(hdc, p_fc);
            MoveToEx(hdc, tx + 1, by, 0);
            LineTo(hdc, tx + tw - 2, by);
            SelectObject(hdc, oldp);
            DeleteObject(p_fc);
        } else {
            SelectObject(hdc, oldp);
        }
        DeleteObject(p_hi);
        DeleteObject(p_sh);
        DeleteObject(p_dk);

        HGDIOBJ oldf = SelectObject(hdc, (act && g_tab_titles[i][0] > 127u) ? g_font_bold : g_font);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, act ? YL_CLR_NAVY : YL_CLR_DKSHADOW);
        INT slen = (INT)yl_wlen(g_tab_titles[i]);
        INT px_w = 0;
        for (INT c = 0; c < slen; ++c)
            px_w += (g_tab_titles[i][c] > 127u) ? 12 : 6;
        INT text_x = tx + (tw - px_w) / 2;
        if (text_x < tx + 6) text_x = tx + 6;
        TextOutW(hdc, text_x, ty + (act ? 5 : 4), g_tab_titles[i], slen);
        SelectObject(hdc, oldf);

        tx += tw + 2;
    }
}

static void paint_tab_pwr(HDC hdc)
{
    yl_draw_group(hdc, 18, 40, 326, 258, u"电池供电与散热状态", g_font);
    yl_draw_group(hdc, 354, 40, 328, 128, u"LCD 屏幕背光亮度调节 (0 ~ 8 级)", g_font);
    yl_draw_group(hdc, 354, 178, 328, 120, u"笔记本硬件电源控制", g_font);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, YL_CLR_DKSHADOW);
    SelectObject(hdc, g_font);

    if (!g_pwr_ok) {
        yl_text_out(hdc, 30, 68, u"状态：未检测到 YLPOWER 驱动（请先运行安装程序）");
        yl_draw_seg_bar(hdc, 30, 114, 300, 16, 0u, 16u);
        yl_draw_seg_bar(hdc, 368, 92, 300, 16, 0u, 16u);
    } else if (g_pwr_info[3] == 0xffu && g_pwr_info[8] == 0xffu && g_pwr_info[11] == 0xffffu) {
        yl_text_out(hdc, 30, 64,  u"外接适配器 (AC)：");
        SetTextColor(hdc, YL_CLR_NAVY);
        yl_text_out(hdc, 152, 64, u"交流直供 (未检测到物理 EC 芯片)");
        SetTextColor(hdc, YL_CLR_DKSHADOW);
        yl_text_out(hdc, 30, 88,  u"电池剩余电量：");
        yl_text_out(hdc, 152, 88, u"N/A");
        yl_draw_seg_bar(hdc, 30, 108, 300, 16, 0u, 100u);
        yl_text_out(hdc, 30, 138, u"电池端电压：");
        yl_text_out(hdc, 152, 138, u"-- mV");
        yl_text_out(hdc, 30, 162, u"充放电电流：");
        yl_text_out(hdc, 152, 162, u"-- mA");
        yl_text_out(hdc, 30, 186, u"处理器温度：");
        yl_text_out(hdc, 152, 186, u"-- ℃");
        yl_text_out(hdc, 30, 210, u"散热风扇状态：");
        yl_text_out(hdc, 152, 210, u"未连接物理 EC");

        yl_text_out(hdc, 368, 66, u"当前背光等级：");
        SetTextColor(hdc, YL_CLR_NAVY);
        yl_text_out(hdc, 480, 66, u"N/A (无物理 EC 背光)");
        SetTextColor(hdc, YL_CLR_DKSHADOW);
        yl_draw_seg_bar(hdc, 368, 90, 300, 16, 0u, 8u);
    } else {
        BOOL ac_on = (g_pwr_info[8] & 1u) ? 1u : 0u;
        BOOL chg   = (g_pwr_info[10] != 0u) ? 1u : 0u;
        yl_text_out(hdc, 30, 64, u"外接适配器 (AC)：");
        SetTextColor(hdc, YL_CLR_NAVY);
        yl_text_out(hdc, 152, 64, ac_on ? (chg ? u"已接入 / 正在充电" : u"已接入") : u"未接入 (电池供电)");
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
        yl_text_out(hdc, 30, 88, u"电池剩余电量：");
        SetTextColor(hdc, YL_CLR_NAVY);
        yl_text_out(hdc, 152, 88, btxt);
        SetTextColor(hdc, YL_CLR_DKSHADOW);
        yl_draw_seg_bar(hdc, 30, 108, 300, 16, pct, 100u);

        WCHAR vtxt[64];
        vtxt[0] = 0u; yl_wcat_u32(vtxt, g_pwr_info[11], 64u); yl_wcat_ascii(vtxt, " mV", 64u);
        yl_text_out(hdc, 30, 138, u"电池端电压：");
        yl_text_out(hdc, 152, 138, vtxt);

        vtxt[0] = 0u; yl_wcat_s32(vtxt, (LONG)(int16_t)(g_pwr_info[12] & 0xffffu), 64u); yl_wcat_ascii(vtxt, " mA", 64u);
        yl_text_out(hdc, 30, 162, u"充放电电流：");
        yl_text_out(hdc, 152, 162, vtxt);

        vtxt[0] = 0u; yl_wcat_u32(vtxt, g_pwr_info[3], 64u); yl_wcat(vtxt, u" ℃", 64u);
        yl_text_out(hdc, 30, 186, u"处理器温度：");
        SetTextColor(hdc, YL_CLR_NAVY);
        yl_text_out(hdc, 152, 186, vtxt);
        SetTextColor(hdc, YL_CLR_DKSHADOW);

        yl_text_out(hdc, 30, 210, u"散热风扇状态：");
        yl_text_out(hdc, 152, 210, g_pwr_info[4] ? u"EC 自动温控" : u"手动模式");

        WCHAR blbl[64];
        yl_wcpy(blbl, u"第 ", 64u);
        yl_wcat_u32(blbl, g_pwr_info[1], 64u);
        yl_wcat(blbl, u" 级 (共 8 级)", 64u);
        yl_text_out(hdc, 368, 66, u"当前背光等级：");
        SetTextColor(hdc, YL_CLR_NAVY);
        yl_text_out(hdc, 480, 66, blbl);
        SetTextColor(hdc, YL_CLR_DKSHADOW);
        yl_draw_seg_bar(hdc, 368, 90, 300, 16, g_pwr_info[1], 8u);
    }

    yl_text_out(hdc, 368, 204, u"直接切断整机电源或执行 EC 硬件复位重启：");
}

static void paint_tab_wifi(HDC hdc)
{
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, YL_CLR_DKSHADOW);
    SelectObject(hdc, g_font);
    yl_text_out(hdc, 18, 46, u"周边 2.4GHz 热点 (信道 1~13)：");
    yl_draw_bevel(hdc, 17, 67, 386, 198, 1, 0);

    /* Bottom link summary box on left */
    yl_fill_rect_clr(hdc, 18, 271, 384, 24, YL_CLR_LIGHTBG);
    yl_draw_bevel(hdc, 18, 271, 384, 24, 1, 0);

    WCHAR ltxt[128];
    if (!g_wifi_ok) {
        yl_wcpy(ltxt, u"未检测到 RTL8187B 无线网卡", 128u);
    } else if (!g_wifi_st.rf_on) {
        yl_wcpy(ltxt, u"硬件射频电源已关闭", 128u);
    } else if (g_wifi_st.state == WIFI_STATE_CONNECTED) {
        WCHAR ws[40]; yl_zero(ws, sizeof(ws));
        MultiByteToWideChar(0u, 0u, g_wifi_st.ssid, -1, ws, 38);
        yl_wcpy(ltxt, u"已连接 \"", 128u);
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
        yl_wcpy(ltxt, u"未连接 (射频已开启，可从列表选择或输入隐藏 SSID)", 128u);
    }
    yl_text_out(hdc, 24, 277, ltxt);

    yl_draw_group(hdc, 412, 40, 270, 194, u"热点连接与开机自动重连", g_font);
    yl_text_out(hdc, 422, 64, u"网络名称 (SSID)：");
    yl_draw_bevel(hdc, 421, 83, 252, 24, 1, 0);
    yl_text_out(hdc, 422, 114, u"安全类型：");
    yl_text_out(hdc, 422, 166, u"无线密钥：");
    yl_draw_bevel(hdc, 421, 185, 252, 24, 1, 0);
}

static void paint_tab_usb(HDC hdc)
{
    /* Clickable Top Bus Summary Bar */
    yl_fill_rect_clr(hdc, 18, 40, 664, 28, YL_CLR_LIGHTBG);
    yl_draw_bevel(hdc, 18, 40, 664, 28, 1, 0);

    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, g_font);
    SetTextColor(hdc, YL_CLR_DKSHADOW);
    yl_text_out(hdc, 26, 48, u"总线状态:");

    WCHAR bsum[120];
    if (!g_usb_ok) {
        yl_wcpy(bsum, u"USB8089 驱动未加载 [查看详情]", 120u);
    } else {
        yl_wcpy(bsum, u"", 120u);
        yl_wcat_u32(bsum, g_usb_st.hc_count, 120u);
        yl_wcat(bsum, u" 控制器 / ", 120u);
        yl_wcat_u32(bsum, g_usb_st.dev_count, 120u);
        yl_wcat(bsum, u" 设备在线 [查看详情]", 120u);
    }
    SetTextColor(hdc, YL_CLR_NAVY);
    yl_text_out(hdc, 86, 48, bsum);

    SetTextColor(hdc, YL_CLR_DKSHADOW);
    yl_text_out(hdc, 298, 48, u"| 模式:");
    SetTextColor(hdc, YL_CLR_NAVY);
    yl_text_out(hdc, 344, 48, (g_usb_ok && g_usb_st.force_ohci) ? u"兼容 (OHCI 1.1)" : u"高速 (EHCI+OHCI)");
    SetTextColor(hdc, YL_CLR_DKSHADOW);

    yl_text_out(hdc, 18, 80, u"存储槽位：");

    WCHAR rhdr[96];
    yl_wcpy(rhdr, u"USB/SD 目录 (", 96u);
    yl_wcat_ascii(rhdr, (g_cur_slot == 0u) ? "S:" : ((g_cur_slot == 1u) ? "U:" : "V:"), 96u);
    yl_wcat(rhdr, g_rem_dir_disp[g_cur_slot][0] ? g_rem_dir_disp[g_cur_slot] : u"\\", 96u);
    yl_wcat_ascii(rhdr, ")", 96u);
    yl_text_out(hdc, 18, 108, rhdr);

    WCHAR lhdr[120];
    yl_wcpy(lhdr, u"本地目录 (", 120u);
    yl_wcat(lhdr, g_loc_dir, 120u);
    yl_wcat_ascii(lhdr, ")", 120u);
    yl_text_out(hdc, 404, 108, lhdr);

    yl_draw_bevel(hdc, 17, 125, 278, 174, 1, 0);
    yl_draw_bevel(hdc, 403, 125, 280, 174, 1, 0);
}

static void paint_tab_aud(HDC hdc)
{
    yl_draw_group(hdc, 18, 40, 326, 168, u"CS5536 AC'97 内核与 Codec 状态", g_font);
    yl_draw_group(hdc, 18, 218, 326, 80, u"内核 DMA 直通蜂鸣自检", g_font);
    yl_draw_group(hdc, 354, 40, 328, 258, u"MME 波形文件回放测试", g_font);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, YL_CLR_DKSHADOW);
    SelectObject(hdc, g_font);

    yl_text_out(hdc, 30, 68, u"AC'97 Codec：");
    SetTextColor(hdc, YL_CLR_NAVY);
    if (g_aud_ok && ((g_aud_st[1] >> 8) == 0x00414c47u))
        yl_text_out(hdc, 144, 68, u"Realtek ALC203 (0x414C4760)");
    else if (g_aud_ok)
        yl_text_out(hdc, 144, 68, u"AC'97 Codec 在线");
    else
        yl_text_out(hdc, 144, 68, u"未检测到 CS5536AC 驱动");
    SetTextColor(hdc, YL_CLR_DKSHADOW);

    yl_text_out(hdc, 30, 96, u"MME WaveOut：");
    yl_text_out(hdc, 144, 96, g_mme_name);

    yl_text_out(hdc, 30, 124, u"硬件定频采样率：");
    yl_text_out(hdc, 144, 124, u"48,000 Hz (16-bit 立体声)");

    WCHAR cnts[80];
    yl_wcpy(cnts, u"IRQ=", 80u);
    yl_wcat_u32(cnts, g_aud_ok ? g_aud_st[2] : 0u, 80u);
    yl_wcat_ascii(cnts, " / ", 80u);
    yl_wcat_u32(cnts, g_aud_ok ? g_aud_st[3] : 0u, 80u);
    yl_wcat_ascii(cnts, " B", 80u);
    yl_text_out(hdc, 30, 152, u"中断 / 已播字节：");
    yl_text_out(hdc, 144, 152, cnts);

    yl_text_out(hdc, 30, 250, u"测试扬声器通路：");

    yl_text_out(hdc, 368, 66, u"WAV 音频文件：");
    yl_draw_bevel(hdc, 367, 85, 240, 24, 1, 0);

    WCHAR ptxt[64];
    DWORD pct = (g_wav_data_len > 0u) ? ((g_wav_cur_bytes * 100u) / g_wav_data_len) : 0u;
    if (pct > 100u) pct = 100u;
    if (g_wav_state == 1u)      yl_wcpy(ptxt, u"播放中 (", 64u);
    else if (g_wav_state == 2u) yl_wcpy(ptxt, u"已暂停 (", 64u);
    else                        yl_wcpy(ptxt, u"已停止 (", 64u);
    yl_wcat_u32(ptxt, pct, 64u);
    yl_wcat_ascii(ptxt, "%)", 64u);

    yl_text_out(hdc, 368, 126, u"硬件 DMA 播放位置：");
    yl_text_out(hdc, 560, 126, ptxt);
    yl_draw_seg_bar(hdc, 368, 146, 300, 18, pct, 100u);

    yl_text_out(hdc, 368, 256, u"支持播放中途原地暂停与无缝续播。");
}

static void paint_tab_adv(HDC hdc)
{
    yl_draw_group(hdc, 18, 40, 326, 118, u"同色缓存遥测 (Loongson-2F M3.2)", g_font);
    yl_draw_group(hdc, 18, 166, 326, 132, u"常驻硬件看门狗 (CPU IP7)", g_font);
    yl_draw_group(hdc, 354, 40, 328, 98, u"USB 键鼠状态 (HID 通道)", g_font);
    yl_draw_group(hdc, 354, 146, 328, 152, u"KB3310B EC 寄存器读写 / Dump", g_font);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, YL_CLR_DKSHADOW);
    SelectObject(hdc, g_font);

    if (!g_cache_ok) {
        yl_text_out(hdc, 30, 66, u"状态：无法读取缓存统计 (需加载 YLPOWER)");
    } else {
        DWORD c3 = g_cache_info[2], c2 = g_cache_info[3], tot = c3 + c2;
        DWORD pct = 0u;
        if (tot > 0u) {
            pct = (c3 > 40000000u) ? (c3 / ((tot / 100u) ? (tot / 100u) : 1u)) : ((c3 * 100u) / tot);
        }
        yl_text_out(hdc, 30, 60, u"缓存模式：");
        SetTextColor(hdc, YL_CLR_NAVY);
        yl_text_out(hdc, 168, 60, (g_cache_info[1] == 2u) ? u"Mode 2 (同色感知 WB)" : u"Mode 0/1");
        SetTextColor(hdc, YL_CLR_DKSHADOW);

        WCHAR buf[48];
        buf[0] = 0u; yl_wcat_u32(buf, c3, 48u);
        yl_text_out(hdc, 30, 82, u"同色可缓存 (CCA=3)：");
        yl_text_out(hdc, 168, 82, buf);

        buf[0] = 0u; yl_wcat_u32(buf, c2, 48u);
        yl_text_out(hdc, 30, 104, u"无缓存降级 (CCA=2)：");
        yl_text_out(hdc, 168, 104, buf);

        buf[0] = 0u; yl_wcat_u32(buf, pct, 48u); yl_wcat_ascii(buf, " %", 48u);
        yl_text_out(hdc, 30, 126, u"同色装填比例：");
        SetTextColor(hdc, YL_CLR_NAVY);
        yl_text_out(hdc, 168, 126, buf);
        SetTextColor(hdc, YL_CLR_DKSHADOW);
    }

    if (!g_diag_ok) {
        yl_text_out(hdc, 30, 192, u"状态：需要加载 USB8089 读取看门狗状态");
    } else {
        WCHAR w1[96], w2[96];
        yl_wcpy(w1, u"IP7=", 96u); yl_wcat_u32(w1, g_m0_diag.ip7_ticks, 96u);
        yl_wcat_ascii(w1, "  IP6=", 96u); yl_wcat_u32(w1, g_m0_diag.ip6_irqs, 96u);
        yl_wcat_ascii(w1, "  IP2=", 96u); yl_wcat_u32(w1, g_m0_diag.ip2_irqs, 96u);
        yl_text_out(hdc, 30, 190, w1);

        SelectObject(hdc, g_font_bold);
        SetTextColor(hdc, (g_m0_diag.freeze_latched || g_m0_diag.bugcheck_code) ? YL_RGB(180, 0, 0) : YL_CLR_GREEN);
        yl_text_out(hdc, 286, 190, (g_m0_diag.freeze_latched || g_m0_diag.bugcheck_code) ? u"告警" : u"正常");
        SetTextColor(hdc, YL_CLR_DKSHADOW);
        SelectObject(hdc, g_font);

        yl_wcpy(w2, u"Storm=", 96u); yl_wcat_u32(w2, g_m0_diag.storm_events, 96u);
        yl_wcat_ascii(w2, "  Freeze=", 96u); yl_wcat_u32(w2, g_m0_diag.freeze_latched, 96u);
        yl_wcat(w2, u"  横幅:", 96u);
        yl_wcat(w2, g_m0_diag.manual_trigger ? u"显示中" : u"隐藏", 96u);
        yl_text_out(hdc, 30, 214, w2);
    }

    /* USB HID Status */
    WCHAR hk[96], hm[96], hp[96];
    yl_wcpy(hk, u"键盘: ", 96u);
    yl_wcat(hk, (g_usb_ok && g_usb_st.kbd_connected) ? u"在线" : u"未连接", 96u);
    yl_wcat(hk, u"   事件计数 = ", 96u);
    yl_wcat_u32(hk, g_usb_ok ? g_usb_st.hid_kbd_events : 0u, 96u);
    yl_text_out(hdc, 366, 62, hk);

    yl_wcpy(hm, u"鼠标: ", 96u);
    yl_wcat(hm, (g_usb_ok && g_usb_st.mou_connected) ? u"在线" : u"未连接", 96u);
    yl_wcat(hm, u"   事件计数 = ", 96u);
    yl_wcat_u32(hm, g_usb_ok ? g_usb_st.hid_mou_events : 0u, 96u);
    yl_text_out(hdc, 366, 86, hm);

    yl_wcpy(hp, u"末包报告: ", 96u);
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
    yl_text_out(hdc, 366, 110, hp);

    /* EC Register Read/Write/Dump Labels */
    yl_text_out(hdc, 364, 172, u"地址:");
    yl_draw_bevel(hdc, 395, 168, 52, 22, 1, 0);
    yl_text_out(hdc, 452, 172, u"值:");
    yl_draw_bevel(hdc, 471, 168, 42, 22, 1, 0);
    yl_draw_bevel(hdc, 363, 196, 310, 94, 1, 0);
}

/* ============================================================================
 * Main Window Procedure & Action Dispatch
 * ============================================================================ */
static void create_all_controls(void)
{
    /* Tab 0: 电源 */
    add_tab_ctrl(TAB_PWR, u"BUTTON", u"刷新状态(&F)", BS_PUSHBUTTON | WS_TABSTOP, 240, 262, 92, 24, ID_PWR_REFRESH, 0);
    add_tab_ctrl(TAB_PWR, u"BUTTON", u"↓ 调暗一级(&D)", BS_PUSHBUTTON | WS_TABSTOP, 368, 126, 144, 26, ID_PWR_BRT_DN, 0);
    add_tab_ctrl(TAB_PWR, u"BUTTON", u"↑ 调亮一级(&U)", BS_PUSHBUTTON | WS_TABSTOP, 524, 126, 144, 26, ID_PWR_BRT_UP, 0);
    add_tab_ctrl(TAB_PWR, u"BUTTON", u"软关机断电(&P)...", BS_PUSHBUTTON | WS_TABSTOP, 368, 244, 144, 28, ID_PWR_OFF, 0);
    add_tab_ctrl(TAB_PWR, u"BUTTON", u"EC 硬件重启(&B)...", BS_PUSHBUTTON | WS_TABSTOP, 524, 244, 144, 28, ID_PWR_REBOOT, 0);

    /* Tab 1: 无线网络 */
    g_btn_rf    = add_tab_ctrl(TAB_WIFI, u"BUTTON", u"射频: 开启", BS_PUSHBUTTON | WS_TABSTOP, 226, 41, 84, 22, ID_WIFI_RF, 0);
    g_btn_wscan = add_tab_ctrl(TAB_WIFI, u"BUTTON", u"扫描热点(&S)", BS_PUSHBUTTON | WS_TABSTOP, 316, 41, 86, 22, ID_WIFI_SCAN, 0);
    g_lb_wifi   = add_tab_ctrl(TAB_WIFI, u"LISTBOX", u"", WS_BORDER | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
                               18, 68, 384, 196, ID_WIFI_LIST, g_font_mono);
    g_chk_hidden = add_tab_ctrl(TAB_WIFI, u"BUTTON", u"隐藏网络", BS_AUTOCHECKBOX | WS_TABSTOP, 594, 61, 78, 18, ID_WIFI_HIDDEN, 0);
    g_ed_ssid    = add_tab_ctrl(TAB_WIFI, u"EDIT", u"", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 422, 84, 250, 22, ID_WIFI_SSID, 0);
    g_cb_sec     = add_tab_ctrl(TAB_WIFI, u"COMBOBOX", u"", WS_VSCROLL | WS_TABSTOP | CBS_DROPDOWNLIST, 422, 132, 250, 110, ID_WIFI_SEC, 0);
    SendMessageW(g_cb_sec, CB_ADDSTRING, 0u, (LONG)(uintptr_t)u"自动 / WPA2-PSK (AES/TKIP)");
    SendMessageW(g_cb_sec, CB_ADDSTRING, 0u, (LONG)(uintptr_t)u"WEP-40 / WEP-104");
    SendMessageW(g_cb_sec, CB_ADDSTRING, 0u, (LONG)(uintptr_t)u"开放网络 (无密码)");
    SendMessageW(g_cb_sec, CB_SETCURSEL, 0u, 0);
    g_ed_psk = add_tab_ctrl(TAB_WIFI, u"EDIT", u"", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL | ES_PASSWORD, 422, 186, 250, 22, ID_WIFI_PSK, 0);
    add_tab_ctrl(TAB_WIFI, u"BUTTON", u"连接网络(&C)", BS_DEFPUSHBUTTON | WS_TABSTOP, 412, 242, 131, 24, ID_WIFI_CONN, g_font_bold);
    add_tab_ctrl(TAB_WIFI, u"BUTTON", u"断开连接(&D)", BS_PUSHBUTTON | WS_TABSTOP, 551, 242, 131, 24, ID_WIFI_DISC, 0);
    add_tab_ctrl(TAB_WIFI, u"BUTTON", u"保存自连(&V)", BS_PUSHBUTTON | WS_TABSTOP, 412, 271, 131, 24, ID_WIFI_SAVE, 0);
    add_tab_ctrl(TAB_WIFI, u"BUTTON", u"清除配置(&F)", BS_PUSHBUTTON | WS_TABSTOP, 551, 271, 131, 24, ID_WIFI_FORGET, 0);

    /* Tab 2: USB */
    add_tab_ctrl(TAB_USB, u"BUTTON", u"切换模式(&M)", BS_PUSHBUTTON | WS_TABSTOP, 502, 43, 84, 22, ID_USB_MODE, 0);
    add_tab_ctrl(TAB_USB, u"BUTTON", u"重新加载(&R)", BS_DEFPUSHBUTTON | WS_TABSTOP, 592, 43, 84, 22, ID_USB_RELOAD, g_font_bold);
    g_cb_slot = add_tab_ctrl(TAB_USB, u"COMBOBOX", u"", WS_VSCROLL | WS_TABSTOP | CBS_DROPDOWNLIST, 86, 75, 290, 100, ID_USB_SLOT, 0);
    add_tab_ctrl(TAB_USB, u"BUTTON", u"刷新缓存(&Y)", BS_PUSHBUTTON | WS_TABSTOP, 502, 75, 84, 22, ID_USB_SYNC, 0);
    add_tab_ctrl(TAB_USB, u"BUTTON", u"安全弹出(&E)", BS_PUSHBUTTON | WS_TABSTOP, 592, 75, 84, 22, ID_USB_EJECT, 0);
    g_lb_rem = add_tab_ctrl(TAB_USB, u"LISTBOX", u"", WS_BORDER | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
                            18, 126, 276, 172, ID_USB_REMLIST, 0);
    add_tab_ctrl(TAB_USB, u"BUTTON", u"<- 拷入本地", BS_PUSHBUTTON | WS_TABSTOP, 304, 178, 90, 26, ID_USB_PULL, 0);
    add_tab_ctrl(TAB_USB, u"BUTTON", u"拷入U盘 ->", BS_PUSHBUTTON | WS_TABSTOP, 304, 216, 90, 26, ID_USB_PUSH, 0);
    add_tab_ctrl(TAB_USB, u"BUTTON", u"切换...", BS_PUSHBUTTON | WS_TABSTOP, 626, 104, 56, 19, ID_USB_LOCCHG, 0);
    g_lb_loc = add_tab_ctrl(TAB_USB, u"LISTBOX", u"", WS_BORDER | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
                            404, 126, 278, 172, ID_USB_LOCLIST, 0);

    /* Tab 3: 音频 */
    add_tab_ctrl(TAB_AUD, u"BUTTON", u"播放 440Hz+880Hz 测试音(&T)", BS_PUSHBUTTON | WS_TABSTOP, 152, 244, 178, 26, ID_AUD_TONE, 0);
    WCHAR def_wav[260];
    yl_wcpy(def_wav, g_win_dir, 260u);
    yl_wcat_ascii(def_wav, "\\TADA.WAV", 260u);
    g_ed_wav = add_tab_ctrl(TAB_AUD, u"EDIT", def_wav, WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 368, 86, 238, 22, ID_AUD_PATH, 0);
    add_tab_ctrl(TAB_AUD, u"BUTTON", u"浏览...", BS_PUSHBUTTON | WS_TABSTOP, 612, 85, 56, 24, ID_AUD_BROWSE, 0);
    add_tab_ctrl(TAB_AUD, u"BUTTON", u"播放(&P)", BS_DEFPUSHBUTTON | WS_TABSTOP, 368, 188, 70, 26, ID_AUD_PLAY, g_font_bold);
    add_tab_ctrl(TAB_AUD, u"BUTTON", u"暂停(&U)", BS_PUSHBUTTON | WS_TABSTOP, 444, 188, 70, 26, ID_AUD_PAUSE, 0);
    add_tab_ctrl(TAB_AUD, u"BUTTON", u"继续(&G)", BS_PUSHBUTTON | WS_TABSTOP, 520, 188, 70, 26, ID_AUD_RESUME, 0);
    add_tab_ctrl(TAB_AUD, u"BUTTON", u"■ 停止(&S)", BS_PUSHBUTTON | WS_TABSTOP, 596, 188, 72, 26, ID_AUD_STOP, 0);

    /* Tab 4: 高级 */
    add_tab_ctrl(TAB_ADV, u"BUTTON", u"显示顶部横幅", BS_PUSHBUTTON | WS_TABSTOP, 30, 256, 108, 24, ID_ADV_WDG_SHOW, 0);
    add_tab_ctrl(TAB_ADV, u"BUTTON", u"关闭顶部横幅", BS_PUSHBUTTON | WS_TABSTOP, 144, 256, 108, 24, ID_ADV_WDG_HIDE, 0);
    add_tab_ctrl(TAB_ADV, u"BUTTON", u"刷新", BS_PUSHBUTTON | WS_TABSTOP, 258, 256, 72, 24, ID_ADV_REFRESH, 0);
    g_ed_ec_addr = add_tab_ctrl(TAB_ADV, u"EDIT", u"0xF450", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 396, 169, 50, 20, ID_ADV_EC_ADDR, g_font_mono);
    g_ed_ec_val  = add_tab_ctrl(TAB_ADV, u"EDIT", u"0x00", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 472, 169, 40, 20, ID_ADV_EC_VAL, g_font_mono);
    add_tab_ctrl(TAB_ADV, u"BUTTON", u"读", BS_PUSHBUTTON | WS_TABSTOP, 518, 168, 42, 22, ID_ADV_EC_READ, 0);
    add_tab_ctrl(TAB_ADV, u"BUTTON", u"写", BS_PUSHBUTTON | WS_TABSTOP, 564, 168, 42, 22, ID_ADV_EC_WRITE, 0);
    add_tab_ctrl(TAB_ADV, u"BUTTON", u"Dump", BS_PUSHBUTTON | WS_TABSTOP, 610, 168, 62, 22, ID_ADV_EC_DUMP, 0);
    g_lb_ec_dump = add_tab_ctrl(TAB_ADV, u"LISTBOX", u"", WS_BORDER | WS_VSCROLL | LBS_NOINTEGRALHEIGHT,
                                364, 197, 308, 92, ID_ADV_EC_LIST, g_font_mono);
}

static void handle_command(HWND hwnd, WORD id, WORD code)
{
    /* --- Tab 0: Power --- */
    if (id == ID_PWR_REFRESH) {
        query_power_and_cache();
        set_status_bar(u"已刷新电池供电与散热状态。");
        InvalidateRect(hwnd, 0, 0);
        return;
    }
    if (id == ID_PWR_BRT_DN) { step_backlight(-1); return; }
    if (id == ID_PWR_BRT_UP) { step_backlight(1);  return; }
    if (id == ID_PWR_OFF) {
        if (MessageBoxW(hwnd, u"确认立即关闭计算机并切断主机电源吗？\r\n请先保存所有未完成的工作。",
                        u"软关机断电", MB_YESNO | MB_ICONWARNING) == IDYES) {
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
        if (MessageBoxW(hwnd, u"确认立即执行 KB3310B EC 硬件冷重启吗？",
                        u"EC 硬件重启", MB_YESNO | MB_ICONWARNING) == IDYES) {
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
        if (SendMessageW(g_chk_hidden, BM_GETCHECK, 0u, 0) == BST_CHECKED)
            set_status_bar(u"已启用隐藏网络模式：请直接输入热点的准确 SSID 与密码后点击「连接网络」。");
        return;
    }
    if (id == ID_WIFI_LIST && code == LBN_SELCHANGE) {
        LONG sel = SendMessageW(g_lb_wifi, LB_GETCURSEL, 0u, 0);
        if (sel >= 0 && (DWORD)sel < g_wifi_bss_cnt) {
            DWORD bi = g_wifi_bss_map[(DWORD)sel];
            WCHAR ws[40]; yl_zero(ws, sizeof(ws));
            MultiByteToWideChar(0u, 0u, g_wifi_bss[bi].ssid, -1, ws, 38);
            SetWindowTextW(g_ed_ssid, ws);
            if (g_wifi_bss[bi].sec_mode == WIFI_SEC_OPEN) SendMessageW(g_cb_sec, CB_SETCURSEL, 2u, 0);
            else if (g_wifi_bss[bi].sec_mode == WIFI_SEC_WEP) SendMessageW(g_cb_sec, CB_SETCURSEL, 1u, 0);
            else SendMessageW(g_cb_sec, CB_SETCURSEL, 0u, 0);
        }
        return;
    }
    if (id == ID_WIFI_RF) {
        HANDLE h = open_drv("\\\\.\\RTL8187B");
        if (h == INVALID_HANDLE_VALUE) { set_status_bar(u"未找到 RTL8187B 无线网卡驱动。"); return; }
        ULONG target = (g_wifi_ok && g_wifi_st.rf_on) ? 0u : 1u;
        ULONG out_v = 0u; DWORD ret = 0u;
        DeviceIoControl(h, IOCTL_WIFI_RF_CTRL, &target, 4u, &out_v, 4u, &ret, 0);
        CloseHandle(h);
        Sleep(target ? 400u : 120u);
        query_wifi_status();
        populate_wifi_listbox();
        set_status_bar(target ? u"已开启硬件无线射频电源。" : u"已关闭硬件无线射频电源。");
        InvalidateRect(hwnd, 0, 0);
        return;
    }
    if (id == ID_WIFI_SCAN) {
        if (g_wifi_busy) return;
        query_wifi_status();
        if (!g_wifi_ok || !g_wifi_st.rf_on) {
            set_status_bar(u"请先确认无线网卡已安装并开启射频开关！");
            return;
        }
        g_wifi_busy = 1u;
        DWORD tid = 0u;
        set_status_bar(u"正在后台扫描 1~13 信道无线网络...");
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
        WideCharToMultiByte(0u, 0u, wssid, -1, g_conn_job.ssid, 35, 0, 0);
        WideCharToMultiByte(0u, 0u, wpwd, -1, g_conn_job.psk, 66, 0, 0);
        if (!g_conn_job.ssid[0]) {
            set_status_bar(u"请先选择或输入无线网络名称 (SSID)。");
            return;
        }
        LONG cs = SendMessageW(g_cb_sec, CB_GETCURSEL, 0u, 0);
        g_conn_job.sec_sel = (cs >= 0) ? (DWORD)cs : 0u;
        g_wifi_busy = 1u;
        DWORD tid = 0u;
        set_status_bar(u"正在后台派生密钥并执行 802.11 关联与握手...");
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
        set_status_bar(u"已断开无线网络连接。");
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
            set_status_bar((id == ID_WIFI_SAVE)
                           ? (ok ? u"已保存当前无线配置，下次开机自动连接。" : u"保存失败：请先成功连接到无线网络。")
                           : u"已清除已保存的开机自动连接配置。");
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
            set_status_bar(u"有已挂载盘符缓存刷写失败，已中止切换控制器模式。");
            return;
        }
        DWORD m = g_usb_st.force_ohci ? 0u : 1u, ret = 0u;
        DeviceIoControl(h, IOCTL_USB8089_SET_MODE, &m, 4u, 0, 0u, &ret, 0);
        CloseHandle(h);
        Sleep(200u);
        query_usb_all();
        refresh_slot_combo();
        refresh_rem_dir();
        set_status_bar(m ? u"已切换至纯兼容模式 (OHCI 1.1)。" : u"已切换至高速自动模式 (EHCI+OHCI)。");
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
        g_rem_dir_clus[0] = 0u; g_rem_dir_clus[1] = 0u; g_rem_dir_clus[2] = 0u;
        g_rem_dir_disp[0][0] = 0u; g_rem_dir_disp[1][0] = 0u; g_rem_dir_disp[2][0] = 0u;
        query_usb_all();
        refresh_slot_combo();
        refresh_rem_dir();
        refresh_loc_dir();
        if (g_tree_wnd) populate_usb_tree_popup();
        set_status_bar(u"已重新加载 USB 总线与存储介质。");
        InvalidateRect(hwnd, 0, 0);
        return;
    }
    if (id == ID_USB_SYNC) {
        HANDLE h = open_drv("\\\\.\\USB8089");
        if (h != INVALID_HANDLE_VALUE) {
            int fr = yl_flush_slot_volume(h, g_cur_slot);
            CloseHandle(h);
            set_status_bar((fr < 0) ? u"刷写卷缓存失败（可能有文件正被占用）。" : u"已完成当前槽位写入缓存刷新。");
        }
        return;
    }
    if (id == ID_USB_EJECT) {
        HANDLE h = open_drv("\\\\.\\USB8089");
        if (h != INVALID_HANDLE_VALUE) {
            if (yl_flush_slot_volume(h, g_cur_slot) < 0) {
                CloseHandle(h);
                set_status_bar(u"卷缓存刷写失败，请先关闭占用的文件后再弹出。");
                return;
            }
            DWORD sl = g_cur_slot, ret = 0u;
            DeviceIoControl(h, IOCTL_USB8089_EJECT_SLOT, &sl, 4u, 0, 0u, &ret, 0);
            CloseHandle(h);
            query_usb_all();
            refresh_slot_combo();
            refresh_rem_dir();
            set_status_bar(u"已安全弹出存储槽位（更换介质后点「重新加载」即可识别）。");
            InvalidateRect(hwnd, 0, 0);
        }
        return;
    }
    if (id == ID_USB_REMLIST && code == LBN_DBLCLK) {
        LONG sel = SendMessageW(g_lb_rem, LB_GETCURSEL, 0u, 0);
        if (sel >= 0 && (DWORD)sel < g_rem_cnt && (g_rem_items[(DWORD)sel].attr & 0x10u)) {
            g_rem_dir_clus[g_cur_slot] = g_rem_items[(DWORD)sel].first_clus;
            if (c_streq_cs(g_rem_items[(DWORD)sel].name, "..")) {
                g_rem_dir_disp[g_cur_slot][0] = 0u;
            } else {
                WCHAR wn[64]; yl_zero(wn, sizeof(wn));
                MultiByteToWideChar(0u, 0u, g_rem_items[(DWORD)sel].name, -1, wn, 62);
                yl_wcat_ascii(g_rem_dir_disp[g_cur_slot], "\\", 120u);
                yl_wcat(g_rem_dir_disp[g_cur_slot], wn, 120u);
            }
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
        ofn.lpstrFilter     = u"所有文件 (*.*)\0*.*\0";
        ofn.lpstrFile       = picked;
        ofn.nMaxFile        = 256u;
        ofn.lpstrInitialDir = g_loc_dir;
        ofn.lpstrTitle      = u"选择本地工作目录中的任意文件以切换目录";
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
            set_status_bar(u"请先在左侧列表选中要拷入本地的文件。");
            return;
        }
        WCHAR dst[260], wn[128];
        yl_zero(wn, sizeof(wn));
        MultiByteToWideChar(0u, 0u, g_rem_items[(DWORD)sel].name, -1, wn, 126);
        yl_wcpy(dst, g_loc_dir, 260u);
        DWORD n = yl_wlen(dst);
        if (n > 0u && dst[n - 1u] != '\\') yl_wcat_ascii(dst, "\\", 260u);
        yl_wcat(dst, wn, 260u);

        HCURSOR oc = SetCursor(LoadCursorW(0, IDC_WAIT));
        HANDLE h = open_drv("\\\\.\\USB8089");
        int rc = -1;
        if (h != INVALID_HANDLE_VALUE) {
            rc = yl_fat_pull_entry(h, g_cur_slot, &g_rem_items[(DWORD)sel], dst);
            CloseHandle(h);
        }
        SetCursor(oc);
        refresh_loc_dir();
        set_status_bar((rc == 0) ? u"文件已成功拷入本地目录。" : u"拷入本地失败，请检查介质连接。");
        return;
    }
    if (id == ID_USB_PUSH) {
        LONG sel = SendMessageW(g_lb_loc, LB_GETCURSEL, 0u, 0);
        if (sel < 0 || (DWORD)sel >= g_loc_cnt || g_loc_items[(DWORD)sel].is_dir) {
            set_status_bar(u"请先在右侧列表选中要拷入U盘的本地文件。");
            return;
        }
        if (!g_usb_ok || !g_usb_slots[g_cur_slot].media_present) {
            set_status_bar(u"当前槽位未插入存储介质。");
            return;
        }
        WCHAR src[260];
        yl_wcpy(src, g_loc_dir, 260u);
        DWORD n = yl_wlen(src);
        if (n > 0u && src[n - 1u] != '\\') yl_wcat_ascii(src, "\\", 260u);
        yl_wcat(src, g_loc_items[(DWORD)sel].name, 260u);

        HCURSOR oc = SetCursor(LoadCursorW(0, IDC_WAIT));
        BOOL ok = 0u;
        if (!g_usb_slots[g_cur_slot].is_fat32) {
            /* Mounted FAT16: use native Win32 CopyFileW + volume cache flush (R09) */
            WCHAR dst16[260];
            dst16[0] = (g_cur_slot == 0u) ? 'S' : ((g_cur_slot == 1u) ? 'U' : 'V');
            dst16[1] = ':'; dst16[2] = '\\'; dst16[3] = 0u;
            yl_wcat(dst16, g_loc_items[(DWORD)sel].name, 260u);
            ok = CopyFileW(src, dst16, 0);
            HANDLE h = open_drv("\\\\.\\USB8089");
            if (h != INVALID_HANDLE_VALUE) { yl_flush_slot_volume(h, g_cur_slot); CloseHandle(h); }
        } else {
            char leaf_a[128];
            yl_zero(leaf_a, sizeof(leaf_a));
            WideCharToMultiByte(0u, 0u, g_loc_items[(DWORD)sel].name, -1, leaf_a, 126, 0, 0);
            HANDLE h = open_drv("\\\\.\\USB8089");
            if (h != INVALID_HANDLE_VALUE) {
                ok = (yl_fat32_push_file(h, g_cur_slot, g_rem_dir_clus[g_cur_slot], src, leaf_a) == 0);
                CloseHandle(h);
            }
        }
        SetCursor(oc);
        refresh_rem_dir();
        set_status_bar(ok ? u"文件已安全写入存储介质。" : u"写入失败（请检查写保护或剩余空间）。");
        return;
    }

    /* --- Tab 3: Audio --- */
    if (id == ID_AUD_TONE) {
        HANDLE h = open_drv("\\\\.\\CS5536AC0");
        if (h == INVALID_HANDLE_VALUE) { set_status_bar(u"未检测到 CS5536AC0 声卡驱动。"); return; }
        DWORD t1[2] = { 440u, 320u }, t2[2] = { 880u, 320u }, ret = 0u;
        DeviceIoControl(h, IOCTL_CS5536_PLAY_TONE, t1, sizeof(t1), 0, 0u, &ret, 0);
        DeviceIoControl(h, IOCTL_CS5536_PLAY_TONE, t2, sizeof(t2), 0, 0u, &ret, 0);
        CloseHandle(h);
        query_audio_status();
        set_status_bar(u"已完成 440Hz + 880Hz 测试音回放。");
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
        ofn.hwndOwner   = hwnd;
        ofn.lpstrFilter = u"波形声音 (*.WAV)\0*.WAV\0所有文件 (*.*)\0*.*\0";
        ofn.lpstrFile   = picked;
        ofn.nMaxFile    = 256u;
        ofn.lpstrTitle  = u"选择要测试播放的 WAV 音频文件";
        ofn.Flags       = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
        if (GetOpenFileNameW(&ofn) && picked[0]) {
            SetWindowTextW(g_ed_wav, picked);
        }
        return;
    }
    if (id == ID_AUD_PLAY) {
        WCHAR wp[260];
        yl_zero(wp, sizeof(wp));
        GetWindowTextW(g_ed_wav, wp, 256);
        if (start_wav_playback(wp))
            set_status_bar(u"正在播放 WAV 波形文件...");
        else
            set_status_bar(u"播放失败：请检查 WAV 文件路径及 MME 音频驱动。");
        InvalidateRect(hwnd, 0, 0);
        return;
    }
    if (id == ID_AUD_PAUSE) {
        if (g_hwo && g_wav_state == 1u) {
            waveOutPause(g_hwo);
            g_wav_state = 2u;
            set_status_bar(u"已原地暂停音频回放。");
            InvalidateRect(hwnd, 0, 0);
        }
        return;
    }
    if (id == ID_AUD_RESUME) {
        if (g_hwo && g_wav_state == 2u) {
            waveOutRestart(g_hwo);
            g_wav_state = 1u;
            set_status_bar(u"已继续音频回放。");
            InvalidateRect(hwnd, 0, 0);
        }
        return;
    }
    if (id == ID_AUD_STOP) {
        stop_wav_playback();
        query_audio_status();
        set_status_bar(u"已停止音频回放。");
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
            Sleep(30u);
            query_usb_all();
            set_status_bar((id == ID_ADV_WDG_SHOW) ? u"已开启屏幕顶部看门狗诊断横幅。" : u"已关闭屏幕顶部看门狗诊断横幅。");
            InvalidateRect(hwnd, 0, 0);
        }
        return;
    }
    if (id == ID_ADV_REFRESH) {
        query_power_and_cache();
        query_usb_all();
        set_status_bar(u"已刷新缓存遥测、看门狗与 USB 键鼠统计。");
        InvalidateRect(hwnd, 0, 0);
        return;
    }
    if (id == ID_ADV_EC_READ) {
        WCHAR wa[24]; yl_zero(wa, sizeof(wa));
        GetWindowTextW(g_ed_ec_addr, wa, 20);
        DWORD req[2] = { parse_hex_w(wa) & 0xffffu, 1u };
        BYTE val = 0u; DWORD ret = 0u;
        HANDLE h = open_drv("\\\\.\\YLPOWER0");
        if (h != INVALID_HANDLE_VALUE &&
            DeviceIoControl(h, IOCTL_YLPWR_EC_READ, req, 8u, &val, 1u, &ret, 0) && ret == 1u) {
            CloseHandle(h);
            WCHAR wv[16], msg[64];
            yl_wcpy(wv, u"0x", 16u); yl_wcat_hex(wv, val, 2u, 16u);
            SetWindowTextW(g_ed_ec_val, wv);
            yl_wcpy(msg, u"已读取 EC[0x", 64u); yl_wcat_hex(msg, req[0], 4u, 64u);
            yl_wcat_ascii(msg, "] = ", 64u); yl_wcat(msg, wv, 64u);
            set_status_bar(msg);
        } else {
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
            set_status_bar(u"读取 EC 寄存器失败。");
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
        WCHAR ask[160];
        yl_wcpy(ask, u"警告：直接写入 KB3310B EC 寄存器可能影响风扇或供电状态。\r\n确认向 EC[0x", 160u);
        yl_wcat_hex(ask, addr, 4u, 160u);
        yl_wcat(ask, u"] 写入 0x", 160u);
        yl_wcat_hex(ask, val, 2u, 160u);
        yl_wcat(ask, u" 吗？", 160u);
        if (MessageBoxW(hwnd, ask, u"EC 寄存器写入确认", MB_YESNO | MB_ICONWARNING) == IDYES) {
            HANDLE h = open_drv("\\\\.\\YLPOWER0");
            if (h != INVALID_HANDLE_VALUE) {
                DWORD req[2] = { addr, val }, ret = 0u;
                DeviceIoControl(h, IOCTL_YLPWR_EC_WRITE, req, 8u, 0, 0u, &ret, 0);
                CloseHandle(h);
                refresh_ec_dump(addr);
                set_status_bar(u"已完成 EC 寄存器写入。");
            }
        }
        return;
    }
    if (id == ID_ADV_EC_DUMP) {
        WCHAR wa[24]; yl_zero(wa, sizeof(wa));
        GetWindowTextW(g_ed_ec_addr, wa, 20);
        refresh_ec_dump(parse_hex_w(wa));
        set_status_bar(u"已刷新 64 字节 EC 寄存器十六进制视图。");
        return;
    }
}

static LONG panel_wnd_proc(HWND hwnd, UINT msg, UINT wp, LONG lp)
{
    if (msg == WM_CREATE) {
        g_hwnd = hwnd;
        create_all_controls();
        query_power_and_cache();
        query_wifi_status();
        query_usb_all();
        query_audio_status();
        populate_wifi_listbox();
        refresh_slot_combo();
        refresh_rem_dir();
        refresh_loc_dir();
        refresh_ec_dump(0xF450u);
        SetTimer(hwnd, TIMER_UI_TICK, 250u, 0);
        return 0;
    }
    if (msg == WM_LBUTTONDOWN) {
        INT mx = (INT)(int16_t)(lp & 0xffff);
        INT my = (INT)(int16_t)((lp >> 16) & 0xffff);
        /* Folder tabs hit-test (y = 8..31) */
        if (my >= 8 && my <= 31) {
            INT tx = 10;
            for (INT i = 0; i < TAB_COUNT; ++i) {
                if (mx >= tx && mx < tx + g_tab_widths[i]) {
                    switch_tab(i);
                    return 0;
                }
                tx += g_tab_widths[i] + 2;
            }
        }
        /* Clickable USB Bus Status Bar in Tab 2 (x = 18..494, y = 40..68) */
        if (g_cur_tab == TAB_USB && mx >= 18 && mx <= 494 && my >= 40 && my <= 68) {
            show_usb_tree_popup();
            return 0;
        }
        return 0;
    }
    if (msg == WM_TIMER && wp == TIMER_UI_TICK) {
        static DWORD s_tick = 0u;
        s_tick++;
        if (!g_pwr_ok && (s_tick & 3u) == 0u) {
            query_power_and_cache();
            if (g_pwr_ok) {
                refresh_ec_dump(0xF450u);
                if (g_cur_tab == TAB_PWR || g_cur_tab == TAB_ADV)
                    InvalidateRect(hwnd, 0, 0);
            }
        }
        if (g_hwo && g_wav_state == 1u) {
            YL_MMTIME mmt;
            yl_zero(&mmt, sizeof(mmt));
            mmt.wType = TIME_BYTES;
            if (waveOutGetPosition(g_hwo, &mmt, sizeof(mmt)) == 0u)
                g_wav_cur_bytes = mmt.u_cb;
            if ((s_tick & 1u) == 0u)
                query_audio_status();
            if ((g_whdr.dwFlags & WHDR_DONE) || g_wav_cur_bytes >= g_wav_data_len) {
                stop_wav_playback();
                query_audio_status();
                set_status_bar(u"WAV 波形文件播放完成。");
            }
            if (g_cur_tab == TAB_AUD) {
                RECT r = { 18, 120, 676, 174 };
                InvalidateRect(hwnd, &r, 0);
            }
        }
        return 0;
    }
    if (msg == WM_YL_WIFI_DONE) {
        query_wifi_status();
        if (wp == 1u) {
            populate_wifi_listbox();
            set_status_bar(lp ? u"信道扫描完成，点击列表项可自动填入 SSID。" : u"扫描失败，请确认无线网卡在线。");
        } else if (wp == 2u) {
            if (lp == 1)       set_status_bar(u"无线网络连接成功！");
            else if (lp == -2) set_status_bar(u"WEP 密钥格式错误（需 5/13 位字符或 10/26 位十六进制）。");
            else if (lp == -3) set_status_bar(u"WPA2 密码长度需为 8~63 个字符。");
            else               set_status_bar(u"连接超时或认证失败，请检查密码与信号强度。");
        }
        InvalidateRect(hwnd, 0, 0);
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        FillRect(hdc, &ps.rcPaint, g_br_face);
        RECT crc;
        GetClientRect(hwnd, &crc);
        HGDIOBJ oldf = SelectObject(hdc, g_font);

        draw_folder_tabs(hdc, 8, 31, 684, 276);
        if (g_cur_tab == TAB_PWR)       paint_tab_pwr(hdc);
        else if (g_cur_tab == TAB_WIFI) paint_tab_wifi(hdc);
        else if (g_cur_tab == TAB_USB)  paint_tab_usb(hdc);
        else if (g_cur_tab == TAB_AUD)  paint_tab_aud(hdc);
        else if (g_cur_tab == TAB_ADV)  paint_tab_adv(hdc);

        yl_draw_status_bar(hdc, crc.right, 314, g_status_txt, u"Loongson-2F MIPS", g_font);

        SelectObject(hdc, oldf);
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_COMMAND) {
        handle_command(hwnd, (WORD)(wp & 0xffffu), (WORD)((wp >> 16) & 0xffffu));
        return 0;
    }
    if (msg == WM_CTLCOLORBTN || msg == WM_CTLCOLORSTATIC) {
        HDC hdc = (HDC)(uintptr_t)wp;
        SetBkColor(hdc, YL_CLR_FACE);
        SetTextColor(hdc, YL_CLR_DKSHADOW);
        return (LONG)(uintptr_t)g_br_face;
    }
    if (msg == WM_CTLCOLOREDIT || msg == WM_CTLCOLORLISTBOX) {
        HDC hdc = (HDC)(uintptr_t)wp;
        SetBkColor(hdc, YL_CLR_WHITE);
        SetTextColor(hdc, YL_CLR_DKSHADOW);
        return (LONG)(uintptr_t)g_br_white;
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
    GetWindowsDirectoryW(g_win_dir, 256u);
    GetCurrentDirectoryW(256u, g_loc_dir);
    if (!g_loc_dir[0]) yl_wcpy(g_loc_dir, u"C:\\", 260u);
    yl_wcpy(g_status_txt, u"就绪 ― 8089B 控制中心运行正常", 200u);

    g_font      = CreateFontW(-12, 0, 0, 0, 400, 0u, 0u, 0u, 134u, 0u, 0u, 0u, 0u, u"宋体");
    g_font_bold = CreateFontW(-12, 0, 0, 0, 700, 0u, 0u, 0u, 134u, 0u, 0u, 0u, 0u, u"宋体");
    g_font_mono = CreateFontW(-12, 0, 0, 0, 400, 0u, 0u, 0u, 134u, 0u, 0u, 0u, 0x31u, u"宋体");
    g_br_face   = CreateSolidBrush(YL_CLR_FACE);
    g_br_white  = CreateSolidBrush(YL_CLR_WHITE);

    WNDCLASSW wc;
    yl_zero(&wc, sizeof(wc));
    wc.lpfnWndProc   = panel_wnd_proc;
    wc.hInstance     = g_inst;
    wc.hIcon         = LoadIconW(g_inst, (const WCHAR *)(uintptr_t)1u);
    wc.hCursor       = LoadCursorW(0, IDC_ARROW);
    wc.hbrBackground = g_br_face;
    wc.lpszClassName = u"YL8089_PANEL_CLS";
    RegisterClassW(&wc);

    WNDCLASSW twc;
    yl_zero(&twc, sizeof(twc));
    twc.lpfnWndProc   = usb_tree_wnd_proc;
    twc.hInstance     = g_inst;
    twc.hIcon         = wc.hIcon;
    twc.hCursor       = wc.hCursor;
    twc.hbrBackground = g_br_face;
    twc.lpszClassName = u"YL8089_USBTREE_CLS";
    RegisterClassW(&twc);

    INT sw = GetSystemMetrics(SM_CXSCREEN);
    INT sh = GetSystemMetrics(SM_CYSCREEN);
    INT ww = 708, wh = 370;
    HWND hw = CreateWindowExW(0u, u"YL8089_PANEL_CLS", u"8089B 控制中心",
                              WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN | WS_VISIBLE,
                              (sw - ww) / 2, (sh - wh) / 2, ww, wh, 0, 0, g_inst, 0);
    ShowWindow(hw, SW_SHOWNORMAL);
    UpdateWindow(hw);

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
            }
        } else if (m.message == WM_SYSKEYDOWN) {
            UINT k = m.wParam;
            if (g_tree_wnd) {
                if (k == 'F') { SendMessageW(g_tree_wnd, WM_COMMAND, ID_TREE_REFRESH, 0); continue; }
                if (k == 'C') { SendMessageW(g_tree_wnd, WM_CLOSE, 0, 0); continue; }
            } else {
                if (k >= '1' && k <= '5') { switch_tab((INT)(k - '1')); continue; }
                if (g_cur_tab == TAB_PWR) {
                    if (k == 'F') { handle_command(hw, ID_PWR_REFRESH, 0u); continue; }
                    if (k == 'D') { handle_command(hw, ID_PWR_BRT_DN, 0u); continue; }
                    if (k == 'U') { handle_command(hw, ID_PWR_BRT_UP, 0u); continue; }
                    if (k == 'P') { handle_command(hw, ID_PWR_OFF, 0u); continue; }
                    if (k == 'B') { handle_command(hw, ID_PWR_REBOOT, 0u); continue; }
                } else if (g_cur_tab == TAB_WIFI) {
                    if (k == 'S') { handle_command(hw, ID_WIFI_SCAN, 0u); continue; }
                    if (k == 'C') { handle_command(hw, ID_WIFI_CONN, 0u); continue; }
                    if (k == 'D') { handle_command(hw, ID_WIFI_DISC, 0u); continue; }
                    if (k == 'V') { handle_command(hw, ID_WIFI_SAVE, 0u); continue; }
                    if (k == 'F') { handle_command(hw, ID_WIFI_FORGET, 0u); continue; }
                } else if (g_cur_tab == TAB_USB) {
                    if (k == 'M') { handle_command(hw, ID_USB_MODE, 0u); continue; }
                    if (k == 'R') { handle_command(hw, ID_USB_RELOAD, 0u); continue; }
                    if (k == 'Y') { handle_command(hw, ID_USB_SYNC, 0u); continue; }
                    if (k == 'E') { handle_command(hw, ID_USB_EJECT, 0u); continue; }
                } else if (g_cur_tab == TAB_AUD) {
                    if (k == 'T') { handle_command(hw, ID_AUD_TONE, 0u); continue; }
                    if (k == 'P') { handle_command(hw, ID_AUD_PLAY, 0u); continue; }
                    if (k == 'U') { handle_command(hw, ID_AUD_PAUSE, 0u); continue; }
                    if (k == 'G') { handle_command(hw, ID_AUD_RESUME, 0u); continue; }
                    if (k == 'S') { handle_command(hw, ID_AUD_STOP, 0u); continue; }
                }
            }
        }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    ExitProcess((UINT)m.wParam);
}
