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
#define WH_CBT             5
#define HC_ACTION          0
#define HCBT_MINMAX        1
#define HCBT_DESTROYWND    4
#define HCBT_ACTIVATE      5
#define HCBT_SETFOCUS      9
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
extern HINSTANCE GetModuleHandleW(const WCHAR *lpModuleName);
extern void   *GetProcAddress(HINSTANCE hModule, const char *lpProcName);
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

static HINSTANCE g_hinst   = (HINSTANCE)0;
static HHOOK     g_hhk     = (HHOOK)0;
static HHOOK     g_hhk_cbt = (HHOOK)0;
static HANDLE    g_hmap    = (HANDLE)0;
static YlImeShm *g_shm     = (YlImeShm *)0;

/* Runtime IAT workaround for English NT 4.0 SP1 SHELL32.DLL DBCS PIDL bug (FS_CreateID):
 * Steers SHELL32.DLL onto its native Unicode IDFOLDERW (SHID_FS_UNICODE) path for any
 * filename containing non-ASCII (>= 0x80) characters when ACP=936, without modifying
 * SHELL32.DLL on disk. Cleanly restored on DLL_PROCESS_DETACH. */
typedef BOOL (*YlVirtualProtectFn)(void *lpAddress, DWORD dwSize, DWORD flNewProtect, DWORD *lpflOldProtect);
static HINSTANCE  g_s32_mod       = (HINSTANCE)0;
static DWORD     *g_s32_slot      = (DWORD *)0;
static DWORD      g_s32_orig      = 0u;
static WORD       g_s32_mbtowc_lo = 0u;
static volatile uint32_t g_s32_state = 0u; /* 0=idle, 1=busy, 2=patched */

static int yl_ascii_ieq(const char *a, const char *b)
{
    if (!a || !b) return 0;
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + ('a' - 'A'));
        if (ca != cb) return 0;
        ++a; ++b;
    }
    return (*a == '\0' && *b == '\0') ? 1 : 0;
}

static int yl_ascii_eq(const char *a, const char *b)
{
    if (!a || !b) return 0;
    while (*a && *b) {
        if (*a != *b) return 0;
        ++a; ++b;
    }
    return (*a == '\0' && *b == '\0') ? 1 : 0;
}

static int yl_shell32_wctomb(UINT CodePage, DWORD dwFlags,
                             const WCHAR *lpWideCharStr, int cchWideChar,
                             char *lpMultiByteStr, int cbMultiByte,
                             const char *lpDefaultChar, BOOL *lpUsedDefaultChar)
{
    int ret = WideCharToMultiByte(CodePage, dwFlags, lpWideCharStr, cchWideChar,
                                  lpMultiByteStr, cbMultiByte, lpDefaultChar, lpUsedDefaultChar);
    /* English NT 4.0 SP1 SHELL32.DLL FS_CreateID uses a WideCharToMultiByte -> MultiByteToWideChar
     * -> lstrcmpW round-trip test to choose ANSI IDFOLDER vs Unicode IDFOLDERW (SHID_FS_UNICODE).
     * Its ANSI branch erroneously sizes cFileName using lstrlenW+1 instead of lstrlenA+1, causing
     * cAlternateFileName to overwrite the tail + NUL of any DBCS filename (ret > cchWideChar).
     * When we detect this exact round-trip call (followed immediately by MultiByteToWideChar IAT load)
     * on a DBCS string (ret > cchWideChar), force round-trip mismatch so SHELL32.DLL takes its
     * native, bug-free Unicode IDFOLDERW path. */
    if (CodePage == 0u && dwFlags == 0u && cchWideChar > 0 && cbMultiByte == 260 &&
        lpMultiByteStr && !lpDefaultChar && !lpUsedDefaultChar && ret > cchWideChar &&
        g_s32_mbtowc_lo != 0u) {
        const DWORD *ra = (const DWORD *)__builtin_return_address(0);
        if (ra) {
            for (int k = 0; k < 4; ++k) {
                DWORD insn = ra[k];
                if ((insn >> 26) == 0x23u /* lw */ && (insn & 0xFFFFu) == (DWORD)g_s32_mbtowc_lo) {
                    lpMultiByteStr[0] = '?';
                    lpMultiByteStr[1] = '\0';
                    return 2;
                }
            }
        }
    }
    return ret;
}

