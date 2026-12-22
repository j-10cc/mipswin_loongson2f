/*
 * ylshell.c - Standalone NT 4.0 MIPS AppInit_DLLs helper for Chinese DBCS filenames.
 *
 * Loaded by USER32.DLL via HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Windows\AppInit_DLLs
 * BEFORE EXPLORER.EXE enters WinMain() (independent of YLIME.EXE / YLIMEHK.DLL).
 *
 * Strictly imports ONLY from KERNEL32.dll (never USER32/GDI32) so it is 100% safe inside
 * USER32!LoadAppInitDlls() during process startup. Does nothing in processes where
 * SHELL32.DLL is not loaded (e.g., csrss.exe, winlogon.exe, services.exe).
 *
 * Strict freestanding C (-mips3 -mabi=32, no libgcc, no struct assignment,
 * no 64-bit/unaligned MIPS ops).
 */
#include <stdint.h>

typedef uint32_t DWORD;
typedef uint16_t WORD;
typedef uint16_t WCHAR;
typedef uint8_t  BYTE;
typedef int32_t  BOOL;
typedef uint32_t UINT;
typedef void    *HINSTANCE;

#define DLL_PROCESS_ATTACH 1u
#define DLL_PROCESS_DETACH 0u

/* Imports resolved via ylshell.json (KERNEL32.dll ONLY) */
extern HINSTANCE GetModuleHandleW(const WCHAR *lpModuleName);
extern void     *GetProcAddress(HINSTANCE hModule, const char *lpProcName);
extern int       WideCharToMultiByte(UINT CodePage, DWORD dwFlags,
                                     const WCHAR *lpWideCharStr, int cchWideChar,
                                     char *lpMultiByteStr, int cbMultiByte,
                                     const char *lpDefaultChar, BOOL *lpUsedDefaultChar);

typedef BOOL (*YlVirtualProtectFn)(void *lpAddress, DWORD dwSize, DWORD flNewProtect, DWORD *lpflOldProtect);

static HINSTANCE g_s32_mod       = (HINSTANCE)0;
static DWORD    *g_s32_slot      = (DWORD *)0;
static DWORD     g_s32_orig      = 0u;
static WORD      g_s32_mbtowc_lo = 0u;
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

/* English NT 4.0 SP1 SHELL32.DLL FS_CreateID uses a WideCharToMultiByte -> MultiByteToWideChar
 * -> lstrcmpW round-trip test to choose ANSI IDFOLDER vs Unicode IDFOLDERW (SHID_FS_UNICODE).
 * Its ANSI branch erroneously sizes cFileName using lstrlenW+1 instead of lstrlenA+1, causing
 * cAlternateFileName to overwrite the tail + NUL of any DBCS filename (ret > cchWideChar).
 * When we detect this exact round-trip call (followed immediately by MultiByteToWideChar IAT load)
 * on a DBCS string (ret > cchWideChar), force round-trip mismatch so SHELL32.DLL takes its
 * native, bug-free Unicode IDFOLDERW path across FAT16, NTFS, USB, and RAMDisk. */
static int yl_shell32_wctomb(UINT CodePage, DWORD dwFlags,
                             const WCHAR *lpWideCharStr, int cchWideChar,
                             char *lpMultiByteStr, int cbMultiByte,
                             const char *lpDefaultChar, BOOL *lpUsedDefaultChar)
{
    int ret = WideCharToMultiByte(CodePage, dwFlags, lpWideCharStr, cchWideChar,
                                  lpMultiByteStr, cbMultiByte, lpDefaultChar, lpUsedDefaultChar);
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

BOOL DllMain(HINSTANCE hinst, DWORD reason, void *reserved)
{
    (void)hinst;
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        yl_ensure_shell32_iat_patched();
    } else if (reason == DLL_PROCESS_DETACH) {
        yl_restore_shell32_iat();
    }
    return 1;
}
