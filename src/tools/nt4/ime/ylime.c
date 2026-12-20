/*
 * ylime.c - Freestanding NT 4.0 MIPS Smart Pinyin IME (YLIME.EXE)
 *
 * Strict freestanding C (-mips3 -mabi=32, no libgcc, no struct assignment,
 * no 64-bit/unaligned MIPS ops). Smart Pinyin only (per user decision).
 */
#include <stdint.h>
#include "ylime_shared.h"
#include "ylime_dict_generated.h"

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
    UINT      style;
    void     *lpfnWndProc;
    int       cbClsExtra;
    int       cbWndExtra;
    HINSTANCE hInstance;
    HICON     hIcon;
    HCURSOR   hCursor;
    HBRUSH    hbrBackground;
    const WCHAR *lpszMenuName;
    const WCHAR *lpszClassName;
} WNDCLASSW;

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
#define SWP_NOACTIVATE       0x0010u
#define SWP_SHOWWINDOW       0x0040u
#define HWND_TOPMOST         ((HWND)(uintptr_t)0xFFFFFFFFu)

#define WM_DESTROY           0x0002u
#define WM_PAINT             0x000Fu
#define WM_CLOSE             0x0010u
#define WM_MOUSEACTIVATE     0x0021u
#define WM_COMMAND           0x0111u
#define WM_TIMER             0x0113u
#define WM_LBUTTONDOWN       0x0201u
#define WM_LBUTTONUP         0x0202u
#define WM_MOUSEMOVE         0x0200u
#define WM_RBUTTONUP         0x0205u
#define MA_NOACTIVATE        3

#define COLOR_3DFACE         15
#define EDGE_RAISED          0x0005u
#define EDGE_SUNKEN          0x000Au
#define BF_RECT              0x000Fu
#define TRANSPARENT          1
#define DT_LEFT              0x0000u
#define DT_CENTER            0x0001u
#define DT_VCENTER           0x0004u
#define DT_SINGLELINE        0x0020u
#define SM_CXSCREEN          0
#define SM_CYSCREEN          1
#define TPM_LEFTALIGN        0x0000u
#define TPM_BOTTOMALIGN      0x0020u
#define TPM_RIGHTBUTTON      0x0002u
#define MF_STRING            0x0000u

#define IDM_TOGGLE           1001u
#define IDM_EXIT             1002u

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
extern void    ExitProcess(UINT uExitCode);

extern WORD    RegisterClassW(const WNDCLASSW *lpWndClass);
extern HWND    CreateWindowExW(DWORD dwExStyle, const WCHAR *lpClassName, const WCHAR *lpWindowName,
                               DWORD dwStyle, int X, int Y, int nWidth, int nHeight,
                               HWND hWndParent, HMENU hMenu, HINSTANCE hInstance, void *lpParam);
extern BOOL    ShowWindow(HWND hWnd, int nCmdShow);
extern BOOL    SetWindowPos(HWND hWnd, HWND hWndInsertAfter, int X, int Y, int cx, int cy, UINT uFlags);
extern BOOL    InvalidateRect(HWND hWnd, const RECT *lpRect, BOOL bErase);
extern BOOL    GetClientRect(HWND hWnd, RECT *lpRect);
extern BOOL    GetWindowRect(HWND hWnd, RECT *lpRect);
extern BOOL    GetCursorPos(POINT *lpPoint);
extern HWND    SetCapture(HWND hWnd);
extern BOOL    ReleaseCapture(void);
extern int     GetSystemMetrics(int nIndex);
extern HDC     BeginPaint(HWND hWnd, PAINTSTRUCT *lpPaint);
extern BOOL    EndPaint(HWND hWnd, const PAINTSTRUCT *lpPaint);
extern BOOL    DrawEdge(HDC hdc, RECT *qrc, UINT edge, UINT grfFlags);
extern int     FillRect(HDC hDC, const RECT *lprc, HBRUSH hbr);
extern int     DrawTextW(HDC hdc, const WCHAR *lpchText, int cchText, RECT *lprc, UINT format);
extern HBRUSH  GetSysColorBrush(int nIndex);
extern HCURSOR LoadCursorW(HINSTANCE hInst, const WCHAR *lpCursorName);
extern HMENU   CreatePopupMenu(void);
extern BOOL    AppendMenuW(HMENU hMenu, UINT uFlags, UINT uIDNewItem, const WCHAR *lpNewItem);
extern BOOL    TrackPopupMenu(HMENU hMenu, UINT uFlags, int x, int y, int nReserved, HWND hWnd, const RECT *prcRect);
extern BOOL    DestroyMenu(HMENU hMenu);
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
static HFONT     g_font      = (HFONT)0;
static HBRUSH    g_br_cand   = (HBRUSH)0;
static HBRUSH    g_br_sel    = (HBRUSH)0;
static HANDLE    g_hmap      = (HANDLE)0;
static YlImeShm *g_shm       = (YlImeShm *)0;

