/*
 * ylime.c - Freestanding NT 4.0 MIPS Smart Pinyin IME (YLIME.EXE) — v1.1 UI & Full-Width Edition
 *
 * Strict freestanding C (-mips3 -mabi=32, no libgcc, no struct assignment,
 * no 64-bit/unaligned MIPS ops). Smart Pinyin + real Full/Half-Width + Tray & v1.1 UI.
 */
#include <stdint.h>
#include "ylime_shared.h"
#include "ylime_dict_generated.h"
#include "ylime_icons.h"

typedef uint32_t DWORD;
typedef uint16_t WORD;
typedef uint16_t WCHAR;
typedef uint8_t  BYTE;
typedef int32_t  BOOL;
typedef int32_t  LONG;
typedef uint32_t UINT;
typedef uint32_t WPARAM;
typedef int32_t  LPARAM;
typedef int32_t  LRESULT;
typedef void    *HANDLE;
typedef void    *HINSTANCE;
typedef void    *HMODULE;
typedef void    *HWND;
typedef void    *HDC;
typedef void    *HFONT;
typedef void    *HBRUSH;
typedef void    *HICON;
typedef void    *HCURSOR;
typedef void    *HMENU;
typedef void    *HGDIOBJ;

typedef struct { LONG x; LONG y; } POINT;
typedef struct { LONG left; LONG top; LONG right; LONG bottom; } RECT;
typedef struct { LONG cx; LONG cy; } SIZE;
typedef struct {
    HWND   hwnd;
    UINT   message;
    WPARAM wParam;
    LPARAM lParam;
    DWORD  time;
    POINT  pt;
} MSG;
typedef struct {
    HDC  hdc;
    BOOL fErase;
    RECT rcPaint;
    BOOL fRestore;
    BOOL fIncUpdate;
    BYTE rgbReserved[32];
} PAINTSTRUCT;
typedef struct {
    UINT         style;
    void        *lpfnWndProc;
    int          cbClsExtra;
    int          cbWndExtra;
    HINSTANCE    hInstance;
    HICON        hIcon;
    HCURSOR      hCursor;
    HBRUSH       hbrBackground;
    const WCHAR *lpszMenuName;
    const WCHAR *lpszClassName;
} WNDCLASSW;

/* NT 4.0 SHELL32 NOTIFYICONDATAW (v1 = 152 bytes) */
typedef struct {
    DWORD cbSize;
    HWND  hWnd;
    UINT  uID;
    UINT  uFlags;
    UINT  uCallbackMessage;
    HICON hIcon;
    WCHAR szTip[64];
} NOTIFYICONDATAW;

#define NIM_ADD              0x00000000u
#define NIM_MODIFY           0x00000001u
#define NIM_DELETE           0x00000002u
#define NIF_MESSAGE          0x00000001u
#define NIF_ICON             0x00000002u
#define NIF_TIP              0x00000004u

#define INVALID_HANDLE_VALUE ((HANDLE)(uintptr_t)0xFFFFFFFFu)
#define PAGE_READWRITE       0x04u
#define FILE_MAP_ALL_ACCESS  0x000F001Fu
#define ERROR_ALREADY_EXISTS 183u
#define GENERIC_READ         0x80000000u
#define GENERIC_WRITE        0x40000000u
#define FILE_SHARE_READ      0x00000001u
#define OPEN_EXISTING        3u
#define CREATE_ALWAYS        2u
#define FILE_ATTRIBUTE_NORMAL 0x80u

#define WS_POPUP             0x80000000u
#define WS_VISIBLE           0x10000000u
#define WS_EX_TOPMOST        0x00000008u
#define WS_EX_TOOLWINDOW     0x00000080u
#define SW_HIDE              0
#define SW_SHOWNOACTIVATE    4
#define SWP_NOSIZE           0x0001u
#define SWP_NOMOVE           0x0002u
#define SWP_NOZORDER         0x0004u
#define SWP_NOACTIVATE       0x0010u
#define SWP_SHOWWINDOW       0x0040u
#define SWP_HIDEWINDOW       0x0080u
#define HWND_TOPMOST         ((HWND)(uintptr_t)0xFFFFFFFFu)
#define GWL_EXSTYLE          (-20)
#define GW_HWNDNEXT          2u

#define WM_DESTROY           0x0002u
#define WM_PAINT             0x000Fu
#define WM_CLOSE             0x0010u
#define WM_ERASEBKGND        0x0014u
#define WM_MOUSEACTIVATE     0x0021u
#define WM_COMMAND           0x0111u
#define WM_TIMER             0x0113u
#define WM_MOUSEMOVE         0x0200u
#define WM_LBUTTONDOWN       0x0201u
#define WM_LBUTTONUP         0x0202u
#define WM_LBUTTONDBLCLK     0x0203u
#define WM_RBUTTONDOWN       0x0204u
#define WM_RBUTTONUP         0x0205u
#define MA_NOACTIVATE        3

#define COLOR_3DFACE         15
#define TRANSPARENT          1
#define DT_LEFT              0x0000u
#define DT_CENTER            0x0001u
#define DT_VCENTER           0x0004u
#define DT_SINGLELINE        0x0020u
#define DT_NOPREFIX          0x0800u
#define SM_CXSCREEN          0
#define SM_CYSCREEN          1
#define SPI_GETWORKAREA      0x0030u
#define DI_NORMAL            0x0003u

#define CLR_BLACK            0x00000000u
#define CLR_WHITE            0x00FFFFFFu
#define CLR_FACE             0x00C0C0C0u
#define CLR_SHADOW           0x00808080u
#define CLR_DOWN_FILL        0x00E0E0E0u
#define CLR_NAVY             0x00800000u /* #000080 in Win32 0x00BBGGRR */
#define CLR_WARN_RED         0x000000A0u /* #A00000 in Win32 0x00BBGGRR */

#define BAR_W                144
#define BAR_H                26
#define CAND_H               48
#define MENU_W               182
#define MENU_H               71

/* Imports resolved via ylime.json */
extern HMODULE GetModuleHandleW(const WCHAR *lpModuleName);
extern HMODULE LoadLibraryW(const WCHAR *lpLibFileName);
extern void   *GetProcAddress(HMODULE hModule, const char *lpProcName);
extern HANDLE  CreateMutexW(void *lpAttr, BOOL bInitialOwner, const WCHAR *lpName);
extern DWORD   GetLastError(void);
extern HANDLE  CreateFileMappingW(HANDLE hFile, void *lpAttr, DWORD flProtect, DWORD dwMaxHigh, DWORD dwMaxLow, const WCHAR *lpName);
extern void   *MapViewOfFile(HANDLE hMap, DWORD dwAccess, DWORD dwOffHigh, DWORD dwOffLow, DWORD dwBytes);
extern BOOL    UnmapViewOfFile(const void *lpBase);
extern BOOL    CloseHandle(HANDLE hObj);
extern UINT    GetWindowsDirectoryW(WCHAR *lpBuf, UINT uSize);
extern HANDLE  CreateFileW(const WCHAR *lpFileName, DWORD dwAccess, DWORD dwShare, void *lpSec, DWORD dwDisp, DWORD dwFlags, HANDLE hTmpl);
extern BOOL    ReadFile(HANDLE hFile, void *lpBuf, DWORD nBytes, DWORD *lpRead, void *lpOv);
extern BOOL    WriteFile(HANDLE hFile, const void *lpBuf, DWORD nBytes, DWORD *lpWritten, void *lpOv);
extern DWORD   GetCurrentThreadId(void);
extern void    ExitProcess(UINT uExitCode);

extern WORD    RegisterClassW(const WNDCLASSW *lpWndClass);
extern UINT    RegisterWindowMessageW(const WCHAR *lpString);
extern HWND    CreateWindowExW(DWORD dwExStyle, const WCHAR *lpClassName, const WCHAR *lpWindowName,
                               DWORD dwStyle, int X, int Y, int nWidth, int nHeight,
                               HWND hWndParent, HMENU hMenu, HINSTANCE hInstance, void *lpParam);
extern BOOL    ShowWindow(HWND hWnd, int nCmdShow);
extern BOOL    SetWindowPos(HWND hWnd, HWND hWndInsertAfter, int X, int Y, int cx, int cy, UINT uFlags);
extern BOOL    InvalidateRect(HWND hWnd, const RECT *lpRect, BOOL bErase);
extern BOOL    GetClientRect(HWND hWnd, RECT *lpRect);
extern BOOL    GetWindowRect(HWND hWnd, RECT *lpRect);
extern BOOL    GetCursorPos(POINT *lpPoint);
extern int16_t GetAsyncKeyState(int vKey);
extern HDC     GetDC(HWND hWnd);
extern int     ReleaseDC(HWND hWnd, HDC hDC);
extern HWND    SetCapture(HWND hWnd);
extern BOOL    ReleaseCapture(void);
extern BOOL    AttachThreadInput(DWORD idAttach, DWORD idAttachTo, BOOL fAttach);
extern HWND    GetFocus(void);
extern HWND    GetForegroundWindow(void);
extern BOOL    SetForegroundWindow(HWND hWnd);
extern DWORD   GetWindowThreadProcessId(HWND hWnd, DWORD *lpdwProcessId);
extern HWND    GetTopWindow(HWND hWnd);
extern HWND    GetWindow(HWND hWnd, UINT uCmd);
extern LONG    GetWindowLongW(HWND hWnd, int nIndex);
extern int     GetClassNameW(HWND hWnd, WCHAR *lpClassName, int nMaxCount);
extern BOOL    IsWindow(HWND hWnd);
extern BOOL    IsWindowVisible(HWND hWnd);
extern BOOL    IsIconic(HWND hWnd);
extern LRESULT SendMessageTimeoutW(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam, UINT fuFlags, UINT uTimeout, DWORD *lpdwResult);
extern int     GetSystemMetrics(int nIndex);
extern BOOL    SystemParametersInfoW(UINT uiAction, UINT uiParam, void *pvParam, UINT fWinIni);
extern HDC     BeginPaint(HWND hWnd, PAINTSTRUCT *lpPaint);
extern BOOL    EndPaint(HWND hWnd, const PAINTSTRUCT *lpPaint);
extern int     FillRect(HDC hDC, const RECT *lprc, HBRUSH hbr);
extern int     DrawTextW(HDC hdc, const WCHAR *lpchText, int cchText, RECT *lprc, UINT format);
extern HICON   CreateIconFromResourceEx(BYTE *presbits, DWORD dwResSize, BOOL fIcon, DWORD dwVer,
                                        int cxDesired, int cyDesired, UINT Flags);
extern BOOL    DestroyIcon(HICON hIcon);
extern BOOL    DrawIconEx(HDC hdc, int xLeft, int yTop, HICON hIcon, int cxWidth, int cyWidth,
                          UINT istepIfAniCur, HBRUSH hbrFlickerFreeDraw, UINT diFlags);
