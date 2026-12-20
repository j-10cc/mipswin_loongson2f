/*
 * ylimehk.c - Freestanding NT 4.0 MIPS global keyboard hook DLL for YLIME Smart Pinyin IME
 *
 * Strict freestanding C (-mips3 -mabi=32, no libgcc, no struct assignment,
 * no 64-bit/unaligned MIPS ops). Size < 16 KB.
 */
#include <stdint.h>
#include "ylime_shared.h"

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
typedef void    *HWND;
typedef void    *HHOOK;

typedef struct { LONG x; LONG y; } POINT;
typedef struct { LONG left; LONG top; LONG right; LONG bottom; } RECT;

#define DLL_PROCESS_ATTACH 1u
#define DLL_PROCESS_DETACH 0u
#define WH_KEYBOARD        2
#define HC_ACTION          0
#define FILE_MAP_ALL_ACCESS 0x000F001Fu
#define WM_CHAR            0x0102u
#define WM_IME_COMPOSITION 0x010Fu
#define GCS_RESULTSTR      0x0800u
#define VK_SHIFT           0x10u
#define VK_CONTROL         0x11u
#define VK_MENU            0x12u
#define VK_CAPITAL         0x14u
#define VK_SPACE           0x20u
#define VK_NUMLOCK         0x90u
#define VK_OEM_PERIOD      0xBEu

/* Imports resolved via ylimehk.json */
extern HANDLE  OpenFileMappingW(DWORD dwDesiredAccess, BOOL bInheritHandle, const WCHAR *lpName);
extern void   *MapViewOfFile(HANDLE hFileMappingObject, DWORD dwDesiredAccess, DWORD dwFileOffsetHigh, DWORD dwFileOffsetLow, DWORD dwNumberOfBytesToMap);
extern BOOL    UnmapViewOfFile(const void *lpBaseAddress);
extern BOOL    CloseHandle(HANDLE hObject);
extern DWORD   GetCurrentThreadId(void);
extern int     WideCharToMultiByte(UINT CodePage, DWORD dwFlags, const WCHAR *lpWideCharStr, int cchWideChar, char *lpMultiByteStr, int cbMultiByte, const char *lpDefaultChar, BOOL *lpUsedDefaultChar);