static DWORD *yl_find_shell32_wctomb_slot(HINSTANCE hmod, WORD *mbtowc_lo_out)
{
    const BYTE *base = (const BYTE *)hmod;
    if (!base || base[0] != 'M' || base[1] != 'Z') return (DWORD *)0;
    DWORD pe_off = *(const DWORD *)(base + 0x3Cu);
    if (pe_off < 0x40u || pe_off > 0x1000u || (pe_off & 3u) != 0u) return (DWORD *)0;
    const BYTE *pe = base + pe_off;
    if (pe[0] != 'P' || pe[1] != 'E' || pe[2] != 0u || pe[3] != 0u) return (DWORD *)0;
    WORD opt_sz = *(const WORD *)(pe + 20u);
    if (opt_sz < 112u) return (DWORD *)0;
    DWORD imp_rva = *(const DWORD *)(pe + 24u + 96u + 8u);
    if (imp_rva == 0u || (imp_rva & 3u) != 0u) return (DWORD *)0;

    DWORD *wctomb_slot = (DWORD *)0;
    WORD mb_lo = 0u;
    const DWORD *desc = (const DWORD *)(base + imp_rva);
    for (DWORD d = 0u; d < 128u; ++d, desc += 5u) {
        DWORD oft_rva  = desc[0];
        DWORD name_rva = desc[3];
        DWORD ft_rva   = desc[4];
        if (name_rva == 0u || ft_rva == 0u) break;
        const char *dll_name = (const char *)(base + name_rva);
        if (!yl_ascii_ieq(dll_name, "KERNEL32.dll")) continue;

        const DWORD *oft = (const DWORD *)(base + (oft_rva ? oft_rva : ft_rva));
        DWORD *ft = (DWORD *)(uintptr_t)(base + ft_rva);
        for (DWORD i = 0u; i < 1024u; ++i) {
            DWORD ent = oft[i];
            if (ent == 0u) break;
            if ((ent & 0x80000000u) != 0u) continue;
            const char *fn_name = (const char *)(base + ent + 2u);
            if (yl_ascii_eq(fn_name, "WideCharToMultiByte")) {
                wctomb_slot = &ft[i];
            } else if (yl_ascii_eq(fn_name, "MultiByteToWideChar")) {
                mb_lo = (WORD)(((uintptr_t)&ft[i]) & 0xFFFFu);
            }
        }
    }
    if (mbtowc_lo_out) *mbtowc_lo_out = mb_lo;
    return wctomb_slot;
}

static void yl_ensure_shell32_iat_patched(void)
{
    if (g_s32_state != 0u) return;
    HINSTANCE hmod = GetModuleHandleW(u"SHELL32.DLL");
    if (!hmod) return;
    g_s32_state = 1u;

    WORD mb_lo = 0u;
    DWORD *slot = yl_find_shell32_wctomb_slot(hmod, &mb_lo);
    HINSTANCE hk32 = GetModuleHandleW(u"KERNEL32.DLL");
    YlVirtualProtectFn pVP = hk32 ? (YlVirtualProtectFn)GetProcAddress(hk32, "VirtualProtect") : (YlVirtualProtectFn)0;
    if (slot && mb_lo != 0u && pVP) {
        DWORD cur = *slot;
        DWORD hook_fn = (DWORD)(uintptr_t)yl_shell32_wctomb;
        if (cur != 0u && cur != hook_fn) {
            DWORD old_prot = 0u, tmp_prot = 0u;
            if (pVP((void *)slot, 4u, 0x04u /* PAGE_READWRITE */, &old_prot)) {
                g_s32_mod       = hmod;
                g_s32_slot      = slot;
                g_s32_orig      = cur;
                g_s32_mbtowc_lo = mb_lo;
                *slot = hook_fn;
                (void)pVP((void *)slot, 4u, old_prot, &tmp_prot);
                g_s32_state = 2u;
                return;
            }
        }
    }
    g_s32_state = 0u;
}

static void yl_restore_shell32_iat(void)
{
    if (g_s32_state != 2u || !g_s32_slot || !g_s32_mod) return;
    if (GetModuleHandleW(u"SHELL32.DLL") == g_s32_mod &&
        *g_s32_slot == (DWORD)(uintptr_t)yl_shell32_wctomb) {
        HINSTANCE hk32 = GetModuleHandleW(u"KERNEL32.DLL");
        YlVirtualProtectFn pVP = hk32 ? (YlVirtualProtectFn)GetProcAddress(hk32, "VirtualProtect") : (YlVirtualProtectFn)0;
        if (pVP) {
            DWORD old_prot = 0u, tmp_prot = 0u;
            if (pVP((void *)g_s32_slot, 4u, 0x04u /* PAGE_READWRITE */, &old_prot)) {
                *g_s32_slot = g_s32_orig;
                (void)pVP((void *)g_s32_slot, 4u, old_prot, &tmp_prot);
            }
        }
    }
    g_s32_mod   = (HINSTANCE)0;
    g_s32_slot  = (DWORD *)0;
    g_s32_orig  = 0u;
    g_s32_state = 0u;
}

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
    if (g_shm->magic != YLIME_SHM_MAGIC || g_shm->version != YLIME_SHM_VERSION) {
        UnmapViewOfFile(g_shm);
        CloseHandle(g_hmap);
        g_shm = (YlImeShm *)0;
        g_hmap = (HANDLE)0;
        return (YlImeShm *)0;
    }
    return g_shm;
}