extern HBRUSH  GetSysColorBrush(int nIndex);
extern HCURSOR LoadCursorW(HINSTANCE hInst, const WCHAR *lpCursorName);
extern LRESULT DefWindowProcW(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
extern BOOL    GetMessageW(MSG *lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax);
extern BOOL    TranslateMessage(const MSG *lpMsg);
extern LRESULT DispatchMessageW(const MSG *lpMsg);
extern void    PostQuitMessage(int nExitCode);
extern BOOL    DestroyWindow(HWND hWnd);
extern UINT    SetTimer(HWND hWnd, UINT nIDEvent, UINT uElapse, void *lpTimerFunc);
extern BOOL    KillTimer(HWND hWnd, UINT uIDEvent);

extern HFONT   CreateFontW(int cHeight, int cWidth, int cEsc, int cOri, int cWeight, DWORD bItalic,
                           DWORD bUnder, DWORD bStrike, DWORD iCharSet, DWORD iOutPrec, DWORD iClipPrec,
                           DWORD iQual, DWORD iPitch, const WCHAR *pszFaceName);
extern HGDIOBJ SelectObject(HDC hdc, HGDIOBJ h);
extern BOOL    DeleteObject(HGDIOBJ ho);
extern int     SetBkMode(HDC hdc, int mode);
extern DWORD   SetTextColor(HDC hdc, DWORD color);
extern HBRUSH  CreateSolidBrush(DWORD color);
extern BOOL    GetTextExtentPoint32W(HDC hdc, const WCHAR *lpString, int c, SIZE *lpSize);

extern BOOL    Shell_NotifyIconW(DWORD dwMessage, NOTIFYICONDATAW *lpData);

/* Hook DLL function pointers */
typedef BOOL  (*PFN_YlImeInstallHook)(HWND);
typedef void  (*PFN_YlImeRemoveHook)(void);
typedef DWORD (*PFN_YlImeCommitWide)(HWND, const WCHAR *, DWORD);

static PFN_YlImeInstallHook g_pInstallHook = (PFN_YlImeInstallHook)0;
static PFN_YlImeRemoveHook  g_pRemoveHook  = (PFN_YlImeRemoveHook)0;
static PFN_YlImeCommitWide  g_pCommitWide  = (PFN_YlImeCommitWide)0;

static HINSTANCE g_hinst     = (HINSTANCE)0;
static HWND      g_hwnd_bar  = (HWND)0;
static HWND      g_hwnd_cand = (HWND)0;
static HWND      g_hwnd_menu = (HWND)0;

/* v1.1 Fonts & Brushes */
static HFONT     g_font_cn12  = (HFONT)0; /* 12px SimSun (status bar & menu Chinese labels) */
static HFONT     g_font_han16 = (HFONT)0; /* 16px SimSun (candidate words) */
static HFONT     g_font_ui12  = (HFONT)0; /* 11px MS Sans Serif (numbers, page X/Y, Ctrl+Space) */
static HFONT     g_font_py    = (HFONT)0; /* 13px Arial/Sans (top-row Pinyin letters) */

static HBRUSH    g_br_face    = (HBRUSH)0;
static HBRUSH    g_br_white   = (HBRUSH)0;
static HBRUSH    g_br_shadow  = (HBRUSH)0;
static HBRUSH    g_br_black   = (HBRUSH)0;
static HBRUSH    g_br_down    = (HBRUSH)0;
static HBRUSH    g_br_navy    = (HBRUSH)0;

static HICON     g_ico_chip   = (HICON)0;
static HICON     g_ico_cn     = (HICON)0;
static HICON     g_ico_en     = (HICON)0;

static HANDLE    g_hmap       = (HANDLE)0;
static YlImeShm *g_shm        = (YlImeShm *)0;

/* Tray & shared popup menu state */
static UINT      g_msg_taskbar_created = 0u;
static int       g_tray_added = 0;
static int       g_bar_hidden = 0;
static int       g_menu_open  = 0;
static int       g_menu_x     = 0;
static int       g_menu_y     = 0;
static int       g_menu_hover = -1;
static int       g_menu_btn_latched = 0;

/* Drag & button state for floating status bar */
static int   g_dragging     = 0;
static int   g_drag_dx      = 0;
static int   g_drag_dy      = 0;
static int   g_bar_btn_down = 0;

/* Smart Pinyin composition & focus-bound candidate state */
#define MAX_PY_LEN   24u
#define MAX_CANDS    128u
#define PAGE_SIZE    5u

typedef struct {
    WCHAR text[12];
    WORD  len;
} YlCand;

static DWORD  g_ime_tid        = 0u;
static DWORD  g_last_ext_fg    = 0u;
static char   g_py[MAX_PY_LEN + 2u];
static DWORD  g_py_len         = 0u;
static DWORD  g_comp_top_hwnd  = 0u; /* ZH-R7: originating top-level foreground HWND */
static DWORD  g_comp_hwnd      = 0u; /* ZH-R7: originating focused child/editor HWND */
static DWORD  g_comp_tid       = 0u; /* ZH-R7: originating UI thread ID */
static int    g_focus_timer_on = 0;
static int    g_cand_pressed   = 0;
static int    g_cand_down_act  = 0;
static YlCand g_cands[MAX_CANDS];
static DWORD  g_cand_cnt = 0u;
static DWORD  g_page     = 0u;

static int    g_cand_w          = 160;
static int    g_cand_py_w       = 0;
static DWORD  g_cand_pages      = 0u;
static DWORD  g_cand_page_cnt   = 0u;
static int    g_cand_hit_x0[PAGE_SIZE];
static int    g_cand_hit_x1[PAGE_SIZE];
static int    g_cand_num_w[PAGE_SIZE];

static int    g_quote_dbl_open = 0;
static int    g_quote_sgl_open = 0;
static int    g_usr_dirty = 0;    /* ZH-R4: defer disk flush out of synchronous hook path */
static int    g_partial_warn = 0; /* ZH-R7: surface visible bar feedback on partial commit */

/* User frequency memory (persisted to %SystemRoot%\ylime_usr.dat) */
#define MAX_USR_ITEMS 64u
typedef struct {
    char  py[16];
    WCHAR text[8];
    WORD  len;
    WORD  freq;
} YlUsrEntry;

static YlUsrEntry g_usr[MAX_USR_ITEMS];
static DWORD      g_usr_cnt = 0u;

static void yl_zero(void *p, DWORD n)
{
    BYTE *b = (BYTE *)p;
    for (DWORD i = 0u; i < n; ++i) b[i] = 0u;
}

static void yl_wcpy_lit(WCHAR *dst, const WCHAR *src, DWORD cap)
{
    if (!dst || cap == 0u) return;
    DWORD i = 0u;
    while (src && src[i] && i + 1u < cap) {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = 0u;
}

static int yl_streq(const char *a, const char *b)
{
    while (*a && *b) {
        if (*a != *b) return 0;
        a++; b++;
    }
    return (*a == 0 && *b == 0) ? 1 : 0;
}

static int yl_strprefix(const char *s, const char *pre)
{
    while (*pre) {
        if (*s != *pre) return 0;
        s++; pre++;
    }
    return 1;
}

static void yl_get_work_area(RECT *out)
{
    out->left = 0;
    out->top = 0;
    out->right = GetSystemMetrics(SM_CXSCREEN);
    out->bottom = GetSystemMetrics(SM_CYSCREEN);
    RECT wa;
    yl_zero(&wa, (DWORD)sizeof(wa));
    if (SystemParametersInfoW(SPI_GETWORKAREA, 0u, &wa, 0u) &&
        wa.right > wa.left + 200 && wa.bottom > wa.top + 120) {
        out->left   = wa.left;
        out->top    = wa.top;
        out->right  = wa.right;
        out->bottom = wa.bottom;
    }
}

/* ============================================================================
 * Pixel-Exact NT 4.0 Classic 3D Drawing Primitives (matches ylime-v1.html)
 * ============================================================================ */
static void yl_rect_fill(HDC hdc, int x, int y, int w, int h, HBRUSH hbr)
{
    if (w <= 0 || h <= 0 || !hbr) return;
    RECT r;
    r.left = x;
    r.top = y;
    r.right = x + w;
    r.bottom = y + h;
    FillRect(hdc, &r, hbr);
}

static void yl_frame(HDC hdc, int x, int y, int w, int h, HBRUSH lt, HBRUSH rb)
{
    if (w <= 0 || h <= 0) return;
    if (w > 1) yl_rect_fill(hdc, x, y, w - 1, 1, lt);
    if (h > 1) yl_rect_fill(hdc, x, y, 1, h - 1, lt);
    yl_rect_fill(hdc, x + w - 1, y, 1, h, rb);
    yl_rect_fill(hdc, x, y + h - 1, w, 1, rb);
}

static void yl_button(HDC hdc, int x, int y, int w, int h, int down)
{
    yl_rect_fill(hdc, x, y, w, h, g_br_face);
    yl_frame(hdc, x, y, w, h, down ? g_br_shadow : g_br_white, down ? g_br_white : g_br_black);
    if (w > 2 && h > 2) {
        yl_frame(hdc, x + 1, y + 1, w - 2, h - 2, down ? g_br_black : g_br_face, down ? g_br_face : g_br_shadow);
    }
    if (down && w > 4 && h > 4) {
        yl_rect_fill(hdc, x + 2, y + 2, w - 4, h - 4, g_br_down);
    }
}

static void yl_draw_text_at(HDC hdc, HFONT hf, const WCHAR *s, int len, int x, int y, int w, int h,
                            DWORD color, UINT align)
{
    HGDIOBJ old = SelectObject(hdc, hf);
    SetTextColor(hdc, color);
    RECT r;
    r.left = x;
    r.top = y;
    r.right = x + w;
    r.bottom = y + h;
    DrawTextW(hdc, s, len, &r, align | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(hdc, old);
}

static int yl_measure_w(HDC hdc, HFONT hf, const WCHAR *s, int len)
{
    if (len <= 0 || !s) return 0;
    HGDIOBJ old = SelectObject(hdc, hf);
    SIZE sz;
    sz.cx = 0;
    sz.cy = 0;
    BOOL ok = GetTextExtentPoint32W(hdc, s, len, &sz);
    SelectObject(hdc, old);
    return ok ? (int)sz.cx : (len * 8);
}

static int yl_fmt_u32_w(DWORD v, WCHAR *out)
{
    char rev[12];
    int rl = 0;
    if (v == 0u) {
        out[0] = '0';
        out[1] = 0u;
        return 1;
    }
    while (v > 0u && rl < 11) {
        rev[rl++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    int n = 0;
    while (rl > 0) out[n++] = (WCHAR)(BYTE)rev[--rl];
    out[n] = 0u;
    return n;
}

/* ============================================================================
 * Dictionary & User Frequency Engine
 * ============================================================================ */
static int yl_cand_exists(const WCHAR *txt, WORD len)
{
    for (DWORD i = 0u; i < g_cand_cnt; ++i) {
        if (g_cands[i].len == len) {
            int same = 1;
            for (WORD k = 0u; k < len; ++k) {
                if (g_cands[i].text[k] != txt[k]) { same = 0; break; }
            }
            if (same) return 1;
        }
    }
    return 0;
}

static void yl_cand_add(const WCHAR *txt, WORD len)
{
    if (g_cand_cnt >= MAX_CANDS || len == 0u || len > 11u) return;
    if (yl_cand_exists(txt, len)) return;
    YlCand *c = &g_cands[g_cand_cnt++];
    for (WORD k = 0u; k < len; ++k) c->text[k] = txt[k];
    c->text[len] = 0u;
    c->len = len;
}

static void yl_usr_path(WCHAR out[260])
{
    UINT n = GetWindowsDirectoryW(out, 240u);
    if (n == 0u || n > 240u) {
        yl_wcpy_lit(out, u"C:\\WINNT\\ylime_usr.dat", 260u);
        return;
    }
    if (out[n - 1u] != '\\') out[n++] = '\\';
    static const WCHAR k_suf[] = u"ylime_usr.dat";
    DWORD i = 0u;
    while (k_suf[i] && n < 259u) out[n++] = k_suf[i++];
    out[n] = 0u;
}

static void yl_usr_load(void)
{
    WCHAR path[260];
    yl_usr_path(path);
    HANDLE hf = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, (void *)0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, (HANDLE)0);
    if (hf == INVALID_HANDLE_VALUE) return;
    DWORD rd = 0u;
    if (ReadFile(hf, &g_usr_cnt, 4u, &rd, (void *)0) && rd == 4u && g_usr_cnt <= MAX_USR_ITEMS) {
        if (g_usr_cnt > 0u) {
            DWORD bytes = g_usr_cnt * (DWORD)sizeof(YlUsrEntry);
            if (!ReadFile(hf, g_usr, bytes, &rd, (void *)0) || rd != bytes) g_usr_cnt = 0u;
        }
    } else {
        g_usr_cnt = 0u;
    }
    CloseHandle(hf);
}

static void yl_usr_save(void)
{
    WCHAR path[260];
    yl_usr_path(path);
    HANDLE hf = CreateFileW(path, GENERIC_WRITE, 0u, (void *)0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, (HANDLE)0);
    if (hf == INVALID_HANDLE_VALUE) return;
    DWORD wr = 0u;
    WriteFile(hf, &g_usr_cnt, 4u, &wr, (void *)0);
    if (g_usr_cnt > 0u) {
        WriteFile(hf, g_usr, g_usr_cnt * (DWORD)sizeof(YlUsrEntry), &wr, (void *)0);
    }
    CloseHandle(hf);
}

static void yl_usr_record(const char *py, const WCHAR *txt, WORD len)
{
    if (len == 0u || len > 7u) return;
    DWORD py_l = 0u;
    while (py[py_l]) py_l++;
    if (py_l == 0u || py_l > 15u) return;

    for (DWORD i = 0u; i < g_usr_cnt; ++i) {
        if (g_usr[i].len == len && yl_streq(g_usr[i].py, py)) {
            int same = 1;
            for (WORD k = 0u; k < len; ++k) {
                if (g_usr[i].text[k] != txt[k]) { same = 0; break; }
            }
            if (same) {
                if (g_usr[i].freq < 60000u) g_usr[i].freq++;
                while (i > 0u && g_usr[i].freq >= g_usr[i - 1u].freq) {
                    YlUsrEntry tmp;
                    BYTE *d = (BYTE *)&tmp, *s = (BYTE *)&g_usr[i - 1u];
                    for (DWORD b = 0u; b < sizeof(YlUsrEntry); ++b) d[b] = s[b];
                    d = (BYTE *)&g_usr[i - 1u]; s = (BYTE *)&g_usr[i];
                    for (DWORD b = 0u; b < sizeof(YlUsrEntry); ++b) d[b] = s[b];
                    d = (BYTE *)&g_usr[i]; s = (BYTE *)&tmp;
                    for (DWORD b = 0u; b < sizeof(YlUsrEntry); ++b) d[b] = s[b];
                    i--;
                }
                g_usr_dirty = 1;
                return;
            }
        }
    }

    DWORD slot = g_usr_cnt;
    if (slot < MAX_USR_ITEMS) {
        g_usr_cnt++;
    } else {
        slot = MAX_USR_ITEMS - 1u;
    }
    yl_zero(&g_usr[slot], (DWORD)sizeof(YlUsrEntry));
    for (DWORD k = 0u; k <= py_l; ++k) g_usr[slot].py[k] = py[k];
    for (WORD k = 0u; k < len; ++k) g_usr[slot].text[k] = txt[k];
    g_usr[slot].len = len;
    g_usr[slot].freq = 1u;
    g_usr_dirty = 1;
}

static void yl_ime_query(void)
{
    g_cand_cnt = 0u;
    g_page = 0u;
    if (g_py_len == 0u) return;

    /* 1. User frequency memory */
    for (DWORD i = 0u; i < g_usr_cnt; ++i) {
        if (yl_streq(g_usr[i].py, g_py)) {
            yl_cand_add(g_usr[i].text, g_usr[i].len);
        }
    }

    /* 2. Exact full-Pinyin multi-character phrases */
    for (DWORD i = 0u; i < YLIME_PHRASE_COUNT && g_cand_cnt < MAX_CANDS; ++i) {
        if (yl_streq(g_ylime_phrases[i].py, g_py)) {
            yl_cand_add(&g_ylime_phrase_pool[g_ylime_phrases[i].off], g_ylime_phrases[i].len);
        }
    }

    /* 3. Exact Jianpin (initial letters, e.g. "nh" -> "你好", "zg" -> "中国") */
    if (g_py_len >= 2u) {
        for (DWORD i = 0u; i < YLIME_PHRASE_COUNT && g_cand_cnt < MAX_CANDS; ++i) {
            if (yl_streq(g_ylime_phrases[i].jp, g_py)) {
                yl_cand_add(&g_ylime_phrase_pool[g_ylime_phrases[i].off], g_ylime_phrases[i].len);
            }
        }
    }

    /* 4. Exact single-character syllable match (binary search) */
    int lo = 0, hi = (int)YLIME_SYL_COUNT - 1;
    while (lo <= hi) {
        int mid = (lo + hi) >> 1;
        const char *sp = g_ylime_syls[mid].py;
        int cmp = 0;
        for (DWORD k = 0u; ; ++k) {
            if (g_py[k] != sp[k]) { cmp = (int)(BYTE)g_py[k] - (int)(BYTE)sp[k]; break; }
            if (g_py[k] == 0) break;
        }
        if (cmp == 0) {
            DWORD off = g_ylime_syls[mid].off;
            DWORD cnt = g_ylime_syls[mid].count;
            for (DWORD j = 0u; j < cnt && g_cand_cnt < MAX_CANDS; ++j) {
                WCHAR ch = g_ylime_char_pool[off + j];
                yl_cand_add(&ch, 1u);
            }
            break;
        } else if (cmp < 0) {
            hi = mid - 1;
        } else {
            lo = mid + 1;
        }
    }

    /* 5. Prefix phrase match (e.g. "zhongg" -> "中国") */
    if (g_py_len >= 2u && g_cand_cnt < 25u) {
        for (DWORD i = 0u; i < YLIME_PHRASE_COUNT && g_cand_cnt < 25u; ++i) {
            if (yl_strprefix(g_ylime_phrases[i].py, g_py)) {
                yl_cand_add(&g_ylime_phrase_pool[g_ylime_phrases[i].off], g_ylime_phrases[i].len);
            }
        }
    }

    /* 6. Prefix single-character syllable fallback (e.g. "zh" -> "中/这/知...") */
    if (g_cand_cnt < 15u) {
        for (DWORD i = 0u; i < YLIME_SYL_COUNT && g_cand_cnt < 25u; ++i) {
            if (yl_strprefix(g_ylime_syls[i].py, g_py)) {
                DWORD off = g_ylime_syls[i].off;
                DWORD take = (g_ylime_syls[i].count < 3u) ? g_ylime_syls[i].count : 3u;
                for (DWORD j = 0u; j < take && g_cand_cnt < 25u; ++j) {
                    WCHAR ch = g_ylime_char_pool[off + j];
                    yl_cand_add(&ch, 1u);
                }
            }
        }
    }
}

/* ============================================================================
 * Tray Icon, Popup Menu & Candidate Window Layout Synchronization
 * ============================================================================ */
static void yl_tray_sync(int remove_icon)
{
    if (!g_hwnd_bar) return;
    NOTIFYICONDATAW nid;
    yl_zero(&nid, (DWORD)sizeof(nid));
    nid.cbSize = (DWORD)sizeof(nid);
    nid.hWnd   = g_hwnd_bar;
    nid.uID    = 1u;

    if (remove_icon) {
        if (g_tray_added) {
            Shell_NotifyIconW(NIM_DELETE, &nid);
            g_tray_added = 0;
        }
        return;
    }

    int is_cn = (g_shm && (g_shm->flags & YLIME_FLAG_OPEN)) ? 1 : 0;
    nid.uFlags           = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_YLIME_TRAY;
    nid.hIcon            = is_cn ? g_ico_cn : g_ico_en;
    yl_wcpy_lit(nid.szTip, is_cn ? u"智能拼音 · 中文" : u"智能拼音 · 英文", 64u);

    if (g_tray_added) {
        if (!Shell_NotifyIconW(NIM_MODIFY, &nid)) {
            g_tray_added = Shell_NotifyIconW(NIM_ADD, &nid) ? 1 : 0;
        }
    } else {
        g_tray_added = Shell_NotifyIconW(NIM_ADD, &nid) ? 1 : 0;
    }
}

static void yl_hide_noactivate(HWND hw)
{
    if (!hw) return;
    SetWindowPos(hw, (HWND)0, 0, 0, 0, 0,
                 SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_HIDEWINDOW);
}

static int yl_is_own_hwnd(HWND hw)
{
    if (!hw) return 0;
    if (hw == g_hwnd_bar || hw == g_hwnd_cand || hw == g_hwnd_menu) return 1;
    if (g_ime_tid != 0u && GetWindowThreadProcessId(hw, (DWORD *)0) == g_ime_tid) return 1;
    return 0;
}

static int yl_is_shell_tray_hwnd(HWND hw)
{
    if (!hw) return 0;
    WCHAR cls[32];
    cls[0] = 0u;
    int n = GetClassNameW(hw, cls, 30);
    if (n <= 0) return 0;
    static const WCHAR k_tray[] = u"Shell_TrayWnd";
    for (int i = 0; ; ++i) {
        if (cls[i] != k_tray[i]) return 0;
        if (k_tray[i] == 0u) return 1;
    }
}

static HWND yl_find_top_normal_window(void)
{
    HWND hw = GetTopWindow((HWND)0);
    while (hw) {
        if (!yl_is_own_hwnd(hw) && IsWindowVisible(hw) && !IsIconic(hw) && !yl_is_shell_tray_hwnd(hw)) {
            LONG ex = GetWindowLongW(hw, GWL_EXSTYLE);
            if ((ex & WS_EX_TOPMOST) == 0) {
                RECT rc;
                rc.left = 0; rc.top = 0; rc.right = 0; rc.bottom = 0;
                if (GetWindowRect(hw, &rc) && rc.right > rc.left && rc.bottom > rc.top) {
                    return hw;
                }
            }
        }
        hw = GetWindow(hw, GW_HWNDNEXT);
    }
    return (HWND)0;
}

static void yl_restore_foreground_after_ui_click(HWND preferred)
{
    HWND fg = GetForegroundWindow();
    if (fg && !yl_is_own_hwnd(fg)) {
        if (!yl_is_shell_tray_hwnd(fg)) g_last_ext_fg = (DWORD)(uintptr_t)fg;
        return;
    }
    HWND tgt = preferred;
    if (!tgt || yl_is_own_hwnd(tgt) || !IsWindow(tgt) || !IsWindowVisible(tgt) || IsIconic(tgt)) {
        if (g_shm && g_shm->observed_fg_hwnd != 0u) {
            HWND obs = (HWND)(uintptr_t)g_shm->observed_fg_hwnd;
            if (!yl_is_own_hwnd(obs) && !yl_is_shell_tray_hwnd(obs) &&
                 IsWindow(obs) && IsWindowVisible(obs) && !IsIconic(obs)) {
                tgt = obs;
            }
        }
    }
    if (!tgt || yl_is_own_hwnd(tgt) || !IsWindow(tgt) || !IsWindowVisible(tgt) || IsIconic(tgt)) {
        if (g_last_ext_fg != 0u) {
            HWND lfg = (HWND)(uintptr_t)g_last_ext_fg;
            if (!yl_is_own_hwnd(lfg) && !yl_is_shell_tray_hwnd(lfg) &&
                IsWindow(lfg) && IsWindowVisible(lfg) && !IsIconic(lfg)) {
                tgt = lfg;
            }
        }
    }
    if (!tgt || yl_is_own_hwnd(tgt) || !IsWindow(tgt) || !IsWindowVisible(tgt) || IsIconic(tgt)) {
        tgt = yl_find_top_normal_window();
    }
    if (tgt && !yl_is_own_hwnd(tgt) && IsWindow(tgt) && IsWindowVisible(tgt) && !IsIconic(tgt)) {
        SetForegroundWindow(tgt);
    }
}

static void yl_cancel_comp(void);

static void yl_menu_close(void)
{
    if (!g_menu_open) return;
    g_menu_open = 0;
    g_menu_hover = -1;
    if (g_hwnd_menu) {
        KillTimer(g_hwnd_menu, 1u);
        yl_hide_noactivate(g_hwnd_menu);
    }
}

static void yl_menu_open_at(int from_tray)
{
    if (!g_hwnd_menu) return;
    if (g_py_len > 0u) yl_cancel_comp();
    RECT wa;
    yl_get_work_area(&wa);
    int sx = GetSystemMetrics(SM_CXSCREEN);
    int sy = GetSystemMetrics(SM_CYSCREEN);

    int mx = 0, my = 0;
    if (from_tray) {
        POINT pt;
        pt.x = wa.right - 60;
        pt.y = wa.bottom;
        GetCursorPos(&pt);
        mx = pt.x - 16;
        if (mx < sx - MENU_W - 96) mx = pt.x;
        if (mx > sx - MENU_W - 6) mx = sx - MENU_W - 6;
        if (mx < 4) mx = 4;
        my = wa.bottom - MENU_H - 2;
        if (my < 4) my = pt.y - MENU_H - 2;
    } else {
        RECT brc;
        yl_zero(&brc, (DWORD)sizeof(brc));
        GetWindowRect(g_hwnd_bar, &brc);
        mx = brc.left;
        if (mx > sx - MENU_W - 2) mx = sx - MENU_W - 2;
        if (mx < 2) mx = 2;
        my = (brc.top >= MENU_H + 3) ? (brc.top - MENU_H - 1) : brc.bottom;
        if (my + MENU_H > sy - 2) my = sy - MENU_H - 2;
    }

    g_menu_x = mx;
    g_menu_y = my;
    g_menu_hover = -1;
    g_menu_open = 1;
    g_menu_btn_latched = (((GetAsyncKeyState(0x01) | GetAsyncKeyState(0x02)) & (int16_t)0x8000) != 0) ? 1 : 0;
    SetWindowPos(g_hwnd_menu, HWND_TOPMOST, mx, my, MENU_W, MENU_H, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(g_hwnd_menu, (const RECT *)0, 0);
    SetTimer(g_hwnd_menu, 1u, 40u, (void *)0);
}

static void yl_compute_cand_layout(void)
{
    g_cand_pages = (g_cand_cnt + PAGE_SIZE - 1u) / PAGE_SIZE;
    DWORD base = g_page * PAGE_SIZE;
    DWORD cnt = 0u;
    if (base < g_cand_cnt) {
        cnt = g_cand_cnt - base;
        if (cnt > PAGE_SIZE) cnt = PAGE_SIZE;
    }
    g_cand_page_cnt = cnt;

    HDC hdc = GetDC((HWND)0);
    WCHAR py_w[MAX_PY_LEN + 2u];
    for (DWORD i = 0u; i < g_py_len; ++i) py_w[i] = (WCHAR)(BYTE)g_py[i];
    py_w[g_py_len] = 0u;
    g_cand_py_w = hdc ? yl_measure_w(hdc, g_font_py, py_w, (int)g_py_len) : ((int)g_py_len * 7);

    int x = 6;
    for (DWORD i = 0u; i < cnt; ++i) {
        WCHAR num_s[4];
        num_s[0] = (WCHAR)('1' + i);
        num_s[1] = '.';
        num_s[2] = 0u;
        int nw = hdc ? yl_measure_w(hdc, g_font_ui12, num_s, 2) : 12;
        const YlCand *c = &g_cands[base + i];
        int hw = hdc ? yl_measure_w(hdc, g_font_han16, c->text, (int)c->len) : ((int)c->len * 16);
        int sz = nw + hw + 16;
        g_cand_num_w[i]  = nw;
        g_cand_hit_x0[i] = x;
        g_cand_hit_x1[i] = x + sz - 2;
        x += sz;
    }
    if (hdc) ReleaseDC((HWND)0, hdc);

    int w = 118;
    int row_w = x + 6;
    if (row_w > w) w = row_w;
    int top_w = g_cand_py_w + ((g_cand_pages > 1u) ? 88 : 25);
    if (top_w > w) w = top_w;

    int sx = GetSystemMetrics(SM_CXSCREEN);
    if (sx > 140 && w > sx - 10) w = sx - 10;
    g_cand_w = w;
}

static void yl_sync_cand_window(void)
{
    if (!g_shm) return;
    if (g_py_len == 0u) {
        g_shm->flags &= ~YLIME_FLAG_COMPOSING;
        g_shm->comp_len = 0u;
        g_shm->comp_w[0] = 0u;
        yl_hide_noactivate(g_hwnd_cand);
        return;
    }
    g_shm->flags |= YLIME_FLAG_COMPOSING;
    for (DWORD i = 0u; i < g_py_len && i < 63u; ++i) g_shm->comp_w[i] = (WCHAR)(BYTE)g_py[i];
    g_shm->comp_w[g_py_len] = 0u;
    g_shm->comp_len = g_py_len;

    yl_compute_cand_layout();

    RECT wa;
    yl_get_work_area(&wa);
    int sx = GetSystemMetrics(SM_CXSCREEN);
    int cw = g_cand_w;
    int ch = CAND_H;
    int x = g_shm->caret_x;
    int y = g_shm->caret_y;
    if (x < 5) x = 40;
    if (y < 8) y = 80;
    if (x + cw > sx - 5) x = sx - cw - 5;
    if (x < 5) x = 5;
    if (y + ch > wa.bottom - 4) y = y - 20 - ch - 3;
    if (y < 5) y = 5;

    SetWindowPos(g_hwnd_cand, HWND_TOPMOST, x, y, cw, ch, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(g_hwnd_cand, (const RECT *)0, 0);
}

static void yl_bind_comp_target(void)
{
    g_comp_hwnd     = g_shm ? g_shm->target_hwnd : 0u;
    g_comp_top_hwnd = g_shm ? (g_shm->target_top_hwnd ? g_shm->target_top_hwnd : g_shm->target_hwnd) : 0u;
    g_comp_tid      = g_shm ? g_shm->target_tid : 0u;
    if (g_comp_tid == 0u && g_comp_hwnd != 0u) {
        g_comp_tid = GetWindowThreadProcessId((HWND)(uintptr_t)g_comp_hwnd, (DWORD *)0);
    }
    if (g_comp_top_hwnd != 0u && !yl_is_shell_tray_hwnd((HWND)(uintptr_t)g_comp_top_hwnd)) {
        g_last_ext_fg = g_comp_top_hwnd;
    }
    if (g_shm) {
        g_shm->comp_top_hwnd    = g_comp_top_hwnd;
        g_shm->comp_hwnd        = g_comp_hwnd;
        g_shm->comp_tid         = g_comp_tid;
        g_shm->comp_invalidated = 0u;
    }
    if (!g_focus_timer_on && g_hwnd_bar) {
        SetTimer(g_hwnd_bar, 3u, 50u, (void *)0);
        g_focus_timer_on = 1;
    }
}

static void yl_cancel_comp(void)
{
    g_py_len        = 0u;
    g_py[0]         = '\0';
    g_comp_top_hwnd = 0u;
    g_comp_hwnd     = 0u;
    g_comp_tid      = 0u;
    g_cand_cnt      = 0u;
    g_page          = 0u;
    g_cand_pressed  = 0;
    g_cand_down_act = 0;
    if (g_shm) {
        g_shm->comp_top_hwnd    = 0u;
        g_shm->comp_hwnd        = 0u;
        g_shm->comp_tid         = 0u;
        g_shm->comp_invalidated = 0u;
    }
    if (g_focus_timer_on && g_hwnd_bar) {
        KillTimer(g_hwnd_bar, 3u);
        g_focus_timer_on = 0;
    }
    yl_sync_cand_window();
}

static void yl_poll_comp_focus(void)
{
    if (g_py_len == 0u) return;
    if (g_shm && g_shm->comp_invalidated) {
        yl_cancel_comp();
        return;
    }
    HWND top_hw = (HWND)(uintptr_t)g_comp_top_hwnd;
    HWND tgt_hw = (HWND)(uintptr_t)g_comp_hwnd;
    if (!top_hw || !tgt_hw || !IsWindow(top_hw) || !IsWindow(tgt_hw) ||
        !IsWindowVisible(top_hw) || IsIconic(top_hw)) {
        yl_cancel_comp();
        return;
    }
    if (g_cand_pressed || g_bar_btn_down || g_dragging) return;

    HWND fg = GetForegroundWindow();
    if (!fg || yl_is_own_hwnd(fg)) return;
    if (!yl_is_shell_tray_hwnd(fg)) g_last_ext_fg = (DWORD)(uintptr_t)fg;
    if ((DWORD)(uintptr_t)fg != g_comp_top_hwnd) {
        yl_cancel_comp();
        return;
    }
    if (g_comp_tid != 0u && g_comp_tid != g_ime_tid) {
        DWORD dummy = 0u;
        if (SendMessageTimeoutW(top_hw, 0u, 0u, 0, 0x0002u /* SMTO_ABORTIFHUNG */, 40u, &dummy) != 0) {
            BOOL att = AttachThreadInput(g_ime_tid, g_comp_tid, 1);
            HWND foc = GetFocus();
            if (att) AttachThreadInput(g_ime_tid, g_comp_tid, 0);
            if (foc && (DWORD)(uintptr_t)foc != g_comp_hwnd) {
                yl_cancel_comp();
                return;
            }
            if (!foc && g_comp_hwnd != g_comp_top_hwnd) {
                yl_cancel_comp();
                return;
            }
        }
    }
}

static int yl_verify_comp_still_owner_preclick(void)
{
    if (g_py_len == 0u || !g_shm || g_shm->comp_invalidated) return 0;
    HWND top_hw = (HWND)(uintptr_t)g_comp_top_hwnd;
    HWND tgt_hw = (HWND)(uintptr_t)g_comp_hwnd;
    if (!top_hw || !tgt_hw || !IsWindow(top_hw) || !IsWindow(tgt_hw) ||
        !IsWindowVisible(top_hw) || IsIconic(top_hw)) {
        return 0;
    }
    if (g_shm->observed_fg_hwnd != 0u && g_shm->observed_fg_hwnd != g_comp_top_hwnd) {
        return 0;
    }
    if (g_shm->observed_focus_hwnd != 0u && g_shm->observed_focus_hwnd != g_comp_hwnd) {
        return 0;
    }
    HWND fg = GetForegroundWindow();
    if (fg && !yl_is_own_hwnd(fg) && (DWORD)(uintptr_t)fg != g_comp_top_hwnd) {
        return 0;
    }
    LONG ex = GetWindowLongW(top_hw, GWL_EXSTYLE);
    if ((ex & WS_EX_TOPMOST) == 0) {
        HWND top_norm = yl_find_top_normal_window();
        if (top_norm && top_norm != top_hw) {
            return 0;
        }
    }
    return 1;
}

static int yl_verify_and_restore_comp_focus(void)
{
    if (!yl_verify_comp_still_owner_preclick()) {
        yl_cancel_comp();
        yl_restore_foreground_after_ui_click((HWND)0);
        return 0;
    }
    HWND top_hw = (HWND)(uintptr_t)g_comp_top_hwnd;
    DWORD dummy = 0u;
    if (SendMessageTimeoutW(top_hw, 0u, 0u, 0, 0x0002u /* SMTO_ABORTIFHUNG */, 80u, &dummy) == 0) {
        yl_cancel_comp();
        return 0;
    }
    BOOL att = 0;
    if (g_comp_tid != 0u && g_comp_tid != g_ime_tid) {
        att = AttachThreadInput(g_ime_tid, g_comp_tid, 1);
    }
    g_shm->restoring_focus = 1u;
    SetForegroundWindow(top_hw);
    g_shm->restoring_focus = 0u;
    HWND live_foc = GetFocus();
    if (att) {
        AttachThreadInput(g_ime_tid, g_comp_tid, 0);
    }
    if (g_shm->comp_invalidated || GetForegroundWindow() != top_hw) {
        yl_cancel_comp();
        yl_restore_foreground_after_ui_click((HWND)0);
        return 0;
    }
    if (live_foc) {
        if ((DWORD)(uintptr_t)live_foc != g_comp_hwnd) {
            yl_cancel_comp();
            return 0;
        }
    } else if (g_comp_hwnd != g_comp_top_hwnd) {
        yl_cancel_comp();
        return 0;
    }
    g_last_ext_fg = g_comp_top_hwnd;
    return 1;
}

static void yl_toggle_lang(void)
{
    if (g_shm) g_shm->flags ^= YLIME_FLAG_OPEN;
    yl_cancel_comp();
    if (g_hwnd_bar) InvalidateRect(g_hwnd_bar, (const RECT *)0, 0);
    yl_tray_sync(0);
}

static DWORD yl_commit_text_to(HWND target, const WCHAR *txt, DWORD len)
{
    if (!g_pCommitWide || !target || len == 0u) return 0u;
    return g_pCommitWide(target, txt, len);
}

static void yl_commit_cand(DWORD idx)
{
    if (idx >= g_cand_cnt || g_comp_hwnd == 0u || (g_shm && g_shm->comp_invalidated)) {
        yl_cancel_comp();
        return;
    }
    /* ZH-R7: Commit strictly to the verified composition-bound window g_comp_hwnd (no target_hwnd fallback!). */
    HWND target = (HWND)(uintptr_t)g_comp_hwnd;
    if (!IsWindow(target)) {
        yl_cancel_comp();
        return;
    }
    DWORD sent = yl_commit_text_to(target, g_cands[idx].text, (DWORD)g_cands[idx].len);
    if (sent == 0u) return;
    if (sent == (DWORD)g_cands[idx].len) {
        yl_usr_record(g_py, g_cands[idx].text, g_cands[idx].len);
        if (g_partial_warn) {
            g_partial_warn = 0;
            if (g_hwnd_bar) InvalidateRect(g_hwnd_bar, (const RECT *)0, 0);
        }
    } else {
        g_partial_warn = 1;
        if (g_hwnd_bar) InvalidateRect(g_hwnd_bar, (const RECT *)0, 0);
    }
    yl_cancel_comp();
}

static int yl_handle_cn_punct(UINT vk, int shift_down)
{
    WCHAR out[2] = { 0u, 0u };
    DWORD n = 1u;
    if (vk == 0xBCu) out[0] = shift_down ? 0x300Au /* 《 */ : 0xFF0Cu /* ， */;
    else if (vk == 0xBEu) out[0] = shift_down ? 0x300Bu /* 》 */ : 0x3002u /* 。 */;
    else if (vk == 0xBAu) out[0] = shift_down ? 0xFF1Au /* ： */ : 0xFF1Bu /* ； */;
    else if (vk == 0xBFu) out[0] = shift_down ? 0xFF1Fu /* ？ */ : 0x3001u /* 、 */;
    else if (!shift_down && vk == 0xDCu) out[0] = 0x3001u /* 、 */;
    else if (!shift_down && vk == 0xDBu) out[0] = 0x3010u /* 【 */;
    else if (!shift_down && vk == 0xDDu) out[0] = 0x3011u /* 】 */;
    else if (vk == 0xDEu) {
        if (shift_down) { out[0] = g_quote_dbl_open ? 0x201Du : 0x201Cu; g_quote_dbl_open ^= 1; }
        else { out[0] = g_quote_sgl_open ? 0x2019u : 0x2018u; g_quote_sgl_open ^= 1; }
    } else if (shift_down && vk == '1') out[0] = 0xFF01u /* ！ */;
    else if (shift_down && vk == '4') out[0] = 0xFFE5u /* ￥ */;
    else if (shift_down && vk == '6') { out[0] = 0x2026u; out[1] = 0x2026u; n = 2u; }
    else if (shift_down && vk == '9') out[0] = 0xFF08u /* （ */;
    else if (shift_down && vk == '0') out[0] = 0xFF09u /* ） */;
    else return 0;

    HWND target = (HWND)(uintptr_t)(g_shm ? g_shm->target_hwnd : 0u);
    DWORD psent = yl_commit_text_to(target, out, n);
    if (psent != 0u && psent != n) {
        g_partial_warn = 1;
        if (g_hwnd_bar) InvalidateRect(g_hwnd_bar, (const RECT *)0, 0);
    }
    return (psent != 0u) ? 1 : 0;
}

static int yl_handle_fullwidth(UINT vk, int shift_down, int caps_on, int numlock_on)
{
    unsigned char ch = yl_vk_to_fullwidth_ascii(vk, shift_down, caps_on, numlock_on);
    if (ch == 0u) return 0;
    WCHAR out = (WCHAR)yl_ascii_to_fullwidth_w(ch);
    HWND target = (HWND)(uintptr_t)(g_shm ? g_shm->target_hwnd : 0u);
    DWORD psent = yl_commit_text_to(target, &out, 1u);
    if (psent != 0u && psent != 1u) {
        g_partial_warn = 1;
        if (g_hwnd_bar) InvalidateRect(g_hwnd_bar, (const RECT *)0, 0);
    }
    return (psent != 0u) ? 1 : 0;
}

static LRESULT yl_on_ime_key(UINT vk, UINT kflags)
{
    int shift_down = ((kflags & YLIME_KFLAG_SHIFT) != 0u) ? 1 : 0;
    int ctrl_down  = ((kflags & YLIME_KFLAG_CTRL)  != 0u) ? 1 : 0;
    int caps_on    = ((kflags & YLIME_KFLAG_CAPS)  != 0u) ? 1 : 0;
    int numlock_on = ((kflags & YLIME_KFLAG_NUMLOCK) != 0u) ? 1 : 0;

    if (g_menu_open) yl_menu_close();
    if (g_partial_warn) {
        g_partial_warn = 0;
        if (g_hwnd_bar) InvalidateRect(g_hwnd_bar, (const RECT *)0, 0);
    }

    /* Ctrl+Space: toggle Chinese / English */
    if (ctrl_down && !shift_down && vk == 0x20u) {
        yl_toggle_lang();
        return 1;
    }
    /* Shift+Space: toggle Full / Half width (only in Chinese mode) */
    if (shift_down && !ctrl_down && vk == 0x20u) {
        if (g_shm && (g_shm->flags & YLIME_FLAG_OPEN)) {
            g_shm->flags ^= YLIME_FLAG_FULLWIDTH;
            if (g_hwnd_bar) InvalidateRect(g_hwnd_bar, (const RECT *)0, 0);
            return 1;
        }
        return 0;
    }
    /* Ctrl+. : toggle Chinese / English punctuation (only in Chinese mode) */
    if (ctrl_down && !shift_down && vk == 0xBEu) {
        if (g_shm && (g_shm->flags & YLIME_FLAG_OPEN)) {
            g_shm->flags ^= YLIME_FLAG_CN_PUNCT;
            if (g_hwnd_bar) InvalidateRect(g_hwnd_bar, (const RECT *)0, 0);
            return 1;
        }
        return 0;
    }

    if (!g_shm || (g_shm->flags & YLIME_FLAG_OPEN) == 0u) return 0;

    /* ZH-R7: If focus moved to another window or child control mid-composition, cancel stale composition first */
    if (g_py_len > 0u &&
        (g_shm->comp_invalidated ||
         (g_comp_hwnd != 0u && g_shm->target_hwnd != g_comp_hwnd) ||
         (g_comp_top_hwnd != 0u && g_shm->target_top_hwnd != 0u && g_shm->target_top_hwnd != g_comp_top_hwnd))) {
        yl_cancel_comp();
    }

    /* Letter a-z: enters/continues Pinyin when already composing, or when unshifted & CapsLock is OFF */
    if (vk >= 'A' && vk <= 'Z' && (g_py_len > 0u || (!shift_down && !caps_on))) {
        if (g_py_len == 0u) yl_bind_comp_target();
        if (g_py_len < MAX_PY_LEN) {
            g_py[g_py_len++] = (char)('a' + (vk - 'A'));
            g_py[g_py_len] = '\0';
            yl_ime_query();
            yl_sync_cand_window();
        }
        return 1;
    }

    if (g_py_len > 0u) {
        if (vk == 0x08u /* BACK */) {
            g_py[--g_py_len] = '\0';
            yl_ime_query();
            yl_sync_cand_window();
            return 1;
        }
        if (vk == 0x1Bu /* ESC */) {
            yl_cancel_comp();
            return 1;
        }
        if (vk == 0x0Du /* RETURN: commit raw letters (full-width when FULLWIDTH is active!) */) {
            if (g_comp_hwnd == 0u || g_shm->comp_invalidated || !IsWindow((HWND)(uintptr_t)g_comp_hwnd)) {
                yl_cancel_comp();
                return 1;
            }
            WCHAR raw[MAX_PY_LEN + 2u];
            int is_fw = ((g_shm->flags & YLIME_FLAG_FULLWIDTH) != 0u) ? 1 : 0;
            for (DWORD i = 0u; i < g_py_len; ++i) {
                unsigned char c = (unsigned char)g_py[i];
                raw[i] = is_fw ? (WCHAR)yl_ascii_to_fullwidth_w(c) : (WCHAR)c;
            }
            HWND target = (HWND)(uintptr_t)g_comp_hwnd;
            DWORD rsent = yl_commit_text_to(target, raw, g_py_len);
            if (rsent != 0u) {
                if (rsent != g_py_len) {
                    g_partial_warn = 1;
                    if (g_hwnd_bar) InvalidateRect(g_hwnd_bar, (const RECT *)0, 0);
                }
                yl_cancel_comp();
            }
            return 1;
        }
        if (vk == 0x20u /* SPACE: commit 1st candidate on current page */) {
            DWORD idx = g_page * PAGE_SIZE;
            if (idx < g_cand_cnt) yl_commit_cand(idx);
            else yl_cancel_comp();
            return 1;
        }
        if (vk >= '1' && vk <= '5') {
            DWORD idx = g_page * PAGE_SIZE + (vk - '1');
            if (idx < g_cand_cnt) yl_commit_cand(idx);
            return 1;
        }
        if (vk == 0xBDu /* - */ || vk == 0xBCu /* , */ || vk == 0x21u /* PGUP */) {
            if (g_page > 0u) {
                g_page--;
                yl_sync_cand_window();
            }
            return 1;
        }
        if (vk == 0xBBu /* = */ || vk == 0xBEu /* . */ || vk == 0x22u /* PGDN */) {
            if ((g_page + 1u) * PAGE_SIZE < g_cand_cnt) {
                g_page++;
                yl_sync_cand_window();
            }
            return 1;
        }
        return 1;
    }

    /* Idle Chinese punctuation (takes priority on Chinese punctuation keys) */
    if ((g_shm->flags & YLIME_FLAG_CN_PUNCT) != 0u) {
        if (yl_handle_cn_punct(vk, shift_down)) return 1;
    }
    /* Idle Full-Width ASCII conversion (digits, space, uppercase letters, remaining ASCII symbols) */
    if ((g_shm->flags & YLIME_FLAG_FULLWIDTH) != 0u) {
        if (yl_handle_fullwidth(vk, shift_down, caps_on, numlock_on)) return 1;
    }
    return 0;
}

/* ============================================================================
 * Window 1: v1.1 Floating Status Bar (144 x 26 px)
 * ============================================================================ */
static void yl_draw_bar_btn_char(HDC hdc, int x, int down, WCHAR ch, int enabled)
{
    int d = down ? 1 : 0;
    yl_button(hdc, x, 3, 26, 20, down);
    WCHAR s[2];
    s[0] = ch;
    s[1] = 0u;
    if (!enabled) {
        yl_draw_text_at(hdc, g_font_cn12, s, 1, x + 8, 5, 16, 16, CLR_WHITE, DT_LEFT | DT_VCENTER);
        yl_draw_text_at(hdc, g_font_cn12, s, 1, x + 7, 4, 16, 16, CLR_SHADOW, DT_LEFT | DT_VCENTER);
    } else {
        yl_draw_text_at(hdc, g_font_cn12, s, 1, x + 7 + d, 4 + d, 16, 16,
                        down ? CLR_NAVY : CLR_BLACK, DT_LEFT | DT_VCENTER);
    }
}

static void yl_draw_punct_bitmap(HDC hdc, int x0, int y0, int is_cp, HBRUSH hbr)
{
    if (is_cp) {
        /* 11 x 5 pixel map for "，。" from ylime-v1.html */
        static const WORD k_cn_rows[5] = {
            0x030Eu /* .##....###. */,
            0x0311u /* .##...#...# */,
            0x0111u /* ..#...#...# */,
            0x0211u /* .#....#...# */,
            0x040Eu /* #......###. */
        };
        for (int r = 0; r < 5; ++r) {
            WORD bits = k_cn_rows[r];
            for (int c = 0; c < 11; ++c) {
                if (bits & (WORD)(1u << (10 - c))) {
                    yl_rect_fill(hdc, x0 + c, y0 + r, 1, 1, hbr);
                }
            }
        }
    } else {
        /* 8 x 4 pixel map for ".," from ylime-v1.html */
        static const BYTE k_en_rows[4] = {
            0xC3u /* ##....## */,
            0xC3u /* ##....## */,
            0x40u /* .#...... */,
            0x80u /* #....... */
        };
        for (int r = 0; r < 4; ++r) {
            BYTE bits = k_en_rows[r];
            for (int c = 0; c < 8; ++c) {
                if (bits & (BYTE)(1u << (7 - c))) {
                    yl_rect_fill(hdc, x0 + c, y0 + r, 1, 1, hbr);
                }
            }
        }
    }
}

static LRESULT yl_bar_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (g_msg_taskbar_created != 0u && msg == g_msg_taskbar_created) {
        g_tray_added = 0;
        yl_tray_sync(0);
        return 0;
    }
    if (msg == WM_YLIME_KEY) {
        return yl_on_ime_key((UINT)wp, (UINT)lp);
    }
    if (msg == WM_YLIME_CANCEL) {
        if (g_py_len > 0u) yl_cancel_comp();
        return 0;
    }
    if (msg == WM_YLIME_SYNC) {
        InvalidateRect(hwnd, (const RECT *)0, 0);
        yl_tray_sync(0);
        return 0;
    }
    if (msg == WM_YLIME_TRAY) {
        UINT ev = (UINT)lp;
        if (ev == WM_LBUTTONUP || ev == WM_LBUTTONDBLCLK) {
            if (g_menu_open) yl_menu_close();
            yl_toggle_lang();
            yl_restore_foreground_after_ui_click((HWND)0);
        } else if (ev == WM_RBUTTONUP) {
            yl_menu_open_at(1);
        }
        return 0;
    }
    if (msg == WM_TIMER) {
        if (wp == 1u) {
            if (g_usr_dirty) { g_usr_dirty = 0; yl_usr_save(); }
            if (g_partial_warn) { g_partial_warn = 0; InvalidateRect(hwnd, (const RECT *)0, 0); }
            if (!g_tray_added) yl_tray_sync(0);
        } else if (wp == 2u) {
            if (!g_tray_added) yl_tray_sync(0);
            if (g_tray_added) KillTimer(hwnd, 2u);
        } else if (wp == 3u) {
            yl_poll_comp_focus();
        }
        return 0;
    }
    if (msg == WM_ERASEBKGND) {
        return 1;
    }
    if (msg == WM_MOUSEACTIVATE) {
        return MA_NOACTIVATE;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        SetBkMode(hdc, TRANSPARENT);

        yl_button(hdc, 0, 0, BAR_W, BAR_H, 0);
        /* Two vertical 3D grip bars on the left */
        yl_frame(hdc, 4, 5, 2, 16, g_br_white, g_br_shadow);
        yl_frame(hdc, 7, 5, 2, 16, g_br_white, g_br_shadow);

        if (g_ico_chip) {
            DrawIconEx(hdc, 12, 5, g_ico_chip, 16, 16, 0u, (HBRUSH)0, DI_NORMAL);
        }
        yl_draw_text_at(hdc, g_font_cn12, g_partial_warn ? u"未全" : u"拼音", -1,
                        30, 3, 26, 20, g_partial_warn ? CLR_WARN_RED : CLR_BLACK,
                        DT_LEFT | DT_VCENTER);

        int is_cn = (g_shm && (g_shm->flags & YLIME_FLAG_OPEN)) ? 1 : 0;
        int is_fw = (g_shm && (g_shm->flags & YLIME_FLAG_FULLWIDTH)) ? 1 : 0;
        int is_cp = (g_shm && (g_shm->flags & YLIME_FLAG_CN_PUNCT)) ? 1 : 0;

        yl_draw_bar_btn_char(hdc, 56, is_cn, is_cn ? u'中' : u'英', 1);
        yl_draw_bar_btn_char(hdc, 84, is_cn && is_fw, is_fw ? u'全' : u'半', is_cn);

        int p_down = (is_cn && is_cp) ? 1 : 0;
        yl_button(hdc, 112, 3, 28, 20, p_down);
        int px = (is_cp ? 120 : 122) + p_down;
        int py = 12 + p_down;
        if (!is_cn) {
            yl_draw_punct_bitmap(hdc, px + 1, py + 1, is_cp, g_br_white);
            yl_draw_punct_bitmap(hdc, px, py, is_cp, g_br_shadow);
        } else {
            yl_draw_punct_bitmap(hdc, px, py, is_cp, p_down ? g_br_navy : g_br_black);
        }

        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_LBUTTONDOWN) {
        if (g_menu_open) yl_menu_close();
        int x = (int)(int16_t)(lp & 0xFFFF);
        int y = (int)(int16_t)((lp >> 16) & 0xFFFF);
        if (y >= 3 && y < 23) {
            if (x >= 56 && x < 82)  { g_bar_btn_down = 1; SetCapture(hwnd); return 0; }
            if (x >= 84 && x < 110) { g_bar_btn_down = 2; SetCapture(hwnd); return 0; }
            if (x >= 112 && x < 140){ g_bar_btn_down = 3; SetCapture(hwnd); return 0; }
        }
        POINT pt;
        RECT rc;
        GetCursorPos(&pt);
        GetWindowRect(hwnd, &rc);
        g_dragging = 1;
        g_drag_dx = pt.x - rc.left;
        g_drag_dy = pt.y - rc.top;
        SetCapture(hwnd);
        return 0;
    }
    if (msg == WM_MOUSEMOVE && g_dragging) {
        POINT pt;
        GetCursorPos(&pt);
        RECT wa;
        yl_get_work_area(&wa);
        int nx = pt.x - g_drag_dx;
        int ny = pt.y - g_drag_dy;
        if (nx < wa.left) nx = wa.left;
        if (nx > wa.right - BAR_W) nx = wa.right - BAR_W;
        if (ny < wa.top) ny = wa.top;
        if (ny > wa.bottom - BAR_H) ny = wa.bottom - BAR_H;
        SetWindowPos(hwnd, HWND_TOPMOST, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        return 0;
    }
    if (msg == WM_LBUTTONUP) {
        if (g_bar_btn_down) {
            int btn = g_bar_btn_down;
            g_bar_btn_down = 0;
            ReleaseCapture();
            int x = (int)(int16_t)(lp & 0xFFFF);
            int y = (int)(int16_t)((lp >> 16) & 0xFFFF);
            int is_cn = (g_shm && (g_shm->flags & YLIME_FLAG_OPEN)) ? 1 : 0;
            if (y >= 3 && y < 23) {
                if (btn == 1 && x >= 56 && x < 82) {
                    yl_toggle_lang();
                } else if (btn == 2 && x >= 84 && x < 110 && is_cn && g_shm) {
                    g_shm->flags ^= YLIME_FLAG_FULLWIDTH;
                    InvalidateRect(hwnd, (const RECT *)0, 0);
                } else if (btn == 3 && x >= 112 && x < 140 && is_cn && g_shm) {
                    g_shm->flags ^= YLIME_FLAG_CN_PUNCT;
                    InvalidateRect(hwnd, (const RECT *)0, 0);
                }
            }
            yl_restore_foreground_after_ui_click((g_py_len > 0u) ? (HWND)(uintptr_t)g_comp_top_hwnd : (HWND)0);
            return 0;
        }
        if (g_dragging) {
            g_dragging = 0;
            ReleaseCapture();
            yl_restore_foreground_after_ui_click((g_py_len > 0u) ? (HWND)(uintptr_t)g_comp_top_hwnd : (HWND)0);
            return 0;
        }
    }
    if (msg == WM_RBUTTONUP) {
        yl_menu_open_at(0);
        return 0;
    }
    if (msg == WM_DESTROY) {
        yl_tray_sync(1);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ============================================================================
 * Window 2: v1.1 Dynamic Candidate Box (g_cand_w x 48 px, Clickable & Pageable)
 * ============================================================================ */
static void yl_draw_page_arrow(HDC hdc, int bx, int is_right, int active)
{
    yl_button(hdc, bx, 5, 15, 14, 0);
    for (int k = 0; k < 4; ++k) {
        int pos = is_right ? (bx + 5 + k) : (bx + 8 - k);
        int h = 7 - 2 * k;
        int y = 8 + k;
        if (!active) {
            yl_rect_fill(hdc, pos + 1, y + 1, 1, h, g_br_white);
        }
        yl_rect_fill(hdc, pos, y, 1, h, active ? g_br_black : g_br_shadow);
    }
}

static int yl_cand_hit_action(int x, int y)
{
    int w = g_cand_w;
    if (g_cand_pages > 1u && y >= 5 && y < 19) {
        if (x >= w - 67 && x < w - 52) return -1;
        if (x >= w - 20 && x < w - 5)  return -2;
    }
    if (y >= 24 && y < 44) {
        for (DWORD i = 0u; i < g_cand_page_cnt; ++i) {
            if (x >= g_cand_hit_x0[i] && x < g_cand_hit_x1[i]) {
                return (int)(i + 1u);
            }
        }
    }
    return 0;
}

static LRESULT yl_cand_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        SetBkMode(hdc, TRANSPARENT);

        int w = g_cand_w;
        yl_button(hdc, 0, 0, w, CAND_H, 0);
        yl_frame(hdc, 5, 21, w - 10, 2, g_br_shadow, g_br_white);

        /* Top row: navy Pinyin + 1px caret bar + optional page X/Y & arrow buttons */
        WCHAR py_w[MAX_PY_LEN + 2u];
        for (DWORD i = 0u; i < g_py_len; ++i) py_w[i] = (WCHAR)(BYTE)g_py[i];
        py_w[g_py_len] = 0u;
        yl_draw_text_at(hdc, g_font_py, py_w, (int)g_py_len, 8, 3, g_cand_py_w + 8, 17,
                        CLR_NAVY, DT_LEFT | DT_VCENTER);
        yl_rect_fill(hdc, 8 + g_cand_py_w + 1, 5, 1, 14, g_br_black);

        if (g_cand_pages > 1u) {
            WCHAR pg_lbl[24], b_cur[12], b_tot[12];
            int n1 = yl_fmt_u32_w(g_page + 1u, b_cur);
            int n2 = yl_fmt_u32_w(g_cand_pages, b_tot);
            int pi = 0;
            for (int i = 0; i < n1; ++i) pg_lbl[pi++] = b_cur[i];
            pg_lbl[pi++] = '/';
            for (int i = 0; i < n2; ++i) pg_lbl[pi++] = b_tot[i];
            pg_lbl[pi] = 0u;

            yl_draw_text_at(hdc, g_font_ui12, pg_lbl, pi, w - 52, 5, 32, 14,
                            CLR_BLACK, DT_CENTER | DT_VCENTER);
            yl_draw_page_arrow(hdc, w - 67, 0, (g_page > 0u) ? 1 : 0);
            yl_draw_page_arrow(hdc, w - 20, 1, ((g_page + 1u) < g_cand_pages) ? 1 : 0);
        }

        /* Bottom row: 16px SimSun candidates with navy highlight on slot 1 */
        if (g_cand_page_cnt == 0u) {
            yl_draw_text_at(hdc, g_font_cn12, u"无候选", -1, 8, 24, 64, 19,
                            CLR_SHADOW, DT_LEFT | DT_VCENTER);
        } else {
            DWORD base = g_page * PAGE_SIZE;
            for (DWORD i = 0u; i < g_cand_page_cnt; ++i) {
                int x0 = g_cand_hit_x0[i];
                int x1 = g_cand_hit_x1[i];
                if (i == 0u) {
                    yl_rect_fill(hdc, x0, 24, x1 - x0, 19, g_br_navy);
                }
                WCHAR num_s[4];
                num_s[0] = (WCHAR)('1' + i);
                num_s[1] = '.';
                num_s[2] = 0u;
                yl_draw_text_at(hdc, g_font_ui12, num_s, 2, x0 + 5, 25, g_cand_num_w[i] + 4, 18,
                                (i == 0u) ? CLR_WHITE : CLR_NAVY, DT_LEFT | DT_VCENTER);
                const YlCand *c = &g_cands[base + i];
                int hx = x0 + 5 + g_cand_num_w[i] + 3;
                yl_draw_text_at(hdc, g_font_han16, c->text, (int)c->len, hx, 24, x1 - hx + 2, 19,
                                (i == 0u) ? CLR_WHITE : CLR_BLACK, DT_LEFT | DT_VCENTER);
            }
        }

        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_LBUTTONDOWN) {
        if (g_menu_open) yl_menu_close();
        /* ZH-R7: Immediately reject stale clicks if focus already left the originating window/control */
        if (!yl_verify_comp_still_owner_preclick()) {
            yl_cancel_comp();
            yl_restore_foreground_after_ui_click((HWND)0);
            return 0;
        }
        int x = (int)(int16_t)(lp & 0xFFFF);
        int y = (int)(int16_t)((lp >> 16) & 0xFFFF);
        g_cand_pressed  = 1;
        g_cand_down_act = yl_cand_hit_action(x, y);
        SetCapture(hwnd);
        return 0;
    }
    if (msg == WM_LBUTTONUP) {
        if (!g_cand_pressed) return 0;
        int down_act = g_cand_down_act;
        g_cand_pressed  = 0;
        g_cand_down_act = 0;
        ReleaseCapture();

        /* ZH-R7 + Associated P2: Verify focus ownership & restore active foreground + child focus
         * BEFORE paging or committing (rejects stale queued clicks without writing or activating old window,
         * and keeps editor active & focused on normal clicks!). */
        if (!yl_verify_and_restore_comp_focus()) {
            return 0;
        }
        int x = (int)(int16_t)(lp & 0xFFFF);
        int y = (int)(int16_t)((lp >> 16) & 0xFFFF);
        int up_act = yl_cand_hit_action(x, y);
        if (up_act != 0 && up_act == down_act) {
            if (up_act == -1) {
                if (g_page > 0u) { g_page--; yl_sync_cand_window(); }
            } else if (up_act == -2) {
                if ((g_page + 1u) < g_cand_pages) { g_page++; yl_sync_cand_window(); }
            } else if (up_act >= 1 && (DWORD)(up_act - 1) < g_cand_page_cnt) {
                DWORD comp_top = g_comp_top_hwnd;
                yl_commit_cand(g_page * PAGE_SIZE + (DWORD)(up_act - 1));
                if (comp_top != 0u && GetForegroundWindow() != (HWND)(uintptr_t)comp_top) {
                    yl_restore_foreground_after_ui_click((HWND)(uintptr_t)comp_top);
                }
            }
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ============================================================================
 * Window 3: v1.1 Shared Right-Click Popup Menu (182 x 71 px, Non-Activating)
 * ============================================================================ */
static int yl_menu_hit_item(int lx, int ly)
{
    if (lx < 3 || lx >= 179) return -1;
    if (ly >= 3 && ly < 23) return 0;
    if (ly >= 23 && ly < 43) return 1;
    if (ly >= 48 && ly < 68) return 2;
    return -1;
}

static void yl_menu_exec(int item)
{
    yl_menu_close();
    if (item == 0) {
        yl_toggle_lang();
        yl_restore_foreground_after_ui_click((HWND)0);
    } else if (item == 1) {
        g_bar_hidden = !g_bar_hidden;
        if (g_hwnd_bar) {
            if (g_bar_hidden) {
                yl_hide_noactivate(g_hwnd_bar);
            } else {
                ShowWindow(g_hwnd_bar, SW_SHOWNOACTIVATE);
                InvalidateRect(g_hwnd_bar, (const RECT *)0, 0);
            }
        }
        yl_restore_foreground_after_ui_click((HWND)0);
    } else if (item == 2) {
        if (g_hwnd_bar) DestroyWindow(g_hwnd_bar);
    }
}

static LRESULT yl_menu_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_TIMER && wp == 1u && g_menu_open) {
        if ((GetAsyncKeyState(0x1B /* VK_ESCAPE */) & (int16_t)0x8000) != 0) {
            yl_menu_close();
            return 0;
        }
        POINT pt;
        GetCursorPos(&pt);
        int lx = pt.x - g_menu_x;
        int ly = pt.y - g_menu_y;
        int inside = (lx >= 0 && lx < MENU_W && ly >= 0 && ly < MENU_H) ? 1 : 0;
        int nhov = inside ? yl_menu_hit_item(lx, ly) : -1;
        if (nhov != g_menu_hover) {
            g_menu_hover = nhov;
            InvalidateRect(hwnd, (const RECT *)0, 0);
        }
        int btn_down = (((GetAsyncKeyState(0x01) | GetAsyncKeyState(0x02)) & (int16_t)0x8000) != 0) ? 1 : 0;
        if (!btn_down) {
            g_menu_btn_latched = 0;
        } else if (!g_menu_btn_latched && !inside) {
            yl_menu_close();
        }
        return 0;
    }
    if (msg == WM_MOUSEMOVE && g_menu_open) {
        int lx = (int)(int16_t)(lp & 0xFFFF);
        int ly = (int)(int16_t)((lp >> 16) & 0xFFFF);
        int nhov = yl_menu_hit_item(lx, ly);
        if (nhov != g_menu_hover) {
            g_menu_hover = nhov;
            InvalidateRect(hwnd, (const RECT *)0, 0);
        }
        return 0;
    }
    if (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN) {
        int lx = (int)(int16_t)(lp & 0xFFFF);
        int ly = (int)(int16_t)((lp >> 16) & 0xFFFF);
        int hit = yl_menu_hit_item(lx, ly);
        if (hit >= 0) {
            yl_menu_exec(hit);
        } else {
            yl_menu_close();
            yl_restore_foreground_after_ui_click((HWND)0);
        }
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        SetBkMode(hdc, TRANSPARENT);

        yl_button(hdc, 0, 0, MENU_W, MENU_H, 0);
        int is_cn = (g_shm && (g_shm->flags & YLIME_FLAG_OPEN)) ? 1 : 0;
        const WCHAR *labels[3];
        labels[0] = is_cn ? u"切换到英文" : u"切换到中文";
        labels[1] = g_bar_hidden ? u"显示状态条" : u"隐藏状态条";
        labels[2] = u"退出智能拼音";
        static const int k_ys[3] = { 3, 23, 48 };

        for (int i = 0; i < 3; ++i) {
            int y = k_ys[i];
            int sel = (g_menu_hover == i) ? 1 : 0;
            if (sel) yl_rect_fill(hdc, 3, y, 176, 20, g_br_navy);
            yl_draw_text_at(hdc, g_font_cn12, labels[i], -1, 25, y, 90, 20,
                            sel ? CLR_WHITE : CLR_BLACK, DT_LEFT | DT_VCENTER);
            if (i == 0) {
                yl_draw_text_at(hdc, g_font_ui12, u"Ctrl+Space", -1, 114, y, 63, 20,
                                sel ? CLR_WHITE : CLR_BLACK, DT_LEFT | DT_VCENTER);
            }
        }
        yl_frame(hdc, 5, 44, 172, 2, g_br_shadow, g_br_white);
        HICON target_ico = is_cn ? g_ico_en : g_ico_cn;
        if (target_ico) {
            DrawIconEx(hdc, 4, 5, target_ico, 16, 16, 0u, (HBRUSH)0, DI_NORMAL);
        }

        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void mainCRTStartup(void)
{
    g_hinst   = (HINSTANCE)GetModuleHandleW((const WCHAR *)0);
    g_ime_tid = GetCurrentThreadId();
    HANDLE hmtx = CreateMutexW((void *)0, 1, u"YLIME_SINGLETON_MUTEX");
    if (!hmtx || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (hmtx) CloseHandle(hmtx);
        ExitProcess(0u);
    }

    g_hmap = CreateFileMappingW(INVALID_HANDLE_VALUE, (void *)0, PAGE_READWRITE, 0u, (DWORD)sizeof(YlImeShm), u"YLIME_SHM");
    if (g_hmap) {
        g_shm = (YlImeShm *)MapViewOfFile(g_hmap, FILE_MAP_ALL_ACCESS, 0u, 0u, (DWORD)sizeof(YlImeShm));
        if (g_shm) {
            yl_zero(g_shm, (DWORD)sizeof(YlImeShm));
            g_shm->magic   = YLIME_SHM_MAGIC;
            g_shm->version = YLIME_SHM_VERSION;
            /* Start in English pass-through mode with Chinese punctuation preset enabled */
            g_shm->flags   = YLIME_FLAG_CN_PUNCT;
        }
    }

    yl_usr_load();
    g_msg_taskbar_created = RegisterWindowMessageW(u"TaskbarCreated");

    /* Fonts & solid palette brushes matching ylime-v1.html */
    g_font_cn12  = CreateFontW(-12, 0, 0, 0, 400, 0u, 0u, 0u, 134u /* GB2312_CHARSET */, 0u, 0u, 0u, 0u, u"SimSun");
    g_font_han16 = CreateFontW(-16, 0, 0, 0, 400, 0u, 0u, 0u, 134u /* GB2312_CHARSET */, 0u, 0u, 0u, 0u, u"SimSun");
    g_font_ui12  = CreateFontW(-11, 0, 0, 0, 400, 0u, 0u, 0u, 0u   /* ANSI_CHARSET   */, 0u, 0u, 0u, 0u, u"MS Sans Serif");
    g_font_py    = CreateFontW(-13, 0, 0, 0, 400, 0u, 0u, 0u, 0u   /* ANSI_CHARSET   */, 0u, 0u, 0u, 0u, u"Arial");

    g_br_face    = CreateSolidBrush(CLR_FACE);
    g_br_white   = CreateSolidBrush(CLR_WHITE);
    g_br_shadow  = CreateSolidBrush(CLR_SHADOW);
    g_br_black   = CreateSolidBrush(CLR_BLACK);
    g_br_down    = CreateSolidBrush(CLR_DOWN_FILL);
    g_br_navy    = CreateSolidBrush(CLR_NAVY);

    g_ico_chip   = CreateIconFromResourceEx((BYTE *)k_ylime_ico_chip, 296u, 1, 0x00030000u, 16, 16, 0u);
    g_ico_cn     = CreateIconFromResourceEx((BYTE *)k_ylime_ico_cn,   296u, 1, 0x00030000u, 16, 16, 0u);
    g_ico_en     = CreateIconFromResourceEx((BYTE *)k_ylime_ico_en,   296u, 1, 0x00030000u, 16, 16, 0u);

    HCURSOR hcur_arrow = LoadCursorW((HINSTANCE)0, (const WCHAR *)(uintptr_t)32512u);
    WNDCLASSW wc;
    yl_zero(&wc, (DWORD)sizeof(wc));
    wc.lpfnWndProc   = (void *)yl_bar_wndproc;
    wc.hInstance     = g_hinst;
    wc.hCursor       = hcur_arrow;
    wc.hbrBackground = g_br_face;
    wc.lpszClassName = u"YlImeBarClass";
    RegisterClassW(&wc);

    yl_zero(&wc, (DWORD)sizeof(wc));
    wc.lpfnWndProc   = (void *)yl_cand_wndproc;
    wc.hInstance     = g_hinst;
    wc.hCursor       = hcur_arrow;
    wc.hbrBackground = g_br_face;
    wc.lpszClassName = u"YlImeCandClass";
    RegisterClassW(&wc);

    yl_zero(&wc, (DWORD)sizeof(wc));
    wc.lpfnWndProc   = (void *)yl_menu_wndproc;
    wc.hInstance     = g_hinst;
    wc.hCursor       = hcur_arrow;
    wc.hbrBackground = g_br_face;
    wc.lpszClassName = u"YlImeMenuClass";
    RegisterClassW(&wc);

    RECT wa;
    yl_get_work_area(&wa);
    int bx = wa.right - BAR_W - 8;
    int by = wa.bottom - BAR_H - 6;
    if (bx < 8) bx = 8;
    if (by < 8) by = 8;

    g_hwnd_bar  = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, u"YlImeBarClass", u"YLIME",
                                  WS_POPUP | WS_VISIBLE, bx, by, BAR_W, BAR_H,
                                  (HWND)0, (HMENU)0, g_hinst, (void *)0);
    g_hwnd_cand = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, u"YlImeCandClass", u"YLIMECAND",
                                  WS_POPUP, 40, 80, g_cand_w, CAND_H,
                                  (HWND)0, (HMENU)0, g_hinst, (void *)0);
    g_hwnd_menu = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, u"YlImeMenuClass", u"YLIMEMENU",
                                  WS_POPUP, 40, 80, MENU_W, MENU_H,
                                  (HWND)0, (HMENU)0, g_hinst, (void *)0);

    if (g_shm) {
        g_shm->hwnd_ime  = (uint32_t)(uintptr_t)g_hwnd_bar;
        g_shm->hwnd_cand = (uint32_t)(uintptr_t)g_hwnd_cand;
        g_shm->hwnd_menu = (uint32_t)(uintptr_t)g_hwnd_menu;
        g_shm->ime_tid   = g_ime_tid;
    }

    /* Load global hook DLL and install keyboard hook */
    BOOL hook_ok = 0;
    if (g_shm && g_hwnd_bar) {
        HMODULE hhk_dll = LoadLibraryW(u"YLIMEHK.DLL");
        if (hhk_dll) {
            g_pInstallHook = (PFN_YlImeInstallHook)GetProcAddress(hhk_dll, "YlImeInstallHook");
            g_pRemoveHook  = (PFN_YlImeRemoveHook)GetProcAddress(hhk_dll, "YlImeRemoveHook");
            g_pCommitWide  = (PFN_YlImeCommitWide)GetProcAddress(hhk_dll, "YlImeCommitWide");
            if (g_pInstallHook && g_pCommitWide && g_pInstallHook(g_hwnd_bar)) hook_ok = 1;
        }
    }

    if (hook_ok) {
        yl_tray_sync(0);
        SetTimer(g_hwnd_bar, 1u, 15000u, (void *)0);
        if (!g_tray_added) SetTimer(g_hwnd_bar, 2u, 500u, (void *)0);
        MSG msg;
        while (GetMessageW(&msg, (HWND)0, 0u, 0u) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        KillTimer(g_hwnd_bar, 1u);
        KillTimer(g_hwnd_bar, 2u);
    }

    yl_menu_close();
    yl_tray_sync(1);
    if (g_usr_dirty) { g_usr_dirty = 0; yl_usr_save(); }
    if (g_pRemoveHook) g_pRemoveHook();
    if (g_hwnd_menu) DestroyWindow(g_hwnd_menu);
    if (g_hwnd_cand) DestroyWindow(g_hwnd_cand);
    if (g_hwnd_bar)  DestroyWindow(g_hwnd_bar);
    if (g_ico_chip)  DestroyIcon(g_ico_chip);
    if (g_ico_cn)    DestroyIcon(g_ico_cn);
    if (g_ico_en)    DestroyIcon(g_ico_en);
    if (g_font_cn12)  DeleteObject(g_font_cn12);
    if (g_font_han16) DeleteObject(g_font_han16);
    if (g_font_ui12)  DeleteObject(g_font_ui12);
    if (g_font_py)    DeleteObject(g_font_py);
    if (g_br_face)    DeleteObject(g_br_face);
    if (g_br_white)   DeleteObject(g_br_white);
    if (g_br_shadow)  DeleteObject(g_br_shadow);
    if (g_br_black)   DeleteObject(g_br_black);
    if (g_br_down)    DeleteObject(g_br_down);
    if (g_br_navy)    DeleteObject(g_br_navy);
    if (g_shm) UnmapViewOfFile(g_shm);
    if (g_hmap) CloseHandle(g_hmap);
    CloseHandle(hmtx);
    ExitProcess(0u);
}