extern HHOOK   SetWindowsHookExW(int idHook, void *lpfn, HINSTANCE hmod, DWORD dwThreadId);
extern BOOL    UnhookWindowsHookEx(HHOOK hhk);
extern LRESULT CallNextHookEx(HHOOK hhk, int nCode, WPARAM wParam, LPARAM lParam);
extern HWND    GetFocus(void);
extern HWND    GetForegroundWindow(void);
extern BOOL    GetCaretPos(POINT *lpPoint);
extern BOOL    ClientToScreen(HWND hWnd, POINT *lpPoint);
extern BOOL    GetWindowRect(HWND hWnd, RECT *lpRect);
extern BOOL    IsWindow(HWND hWnd);
extern BOOL    IsWindowUnicode(HWND hWnd);
extern int16_t GetKeyState(int nVirtKey);
extern LRESULT SendMessageTimeoutW(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam, UINT fuFlags, UINT uTimeout, DWORD *lpdwResult);
extern BOOL    PostMessageW(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
extern BOOL    PostMessageA(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);

static HINSTANCE g_hinst = (HINSTANCE)0;
static HHOOK     g_hhk   = (HHOOK)0;
static HANDLE    g_hmap  = (HANDLE)0;
static YlImeShm *g_shm   = (YlImeShm *)0;

static YlImeShm *yl_get_shm(void)
{
    if (g_shm) return g_shm;
    g_hmap = OpenFileMappingW(FILE_MAP_ALL_ACCESS, 0, u"YLIME_SHM");
    if (!g_hmap) return (YlImeShm *)0;
    g_shm = (YlImeShm *)MapViewOfFile(g_hmap, FILE_MAP_ALL_ACCESS, 0u, 0u, (DWORD)sizeof(YlImeShm));
    if (!g_shm) {
        CloseHandle(g_hmap);
        g_hmap = (HANDLE)0;
        return (YlImeShm *)0;
    }
    if (g_shm->magic != YLIME_SHM_MAGIC) {
        UnmapViewOfFile(g_shm);
        CloseHandle(g_hmap);
        g_shm = (YlImeShm *)0;
        g_hmap = (HANDLE)0;
        return (YlImeShm *)0;
    }
    return g_shm;
}

static void yl_update_target_caret(YlImeShm *shm)
{
    HWND hw = GetFocus();
    if (!hw) hw = GetForegroundWindow();
    if (!hw) return;
    if ((uint32_t)(uintptr_t)hw == shm->hwnd_ime || (uint32_t)(uintptr_t)hw == shm->hwnd_cand)
        return;

    shm->target_hwnd = (uint32_t)(uintptr_t)hw;
    shm->target_tid  = GetCurrentThreadId();
    shm->target_is_unicode = IsWindowUnicode(hw) ? 1u : 0u;

    /* Prefer external IMM32 client caret position if active for this window */
    if (shm->imm_active && shm->imm_hwnd == shm->target_hwnd &&
        (shm->imm_caret_x != 0 || shm->imm_caret_y != 0)) {
        POINT pt;
        pt.x = shm->imm_caret_x;
        pt.y = shm->imm_caret_y;
        ClientToScreen(hw, &pt);
        shm->caret_x = pt.x;
        shm->caret_y = pt.y + 20;
        return;
    }

    POINT pt;
    pt.x = 0; pt.y = 0;
    if (GetCaretPos(&pt) && (pt.x > 0 || pt.y > 0)) {
        ClientToScreen(hw, &pt);
        shm->caret_x = pt.x;
        shm->caret_y = pt.y + 20;
    } else {
        RECT rc;
        rc.left = 0; rc.top = 0; rc.right = 0; rc.bottom = 0;
        if (GetWindowRect(hw, &rc)) {
            shm->caret_x = rc.left + 24;
            shm->caret_y = rc.top + 48;
        }
    }
}

static int yl_is_intercept_vk(UINT vk, UINT flags, int shift_down, int ctrl_down, int alt_down,
                              int caps_on, int numlock_on)
{
    if (alt_down) return 0;
    /* ZH-R4: In English mode, ONLY intercept Ctrl+Space (toggle Chinese/English) so
     * Shift+Space and Ctrl+. remain 100% available to native editors and apps! */
    if (ctrl_down && !shift_down && vk == VK_SPACE) return 1;
    if ((flags & YLIME_FLAG_OPEN) == 0u) return 0;

    if (shift_down && !ctrl_down && vk == VK_SPACE) return 1;
    if (ctrl_down && !shift_down && vk == VK_OEM_PERIOD) return 1;
    if (ctrl_down) return 0;

    int composing = ((flags & YLIME_FLAG_COMPOSING) != 0u) ? 1 : 0;
    if (vk >= 'A' && vk <= 'Z') {
        if (composing) return 1;
        if (!shift_down && !caps_on) return 1; /* starts Pinyin composition */
        return ((flags & YLIME_FLAG_FULLWIDTH) != 0u) ? 1 : 0;
    }
    if (composing) {
        if (vk >= '1' && vk <= '9') return 1;
        if (vk == VK_SPACE || vk == 0x0Du /* RETURN */ || vk == 0x08u /* BACK */ ||
            vk == 0x1Bu /* ESC */ || vk == 0xBDu /* - */ || vk == 0xBBu /* = */ ||
            vk == 0xBCu /* , */ || vk == 0xBEu /* . */ ||
            vk == 0x21u /* PGUP */ || vk == 0x22u /* PGDN */) {
            return 1;
        }
        return 0;
    }
    if ((flags & YLIME_FLAG_CN_PUNCT) != 0u && yl_is_cn_punct_vk(vk, shift_down)) {
        return 1;
    }
    if ((flags & YLIME_FLAG_FULLWIDTH) != 0u &&
        yl_vk_to_fullwidth_ascii(vk, shift_down, caps_on, numlock_on) != 0u) {
        return 1;
    }
    return 0;
}

static LRESULT yl_kbd_proc(int nCode, WPARAM wParam, LPARAM lParam)
{
    if (nCode == HC_ACTION) {
        /* Bit 31 == 0 means key down; bit 31 == 1 means key up */
        int is_keyup = ((lParam & (LPARAM)0x80000000u) != 0) ? 1 : 0;
        YlImeShm *shm = yl_get_shm();
        if (shm && shm->hwnd_ime != 0u && IsWindow((HWND)(uintptr_t)shm->hwnd_ime)) {
            int shift_down = ((GetKeyState((int)VK_SHIFT) & (int16_t)0x8000) != 0) ? 1 : 0;
            int ctrl_down  = ((GetKeyState((int)VK_CONTROL) & (int16_t)0x8000) != 0) ? 1 : 0;
            int alt_down   = ((GetKeyState((int)VK_MENU) & (int16_t)0x8000) != 0) ? 1 : 0;
            int caps_on    = ((GetKeyState((int)VK_CAPITAL) & (int16_t)0x0001) != 0) ? 1 : 0;
            int numlock_on = ((GetKeyState((int)VK_NUMLOCK) & (int16_t)0x0001) != 0) ? 1 : 0;
            if (!is_keyup && yl_is_intercept_vk((UINT)wParam, shm->flags, shift_down, ctrl_down, alt_down,
                                                caps_on, numlock_on)) {
                yl_update_target_caret(shm);
                LPARAM kflags = (LPARAM)((shift_down ? YLIME_KFLAG_SHIFT : 0u) |
                                         (ctrl_down  ? YLIME_KFLAG_CTRL  : 0u) |
                                         (alt_down   ? YLIME_KFLAG_ALT   : 0u) |
                                         (caps_on    ? YLIME_KFLAG_CAPS  : 0u) |
                                         (numlock_on ? YLIME_KFLAG_NUMLOCK : 0u));
                DWORD handled = 0u;
                /* ZH-R4: Bounded 120ms timeout with SMTO_ABORTIFHUNG|SMTO_BLOCK; pass key through on timeout/hang */
                if (SendMessageTimeoutW((HWND)(uintptr_t)shm->hwnd_ime, WM_YLIME_KEY, wParam, kflags,
                                        0x0003u /* SMTO_BLOCK | SMTO_ABORTIFHUNG */, 120u, &handled) != 0 &&
                    handled != 0u) {
                    return 1;
                }
            }
        }
    }
    return CallNextHookEx(g_hhk, nCode, wParam, lParam);
}

BOOL YlImeInstallHook(HWND hwnd_ime)
{
    YlImeShm *shm = yl_get_shm();
    if (shm) shm->hwnd_ime = (uint32_t)(uintptr_t)hwnd_ime;
    if (g_hhk) return 1;
    g_hhk = SetWindowsHookExW(WH_KEYBOARD, (void *)yl_kbd_proc, g_hinst, 0u);
    return g_hhk ? 1 : 0;
}

void YlImeRemoveHook(void)
{
    if (g_hhk) {
        UnhookWindowsHookEx(g_hhk);
        g_hhk = (HHOOK)0;
    }
}

/* ZH-R7: Returns exact count of UTF-16 characters successfully posted (0..len) so caller
 * never duplicates an already-posted prefix on partial failure. */
DWORD YlImeCommitWide(HWND hwnd_target, const WCHAR *text, DWORD len)
{
    if (!hwnd_target || !text || len == 0u || !IsWindow(hwnd_target)) return 0u;
    YlImeShm *shm = yl_get_shm();

    /* Path 1: External IMM32-aware window -> deliver via shared memory + WM_IME_COMPOSITION */
    if (shm && shm->imm_active && shm->imm_hwnd == (uint32_t)(uintptr_t)hwnd_target) {
        DWORD n = (len < 63u) ? len : 63u;
        for (DWORD i = 0u; i < n; ++i) shm->result_w[i] = text[i];
        shm->result_w[n] = 0u;
        shm->result_len = n;
        shm->imm_seq++;
        return PostMessageW(hwnd_target, WM_IME_COMPOSITION, (WPARAM)text[0], (LPARAM)GCS_RESULTSTR) ? n : 0u;
    }

    /* Path 2: Native Unicode window (Notepad, YLPANEL, etc.) */
    if (IsWindowUnicode(hwnd_target)) {
        for (DWORD i = 0u; i < len; ++i) {
            if (!PostMessageW(hwnd_target, WM_CHAR, (WPARAM)text[i], 1)) return i;
        }
        return len;
    }

    /* Path 3: ANSI window -> convert UTF-16LE per character to CP936 bytes and post WM_CHAR.
     * ZH-R7: If lead byte (k == 0) succeeded and trail byte (k > 0) failed, set YLIME_COMMIT_PARTIAL_DBCS
     * so YLIME clears composition instead of keeping it and re-queueing a duplicate lead byte (D6 D6 D0). */
    for (DWORD i = 0u; i < len; ++i) {
        char mb[4];
        int bn = WideCharToMultiByte(936u, 0u, &text[i], 1, mb, 4, (const char *)0, (BOOL *)0);
        if (bn > 0) {
            for (int k = 0; k < bn; ++k) {
                if (!PostMessageA(hwnd_target, WM_CHAR, (WPARAM)(BYTE)mb[k], 1)) {
                    return (k > 0) ? (YLIME_COMMIT_PARTIAL_DBCS | i) : i;
                }
            }
        } else {
            if (!PostMessageW(hwnd_target, WM_CHAR, (WPARAM)text[i], 1)) return i;
        }
    }
    return len;
}

BOOL DllMain(HINSTANCE hinst, DWORD reason, void *reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_hinst = hinst;
    } else if (reason == DLL_PROCESS_DETACH) {
        if (g_shm) { UnmapViewOfFile(g_shm); g_shm = (YlImeShm *)0; }
        if (g_hmap) { CloseHandle(g_hmap); g_hmap = (HANDLE)0; }
    }
    return 1;
}