/* Drag state for floating status bar */
static int g_dragging = 0;
static int g_drag_dx  = 0;
static int g_drag_dy  = 0;

/* Smart Pinyin composition & candidate state */
#define MAX_PY_LEN   24u
#define MAX_CANDS    128u
#define PAGE_SIZE    5u

typedef struct {
    WCHAR text[12];
    WORD  len;
} YlCand;

static char   g_py[MAX_PY_LEN + 2u];
static DWORD  g_py_len   = 0u;
static DWORD  g_comp_hwnd = 0u; /* ZH-R7: bind active composition to originating window */
static YlCand g_cands[MAX_CANDS];
static DWORD  g_cand_cnt = 0u;
static DWORD  g_page     = 0u;
static int    g_quote_dbl_open = 0;
static int    g_quote_sgl_open = 0;
static int    g_usr_dirty = 0;  /* ZH-R4: defer disk flush out of synchronous hook path */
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
        static const WCHAR k_def[] = u"C:\\WINNT\\ylime_usr.dat";
        DWORD i = 0u;
        while (k_def[i]) { out[i] = k_def[i]; ++i; }
        out[i] = 0u;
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
    if (!py[0] || len == 0u || len > 7u) return;
    for (DWORD i = 0u; i < g_usr_cnt; ++i) {
        if (yl_streq(g_usr[i].py, py) && g_usr[i].len == len) {
            int same = 1;
            for (WORD k = 0u; k < len; ++k) if (g_usr[i].text[k] != txt[k]) { same = 0; break; }
            if (same) {
                if (g_usr[i].freq < 60000u) g_usr[i].freq++;
                /* Bubble toward front */
                while (i > 0u && g_usr[i].freq > g_usr[i - 1u].freq) {
                    YlUsrEntry tmp;
                    BYTE *a = (BYTE *)&g_usr[i], *b = (BYTE *)&g_usr[i - 1u], *t = (BYTE *)&tmp;
                    for (DWORD k = 0u; k < (DWORD)sizeof(YlUsrEntry); ++k) { t[k] = a[k]; a[k] = b[k]; b[k] = t[k]; }
                    i--;
                }
                g_usr_dirty = 1;
                return;
            }
        }
    }
    DWORD slot = (g_usr_cnt < MAX_USR_ITEMS) ? g_usr_cnt++ : (MAX_USR_ITEMS - 1u);
    yl_zero(&g_usr[slot], (DWORD)sizeof(YlUsrEntry));
    DWORD pi = 0u;
    while (py[pi] && pi < 15u) { g_usr[slot].py[pi] = py[pi]; ++pi; }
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

    /* 1. User-learned frequency entries matching exact Pinyin */
    for (DWORD i = 0u; i < g_usr_cnt && g_cand_cnt < MAX_CANDS; ++i) {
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
        } else if (cmp < 0) hi = mid - 1;
        else lo = mid + 1;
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