static int yl_is_ime_hwnd(const YlImeShm *shm, uint32_t hw)
{
    if (!shm || hw == 0u) return 0;
    return (hw == shm->hwnd_ime || hw == shm->hwnd_cand || hw == shm->hwnd_menu) ? 1 : 0;
}

static void yl_invalidate_comp_from_hook(YlImeShm *shm)
{
    if (!shm) return;
    if ((shm->flags & YLIME_FLAG_COMPOSING) != 0u && !shm->comp_invalidated) {
        shm->comp_invalidated = 1u;
        if (shm->hwnd_ime != 0u && IsWindow((HWND)(uintptr_t)shm->hwnd_ime)) {
            PostMessageW((HWND)(uintptr_t)shm->hwnd_ime, WM_YLIME_CANCEL, 0u, 0);
        }
    }
}

static void yl_update_target_caret(YlImeShm *shm)
{
    DWORD cur_tid = GetCurrentThreadId();
    if (cur_tid == shm->ime_tid) return;
    HWND fg  = GetForegroundWindow();
    HWND foc = GetFocus();
    HWND hw  = foc ? foc : fg;
    if (!hw) return;
    if (yl_is_ime_hwnd(shm, (uint32_t)(uintptr_t)hw) ||
        (fg && yl_is_ime_hwnd(shm, (uint32_t)(uintptr_t)fg))) {
        return;
    }

    shm->target_top_hwnd     = (uint32_t)(uintptr_t)(fg ? fg : hw);
    shm->target_hwnd         = (uint32_t)(uintptr_t)hw;
    shm->target_tid          = cur_tid;
    shm->target_is_unicode   = IsWindowUnicode(hw) ? 1u : 0u;
    shm->observed_fg_hwnd    = shm->target_top_hwnd;
    shm->observed_focus_hwnd = shm->target_hwnd;
    shm->observed_tid        = cur_tid;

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

/* ZH-R7: Synchronous WH_CBT observer immediately invalidates active composition whenever
 * another top-level window activates, another child control gains focus, or the target minimizes/closes. */
static LRESULT yl_cbt_proc(int nCode, WPARAM wParam, LPARAM lParam)
{
    if (g_s32_state == 0u && (nCode == HCBT_ACTIVATE || nCode == HCBT_SETFOCUS)) {
        yl_ensure_shell32_iat_patched();
    }
    YlImeShm *shm = yl_get_shm();
    if (shm && nCode >= 0) {
        DWORD cur_tid = GetCurrentThreadId();
        uint32_t hw = (uint32_t)(uintptr_t)wParam;
        if (nCode == HCBT_ACTIVATE) {
            if (hw != 0u && cur_tid != shm->ime_tid && !yl_is_ime_hwnd(shm, hw)) {
                shm->observed_fg_hwnd = hw;
                if (shm->comp_top_hwnd != 0u && hw != shm->comp_top_hwnd) {
                    yl_invalidate_comp_from_hook(shm);
                }
            }
        } else if (nCode == HCBT_SETFOCUS) {
            if (hw != 0u && cur_tid != shm->ime_tid && !yl_is_ime_hwnd(shm, hw)) {
                shm->observed_focus_hwnd = hw;
                shm->observed_tid = cur_tid;
                HWND fg = GetForegroundWindow();
                if (fg && !yl_is_ime_hwnd(shm, (uint32_t)(uintptr_t)fg)) {
                    shm->observed_fg_hwnd = (uint32_t)(uintptr_t)fg;
                }
                if (shm->comp_hwnd != 0u && hw != shm->comp_hwnd) {
                    /* Allow transient top-frame WM_SETFOCUS during SetForegroundWindow(comp_top_hwnd),
                     * which immediately forwards focus to its active child and is verified by GetFocus(). */
                    if (!(shm->restoring_focus && hw == shm->comp_top_hwnd)) {
                        yl_invalidate_comp_from_hook(shm);
                    }
                }
            }
        } else if (nCode == HCBT_MINMAX) {
            UINT cmd = (UINT)(lParam & 0xFFFF);
            if ((cmd == 2u /* SW_SHOWMINIMIZED */ || cmd == 6u /* SW_MINIMIZE */ || cmd == 7u /* SW_SHOWMINNOACTIVE */) &&
                hw != 0u && (hw == shm->comp_top_hwnd || hw == shm->comp_hwnd)) {
                yl_invalidate_comp_from_hook(shm);
            }
        } else if (nCode == HCBT_DESTROYWND) {
            if (hw != 0u && (hw == shm->comp_top_hwnd || hw == shm->comp_hwnd)) {
                yl_invalidate_comp_from_hook(shm);
            }
        }
    }
    return CallNextHookEx(shm ? (HHOOK)(uintptr_t)shm->hhk_cbt : g_hhk_cbt, nCode, wParam, lParam);
}

static LRESULT yl_kbd_proc(int nCode, WPARAM wParam, LPARAM lParam)
{
    YlImeShm *shm = yl_get_shm();
    if (nCode == HC_ACTION) {
        /* Bit 31 == 0 means key down; bit 31 == 1 means key up */
        int is_keyup = ((lParam & (LPARAM)0x80000000u) != 0) ? 1 : 0;
        if (shm && shm->hwnd_ime != 0u && IsWindow((HWND)(uintptr_t)shm->hwnd_ime)) {
            DWORD cur_tid = GetCurrentThreadId();
            if (!is_keyup && cur_tid != shm->ime_tid) {
                HWND fg  = GetForegroundWindow();
                HWND foc = GetFocus();
                HWND eff = foc ? foc : fg;
                if (eff && !yl_is_ime_hwnd(shm, (uint32_t)(uintptr_t)eff)) {
                    uint32_t eff_u = (uint32_t)(uintptr_t)eff;
                    uint32_t fg_u  = (uint32_t)(uintptr_t)(fg ? fg : eff);
                    shm->observed_fg_hwnd    = fg_u;
                    shm->observed_focus_hwnd = eff_u;
                    shm->observed_tid        = cur_tid;
                    if ((shm->flags & YLIME_FLAG_COMPOSING) != 0u && !shm->comp_invalidated) {
                        if ((shm->comp_hwnd != 0u && eff_u != shm->comp_hwnd) ||
                            (shm->comp_top_hwnd != 0u && fg_u != shm->comp_top_hwnd)) {
                            yl_invalidate_comp_from_hook(shm);
                        }
                    }
                }
            }
            int shift_down = ((GetKeyState((int)VK_SHIFT) & (int16_t)0x8000) != 0) ? 1 : 0;
            int ctrl_down  = ((GetKeyState((int)VK_CONTROL) & (int16_t)0x8000) != 0) ? 1 : 0;
            int alt_down   = ((GetKeyState((int)VK_MENU) & (int16_t)0x8000) != 0) ? 1 : 0;
            int caps_on    = ((GetKeyState((int)VK_CAPITAL) & (int16_t)0x0001) != 0) ? 1 : 0;
            int numlock_on = ((GetKeyState((int)VK_NUMLOCK) & (int16_t)0x0001) != 0) ? 1 : 0;
            UINT eff_flags = shm->comp_invalidated ? (shm->flags & ~YLIME_FLAG_COMPOSING) : shm->flags;
            if (!is_keyup && cur_tid != shm->ime_tid &&
                yl_is_intercept_vk((UINT)wParam, eff_flags, shift_down, ctrl_down, alt_down,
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
    return CallNextHookEx(shm ? (HHOOK)(uintptr_t)shm->hhk_kbd : g_hhk, nCode, wParam, lParam);
}

BOOL YlImeInstallHook(HWND hwnd_ime)
{
    YlImeShm *shm = yl_get_shm();
    if (shm) {
        shm->hwnd_ime = (uint32_t)(uintptr_t)hwnd_ime;
        shm->ime_tid  = GetCurrentThreadId();
    }
    if (!g_hhk) {
        g_hhk = SetWindowsHookExW(WH_KEYBOARD, (void *)yl_kbd_proc, g_hinst, 0u);
    }
    if (!g_hhk_cbt) {
        g_hhk_cbt = SetWindowsHookExW(WH_CBT, (void *)yl_cbt_proc, g_hinst, 0u);
    }
    if (shm) {
        shm->hhk_kbd = (uint32_t)(uintptr_t)g_hhk;
        shm->hhk_cbt = (uint32_t)(uintptr_t)g_hhk_cbt;
    }
    return (g_hhk && g_hhk_cbt) ? 1 : 0;
}

void YlImeRemoveHook(void)
{
    YlImeShm *shm = yl_get_shm();
    if (g_hhk_cbt) {
        UnhookWindowsHookEx(g_hhk_cbt);
        g_hhk_cbt = (HHOOK)0;
    }
    if (g_hhk) {
        UnhookWindowsHookEx(g_hhk);
        g_hhk = (HHOOK)0;
    }
    if (shm) {
        shm->hhk_kbd = 0u;
        shm->hhk_cbt = 0u;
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
        yl_ensure_shell32_iat_patched();
    } else if (reason == DLL_PROCESS_DETACH) {
        yl_restore_shell32_iat();
        if (g_shm) { UnmapViewOfFile(g_shm); g_shm = (YlImeShm *)0; }
        if (g_hmap) { CloseHandle(g_hmap); g_hmap = (HANDLE)0; }
    }
    return 1;
}