static void yl_sync_cand_window(void)
{
    if (!g_shm) return;
    if (g_py_len == 0u) {
        g_shm->flags &= ~YLIME_FLAG_COMPOSING;
        g_shm->comp_len = 0u;
        g_shm->comp_w[0] = 0u;
        ShowWindow(g_hwnd_cand, SW_HIDE);
        return;
    }
    g_shm->flags |= YLIME_FLAG_COMPOSING;
    for (DWORD i = 0u; i < g_py_len && i < 63u; ++i) g_shm->comp_w[i] = (WCHAR)(BYTE)g_py[i];
    g_shm->comp_w[g_py_len] = 0u;
    g_shm->comp_len = g_py_len;

    int sx = GetSystemMetrics(SM_CXSCREEN);
    int sy = GetSystemMetrics(SM_CYSCREEN);
    int cw = 320, ch = 48;
    int x = g_shm->caret_x;
    int y = g_shm->caret_y;
    if (x < 8) x = 40;
    if (y < 8) y = 80;
    if (x + cw > sx - 8) x = sx - cw - 8;
    if (y + ch > sy - 36) y = y - ch - 28;
    if (y < 8) y = 8;

    SetWindowPos(g_hwnd_cand, HWND_TOPMOST, x, y, cw, ch, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(g_hwnd_cand, (const RECT *)0, 1);
}

static DWORD yl_commit_text_to(HWND target, const WCHAR *txt, DWORD len)
{
    if (!g_pCommitWide || !target || len == 0u) return 0u;
    return g_pCommitWide(target, txt, len);
}

static void yl_commit_cand(DWORD idx)
{
    if (idx >= g_cand_cnt) return;
    /* ZH-R7: Commit strictly to the composition-bound window g_comp_hwnd (never re-read shared target_hwnd).
     * If 0 chars posted, retain composition for retry; if partial (>0), clear composition to prevent duplicate prefix! */
    HWND target = (HWND)(uintptr_t)(g_comp_hwnd ? g_comp_hwnd : (g_shm ? g_shm->target_hwnd : 0u));
    DWORD sent = yl_commit_text_to(target, g_cands[idx].text, (DWORD)g_cands[idx].len);
    if (sent == 0u) return;
    if (sent == (DWORD)g_cands[idx].len) {
        yl_usr_record(g_py, g_cands[idx].text, g_cands[idx].len);
        if (g_partial_warn) {
            g_partial_warn = 0;
            InvalidateRect(g_hwnd_bar, (const RECT *)0, 1);
        }
    } else {
        g_partial_warn = 1;
        InvalidateRect(g_hwnd_bar, (const RECT *)0, 1);
    }
    g_py_len = 0u;
    g_py[0] = '\0';
    g_comp_hwnd = 0u;
    g_cand_cnt = 0u;
    g_page = 0u;
    yl_sync_cand_window();
}

static void yl_cancel_comp(void)
{
    g_py_len = 0u;
    g_py[0] = '\0';
    g_comp_hwnd = 0u;
    g_cand_cnt = 0u;
    g_page = 0u;
    yl_sync_cand_window();
}

static int yl_handle_cn_punct(UINT vk, int shift_down)
{
    WCHAR out[2] = { 0u, 0u };
    DWORD n = 1u;
    if (vk == 0xBCu) out[0] = shift_down ? 0x300Au /* 《 */ : 0xFF0Cu /* ， */;
    else if (vk == 0xBEu) out[0] = shift_down ? 0x300Bu /* 》 */ : 0x3002u /* 。 */;
    else if (vk == 0xBAu) out[0] = shift_down ? 0xFF1Au /* ： */ : 0xFF1Bu /* ； */;
    else if (vk == 0xBFu) out[0] = shift_down ? 0xFF1Fu /* ？ */ : 0x3001u /* 、 */;
    else if (vk == 0xDCu) out[0] = 0x3001u /* 、 */;
    else if (vk == 0xDBu) out[0] = 0x3010u /* 【 */;
    else if (vk == 0xDDu) out[0] = 0x3011u /* 】 */;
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
        InvalidateRect(g_hwnd_bar, (const RECT *)0, 1);
    }
    return (psent != 0u) ? 1 : 0;
}

static LRESULT yl_on_ime_key(UINT vk, UINT kflags)
{
    int shift_down = ((kflags & 1u) != 0u) ? 1 : 0;
    int ctrl_down  = ((kflags & 2u) != 0u) ? 1 : 0;
    if (g_partial_warn) {
        g_partial_warn = 0;
        InvalidateRect(g_hwnd_bar, (const RECT *)0, 1);
    }

    /* Ctrl+Space: toggle Chinese / English */
    if (ctrl_down && !shift_down && vk == 0x20u) {
        if (g_shm) g_shm->flags ^= YLIME_FLAG_OPEN;
        yl_cancel_comp();
        InvalidateRect(g_hwnd_bar, (const RECT *)0, 1);
        return 1;
    }
    /* Shift+Space: toggle Full / Half width */
    if (shift_down && !ctrl_down && vk == 0x20u) {
        if (g_shm) g_shm->flags ^= YLIME_FLAG_FULLWIDTH;
        InvalidateRect(g_hwnd_bar, (const RECT *)0, 1);
        return 1;
    }
    /* Ctrl+. : toggle Chinese / English punctuation */
    if (ctrl_down && !shift_down && vk == 0xBEu) {
        if (g_shm) g_shm->flags ^= YLIME_FLAG_CN_PUNCT;
        InvalidateRect(g_hwnd_bar, (const RECT *)0, 1);
        return 1;
    }

    if (!g_shm || (g_shm->flags & YLIME_FLAG_OPEN) == 0u) return 0;

    /* ZH-R7: If focus moved to another window mid-composition, cancel stale composition first */
    if (g_py_len > 0u && g_comp_hwnd != 0u && g_shm->target_hwnd != g_comp_hwnd) {
        yl_cancel_comp();
    }

    /* Letter a-z */
    if (vk >= 'A' && vk <= 'Z') {
        if (g_py_len == 0u) g_comp_hwnd = g_shm->target_hwnd;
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
        if (vk == 0x0Du /* RETURN: commit raw English letters */) {
            WCHAR raw[MAX_PY_LEN + 2u];
            for (DWORD i = 0u; i < g_py_len; ++i) raw[i] = (WCHAR)(BYTE)g_py[i];
            HWND target = (HWND)(uintptr_t)(g_comp_hwnd ? g_comp_hwnd : g_shm->target_hwnd);
            DWORD rsent = yl_commit_text_to(target, raw, g_py_len);
            if (rsent != 0u) {
                if (rsent != g_py_len) {
                    g_partial_warn = 1;
                    InvalidateRect(g_hwnd_bar, (const RECT *)0, 1);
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
            if (idx < g_cand_cnt) {
                yl_commit_cand(idx);
                return 1;
            }
            return 1;
        }
        if (vk == 0xBDu /* - */ || vk == 0xBCu /* , */ || vk == 0x21u /* PGUP */) {
            if (g_page > 0u) {
                g_page--;
                InvalidateRect(g_hwnd_cand, (const RECT *)0, 1);
            }
            return 1;
        }
        if (vk == 0xBBu /* = */ || vk == 0xBEu /* . */ || vk == 0x22u /* PGDN */) {
            if ((g_page + 1u) * PAGE_SIZE < g_cand_cnt) {
                g_page++;
                InvalidateRect(g_hwnd_cand, (const RECT *)0, 1);
            }
            return 1;
        }
        return 1;
    }

    /* Idle Chinese punctuation */
    if ((g_shm->flags & YLIME_FLAG_CN_PUNCT) != 0u) {
        return yl_handle_cn_punct(vk, shift_down) ? 1 : 0;
    }
    return 0;
}

static LRESULT yl_bar_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_YLIME_KEY) {
        return yl_on_ime_key((UINT)wp, (UINT)lp);
    }
    if (msg == WM_YLIME_SYNC) {
        InvalidateRect(hwnd, (const RECT *)0, 1);
        return 0;
    }
    if (msg == WM_TIMER && wp == 1u) {
        if (g_usr_dirty) { g_usr_dirty = 0; yl_usr_save(); }
        if (g_partial_warn) { g_partial_warn = 0; InvalidateRect(hwnd, (const RECT *)0, 1); }
        return 0;
    }
    if (msg == WM_MOUSEACTIVATE) {
        return MA_NOACTIVATE;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect(hdc, &rc, GetSysColorBrush(COLOR_3DFACE));
        DrawEdge(hdc, &rc, EDGE_RAISED, BF_RECT);

        HGDIOBJ oldf = SelectObject(hdc, g_font);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, 0x00000000u);

        int is_cn = (g_shm && (g_shm->flags & YLIME_FLAG_OPEN)) ? 1 : 0;
        int is_fw = (g_shm && (g_shm->flags & YLIME_FLAG_FULLWIDTH)) ? 1 : 0;
        int is_cp = (g_shm && (g_shm->flags & YLIME_FLAG_CN_PUNCT)) ? 1 : 0;

        RECT r0 = { 4, 3, 54, 23 };
        RECT r1 = { 56, 3, 82, 23 };
        RECT r2 = { 84, 3, 110, 23 };
        RECT r3 = { 112, 3, 138, 23 };

        SetTextColor(hdc, g_partial_warn ? 0x000000A0u : 0x00000000u);
        DrawTextW(hdc, g_partial_warn ? u"未全" : u"拼音", -1, &r0, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SetTextColor(hdc, 0x00000000u);
        DrawEdge(hdc, &r1, is_cn ? EDGE_SUNKEN : EDGE_RAISED, BF_RECT);
        DrawTextW(hdc, is_cn ? u"中" : u"英", -1, &r1, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        DrawEdge(hdc, &r2, is_fw ? EDGE_SUNKEN : EDGE_RAISED, BF_RECT);
        DrawTextW(hdc, is_fw ? u"全" : u"半", -1, &r2, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        DrawEdge(hdc, &r3, is_cp ? EDGE_SUNKEN : EDGE_RAISED, BF_RECT);
        DrawTextW(hdc, is_cp ? u"。" : u".", -1, &r3, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        SelectObject(hdc, oldf);
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_LBUTTONDOWN) {
        int x = (int)(int16_t)(lp & 0xFFFF);
        if (x >= 56 && x <= 82) {
            if (g_shm) g_shm->flags ^= YLIME_FLAG_OPEN;
            yl_cancel_comp();
            InvalidateRect(hwnd, (const RECT *)0, 1);
            return 0;
        }
        if (x >= 84 && x <= 110) {
            if (g_shm) g_shm->flags ^= YLIME_FLAG_FULLWIDTH;
            InvalidateRect(hwnd, (const RECT *)0, 1);
            return 0;
        }
        if (x >= 112 && x <= 138) {
            if (g_shm) g_shm->flags ^= YLIME_FLAG_CN_PUNCT;
            InvalidateRect(hwnd, (const RECT *)0, 1);
            return 0;
        }
        POINT pt; RECT rc;
        GetCursorPos(&pt); GetWindowRect(hwnd, &rc);
        g_dragging = 1;
        g_drag_dx = pt.x - rc.left;
        g_drag_dy = pt.y - rc.top;
        SetCapture(hwnd);
        return 0;
    }
    if (msg == WM_MOUSEMOVE && g_dragging) {
        POINT pt; GetCursorPos(&pt);
        SetWindowPos(hwnd, HWND_TOPMOST, pt.x - g_drag_dx, pt.y - g_drag_dy, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        return 0;
    }
    if (msg == WM_LBUTTONUP && g_dragging) {
        g_dragging = 0;
        ReleaseCapture();
        return 0;
    }
    if (msg == WM_RBUTTONUP) {
        POINT pt; GetCursorPos(&pt);
        HMENU hm = CreatePopupMenu();
        if (hm) {
            AppendMenuW(hm, MF_STRING, IDM_TOGGLE, u"中/英切换 (Ctrl+Space)");
            AppendMenuW(hm, MF_STRING, IDM_EXIT,   u"退出智能拼音");
            TrackPopupMenu(hm, TPM_LEFTALIGN | TPM_BOTTOMALIGN | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, (const RECT *)0);
            DestroyMenu(hm);
        }
        return 0;
    }
    if (msg == WM_COMMAND) {
        UINT id = (UINT)(wp & 0xFFFFu);
        if (id == IDM_TOGGLE) {
            if (g_shm) g_shm->flags ^= YLIME_FLAG_OPEN;
            yl_cancel_comp();
            InvalidateRect(hwnd, (const RECT *)0, 1);
        } else if (id == IDM_EXIT) {
            DestroyWindow(hwnd);
        }
        return 0;
    }
    if (msg == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static LRESULT yl_cand_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect(hdc, &rc, g_br_cand);
        DrawEdge(hdc, &rc, EDGE_RAISED, BF_RECT);

        HGDIOBJ oldf = SelectObject(hdc, g_font);
        SetBkMode(hdc, TRANSPARENT);

        /* Top line: Pinyin composition + page arrows */
        WCHAR top[64];
        DWORD ti = 0u;
        for (DWORD i = 0u; i < g_py_len && ti < 48u; ++i) top[ti++] = (WCHAR)(BYTE)g_py[i];
        if (g_page > 0u) { top[ti++] = ' '; top[ti++] = '<'; }
        if ((g_page + 1u) * PAGE_SIZE < g_cand_cnt) { top[ti++] = ' '; top[ti++] = '>'; }
        top[ti] = 0u;
        SetTextColor(hdc, 0x00800000u); /* dark blue */
        RECT rt = { 6, 4, rc.right - 6, 22 };
        DrawTextW(hdc, top, -1, &rt, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        /* Bottom line: 1..5 numbered candidates */
        WCHAR line[128];
        DWORD li = 0u;
        DWORD base = g_page * PAGE_SIZE;
        for (DWORD i = 0u; i < PAGE_SIZE && base + i < g_cand_cnt && li < 110u; ++i) {
            if (i > 0u) { line[li++] = ' '; line[li++] = ' '; }
            line[li++] = (WCHAR)('1' + i);
            line[li++] = '.';
            const YlCand *c = &g_cands[base + i];
            for (WORD k = 0u; k < c->len && li < 126u; ++k) line[li++] = c->text[k];
        }
        line[li] = 0u;
        SetTextColor(hdc, 0x00000000u);
        RECT rb = { 6, 24, rc.right - 6, 44 };
        DrawTextW(hdc, line, -1, &rb, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        SelectObject(hdc, oldf);
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void mainCRTStartup(void)
{
    g_hinst = (HINSTANCE)GetModuleHandleW((const WCHAR *)0);
    HANDLE hmtx = CreateMutexW((void *)0, 1, u"YLIME_SINGLETON_MUTEX");
    if (!hmtx || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (hmtx) CloseHandle(hmtx);
        ExitProcess(0u);
    }

    /* Create shared memory block */
    g_hmap = CreateFileMappingW(INVALID_HANDLE_VALUE, (void *)0, PAGE_READWRITE, 0u, (DWORD)sizeof(YlImeShm), u"YLIME_SHM");
    if (g_hmap) {
        g_shm = (YlImeShm *)MapViewOfFile(g_hmap, FILE_MAP_ALL_ACCESS, 0u, 0u, (DWORD)sizeof(YlImeShm));
        if (g_shm) {
            yl_zero(g_shm, (DWORD)sizeof(YlImeShm));
            g_shm->magic   = YLIME_SHM_MAGIC;
            g_shm->version = YLIME_SHM_VERSION;
            g_shm->flags   = YLIME_FLAG_CN_PUNCT; /* starts in English mode, Ctrl+Space switches to Chinese */
        }
    }

    yl_usr_load();

    g_font    = CreateFontW(-13, 0, 0, 0, 400, 0u, 0u, 0u, 134u /* GB2312_CHARSET */, 0u, 0u, 0u, 0u, u"SimSun");
    g_br_cand = CreateSolidBrush(0x00F8FFFFu); /* light cream */
    g_br_sel  = CreateSolidBrush(0x00C08000u);

    WNDCLASSW wc;
    yl_zero(&wc, (DWORD)sizeof(wc));
    wc.lpfnWndProc   = (void *)yl_bar_wndproc;
    wc.hInstance     = g_hinst;
    wc.hCursor       = LoadCursorW((HINSTANCE)0, (const WCHAR *)(uintptr_t)32512u);
    wc.hbrBackground = GetSysColorBrush(COLOR_3DFACE);
    wc.lpszClassName = u"YlImeBarClass";
    RegisterClassW(&wc);

    yl_zero(&wc, (DWORD)sizeof(wc));
    wc.lpfnWndProc   = (void *)yl_cand_wndproc;
    wc.hInstance     = g_hinst;
    wc.hCursor       = LoadCursorW((HINSTANCE)0, (const WCHAR *)(uintptr_t)32512u);
    wc.hbrBackground = g_br_cand;
    wc.lpszClassName = u"YlImeCandClass";
    RegisterClassW(&wc);

    int sx = GetSystemMetrics(SM_CXSCREEN);
    int sy = GetSystemMetrics(SM_CYSCREEN);
    g_hwnd_bar = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, u"YlImeBarClass", u"YLIME",
                                 WS_POPUP | WS_VISIBLE, sx - 152, sy - 60, 144, 26,
                                 (HWND)0, (HMENU)0, g_hinst, (void *)0);
    g_hwnd_cand = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, u"YlImeCandClass", u"YLIMECAND",
                                  WS_POPUP, 40, 80, 320, 48,
                                  (HWND)0, (HMENU)0, g_hinst, (void *)0);

    if (g_shm) {
        g_shm->hwnd_ime  = (uint32_t)(uintptr_t)g_hwnd_bar;
        g_shm->hwnd_cand = (uint32_t)(uintptr_t)g_hwnd_cand;
    }

    /* Load global hook DLL and install keyboard hook (ZH-R4: fail cleanly if SHM/DLL/hook unavailable) */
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
        SetTimer(g_hwnd_bar, 1u, 15000u, (void *)0);
        MSG msg;
        while (GetMessageW(&msg, (HWND)0, 0u, 0u) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        KillTimer(g_hwnd_bar, 1u);
    }

    if (g_usr_dirty) { g_usr_dirty = 0; yl_usr_save(); }
    if (g_pRemoveHook) g_pRemoveHook();
    if (g_hwnd_bar) DestroyWindow(g_hwnd_bar);
    if (g_hwnd_cand) DestroyWindow(g_hwnd_cand);
    if (g_font) DeleteObject(g_font);
    if (g_br_cand) DeleteObject(g_br_cand);
    if (g_br_sel) DeleteObject(g_br_sel);
    if (g_shm) UnmapViewOfFile(g_shm);
    if (g_hmap) CloseHandle(g_hmap);
    CloseHandle(hmtx);
    ExitProcess(0u);
}
