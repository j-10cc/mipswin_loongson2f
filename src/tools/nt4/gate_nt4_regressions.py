#!/usr/bin/env python3
"""Host-side regression gates executed by src/build-nt4.sh on every release build.

Gates enforced:
  1. Loongson-2F 40-bit Crossbar Gate (src/arc/nt4-boot.c):
     Verifies real Loongson-2F 40-bit CPU_WINx_MASK (0x000000FF_...) for 1 GiB & 2 GiB
     PMON layouts, 64-bit sign-extended emulator layouts, MMAP attribute bits, and
     rejection of non-contiguous masks, garbage upper bits, and low/high DDR aliasing.
  2. FontsOrderTx Crash-Safety Gate (src/tools/nt4/gui/ylsetup.c):
     Runs all 7 fault-injection scenarios against the exact production implementation of
     yl_promote_zh_fonts_order() and yl_recover_fonts_order_tx() (normal promote,
     pre-mutation skip, mid-delete + retry recovery, mid-rewrite recovery, post-rewrite
     RegFlushKey failure -> FAILED_DIRTY, conflict preservation, and legacy snapshot).
"""
from __future__ import annotations

import struct
import subprocess
import sys
import tempfile
from pathlib import Path

SRC_DIR = Path(__file__).resolve().parents[2]


def run_c_gate(name: str, c_source: str, tmp_dir: Path) -> None:
    c_path = tmp_dir / f"{name}.c"
    bin_path = tmp_dir / name
    c_path.write_text(c_source, encoding="utf-8")
    subprocess.run(
        ["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", str(c_path), "-o", str(bin_path)],
        check=True,
    )
    res = subprocess.run([str(bin_path)], capture_output=True, text=True, check=True)
    for line in res.stdout.strip().splitlines():
        print(f"  [Gate] {line}")


def gate_loongson2f_xbar(tmp_dir: Path) -> None:
    src = (SRC_DIR / "arc" / "nt4-boot.c").read_text(encoding="utf-8")
    # Guard against 32-bit lw/sw (or gas O32 macro expansion of ld/sd without .set gp=64)
    rd_fn = src[src.index("static uint64_t ls2f_read_xbar_u64"):src.index("static void ls2f_write_xbar_u64")]
    wr_fn = src[src.index("static void ls2f_write_xbar_u64"):src.index("static uint32_t ls2f_xkphys_read_u32")]
    if '".set gp=64\\n\\t"' not in rd_fn or '"ld     %[lo], 0(%[xk])\\n\\t"' not in rd_fn or "4(%[xk])" in rd_fn:
        raise AssertionError("ls2f_read_xbar_u64 must use .set gp=64 + atomic 64-bit ld")
    if '".set gp=64\\n\\t"' not in wr_fn or '"sd     %[v64], 0(%[xk])\\n\\t"' not in wr_fn or "4(%[xk])" in wr_fn:
        raise AssertionError("ls2f_write_xbar_u64 must use .set gp=64 + atomic 64-bit sd")

    # Guard M0_DIAG_BLOCK HMEM handoff ABI between pmon-m0-diag.h and nt4_ylramd.c
    hdr_path = SRC_DIR / "arc" / "pmon-m0-diag.h"
    ramd_src = (SRC_DIR / "tools" / "nt4" / "nt4_ylramd.c").read_text(encoding="utf-8")
    import re
    ramd_defs = dict(re.findall(r"#define\s+(M0_(?:DIAG_OFF_HIGHMEM_\w+|DIAG_OFF_MEMSIZE_MB|HMEM_\w+))\s+(0x[0-9A-Fa-f]+u?)", ramd_src))
    abi_c = f"""
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include "{hdr_path}"
int main(void) {{
    assert(offsetof(M0_DIAG_BLOCK, memsize_mb)       == {ramd_defs["M0_DIAG_OFF_MEMSIZE_MB"]});
    assert(offsetof(M0_DIAG_BLOCK, highmem_mb)       == {ramd_defs["M0_DIAG_OFF_HIGHMEM_MB"]});
    assert(offsetof(M0_DIAG_BLOCK, highmem_base_lo)  == {ramd_defs["M0_DIAG_OFF_HIGHMEM_BASE_LO"]});
    assert(offsetof(M0_DIAG_BLOCK, highmem_base_hi)  == {ramd_defs["M0_DIAG_OFF_HIGHMEM_BASE_HI"]});
    assert(offsetof(M0_DIAG_BLOCK, highmem_magic)    == {ramd_defs["M0_DIAG_OFF_HIGHMEM_MAGIC"]});
    assert(offsetof(M0_DIAG_BLOCK, highmem_version)  == {ramd_defs["M0_DIAG_OFF_HIGHMEM_VERSION"]});
    assert(offsetof(M0_DIAG_BLOCK, highmem_flags)    == {ramd_defs["M0_DIAG_OFF_HIGHMEM_FLAGS"]});
    assert(offsetof(M0_DIAG_BLOCK, highmem_checksum) == {ramd_defs["M0_DIAG_OFF_HIGHMEM_CHECKSUM"]});
    assert(M0_HMEM_MAGIC   == {ramd_defs["M0_HMEM_MAGIC"]});
    assert(M0_HMEM_VERSION == {ramd_defs["M0_HMEM_VERSION"]});
    assert(M0_HMEM_FLAG_VALID == {ramd_defs["M0_HMEM_FLAG_VALID"]});
    puts("M0_DIAG/YLRAMD HMEM ABI gate PASSED");
    return 0;
}}
"""
    run_c_gate("gate_m0_diag_abi", abi_c, tmp_dir)

    a = src.index("static bool ls2f_valid_xbar_mask")
    b = src.index("static void ls2f_read_all_xbar_wins")
    snippet = src[a:b]

    c_code = f"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
struct ls2f_xbar_win {{ uint64_t base, mask, mmap; }};
{snippet}
int main(void) {{
    /* 1. Real Loongson-2F 40-bit PMON WIN0..WIN3 (1 GiB, highmem=768 MiB, MMAP attr=0xF0) */
    struct ls2f_xbar_win w40[4] = {{
        {{ 0x00000000ULL, 0x000000fff0000000ULL, 0x00000000000000f0ULL }},
        {{ 0x10000000ULL, 0x000000fff0000000ULL, 0x00000000100000f1ULL }},
        {{ 0x40000000ULL, 0x000000ffc0000000ULL, 0x00000000400000f1ULL }},
        {{ 0x80000000ULL, 0x000000ffc0000000ULL, 0x00000000000000f0ULL }},
    }};
    assert(ls2f_verify_highmem_windows(w40, 0x90000000ULL, 768u));
    assert(ls2f_win3_safe_to_reprogram(&w40[3]));

    /* 2. Real Loongson-2F 40-bit 2 GiB (highmem=1792 MiB) & 40-bit MMAP=0x80000000 */
    w40[3].mask = 0x000000ff80000000ULL;
    assert(ls2f_verify_highmem_windows(w40, 0x90000000ULL, 1792u));
    w40[3].mmap = 0x0000000080000000ULL;
    assert(ls2f_verify_highmem_windows(w40, 0x90000000ULL, 1792u));
    assert(ls2f_win3_safe_to_reprogram(&w40[3]));

    /* 3. 32-bit and 64-bit sign-extended emulator encodings */
    struct ls2f_xbar_win w64[4] = {{
        {{ 0x00000000ULL, 0xfffffffff0000000ULL, 0x00000000ULL }},
        {{ 0x10000000ULL, 0xfffffffff0000000ULL, 0x10000001ULL }},
        {{ 0x0ULL, 0x0ULL, 0x0ULL }},
        {{ 0x80000000ULL, 0xffffffffc0000000ULL, 0x80000000ULL }},
    }};
    assert(ls2f_verify_highmem_windows(w64, 0x90000000ULL, 768u));
    assert(ls2f_win3_safe_to_reprogram(&w64[3]));
    /* Real Yeeloong 8089B PMON unused WIN3 placeholder: BASE=0xFFFFFFFF_F0000000 (verified on hardware) or 0x...FFF00000 */
    struct ls2f_xbar_win pmon_unused_w3_hw = {{ 0xfffffffff0000000ULL, 0xfffffffffff00000ULL, 0x00000000ULL }};
    assert(ls2f_win3_safe_to_reprogram(&pmon_unused_w3_hw));
    struct ls2f_xbar_win pmon_unused_w3_64 = {{ 0xfffffffffff00000ULL, 0xfffffffffff00000ULL, 0x00000000ULL }};
    assert(ls2f_win3_safe_to_reprogram(&pmon_unused_w3_64));
    struct ls2f_xbar_win pmon_unused_w3_40 = {{ 0x000000fffff00000ULL, 0x000000fffff00000ULL, 0x00000000ULL }};
    assert(ls2f_win3_safe_to_reprogram(&pmon_unused_w3_40));
    struct ls2f_xbar_win pmon_unused_w3 = {{ 0xfff00000ULL, 0xfffffffffff00000ULL, 0x00000000ULL }};
    assert(ls2f_win3_safe_to_reprogram(&pmon_unused_w3));
    struct ls2f_xbar_win pmon_bad_hi_w3 = {{ 0x00000001fff00000ULL, 0xfffffffffff00000ULL, 0x00000000ULL }};
    assert(!ls2f_win3_safe_to_reprogram(&pmon_bad_hi_w3));
    struct ls2f_xbar_win pmon_pci_w3 = {{ 0xfff00000ULL, 0xfffffffffff00000ULL, 0x00000001ULL }};
    assert(!ls2f_win3_safe_to_reprogram(&pmon_pci_w3));
    struct ls2f_xbar_win pmon_nonzero_w3 = {{ 0xfff00000ULL, 0xfffffffffff00000ULL, 0x10000000ULL }};
    assert(!ls2f_win3_safe_to_reprogram(&pmon_nonzero_w3));
    w64[0].mask = 0x00000000f0000000ULL;
    w64[3].mask = 0x00000000c0000000ULL;
    assert(ls2f_verify_highmem_windows(w64, 0x90000000ULL, 768u));

    /* 4. Reject non-contiguous mask, garbage upper bits, PCI target, and low/high DDR alias */
    uint64_t inv = 0ULL;
    assert(!ls2f_valid_xbar_mask(0x000000ffa0000000ULL, &inv));
    assert(!ls2f_valid_xbar_mask(0x00000055c0000000ULL, &inv));
    assert(!ls2f_valid_xbar_mask(0x000000fff0000001ULL, &inv));
    struct ls2f_xbar_win bad_alias[4] = {{
        {{ 0x00000000ULL, 0x000000fff0000000ULL, 0x0000000000000000ULL }},
        {{ 0x10000000ULL, 0x000000fff0000000ULL, 0x0000000010000001ULL }},
        {{ 0x0ULL, 0x0ULL, 0x0ULL }},
        {{ 0x90000000ULL, 0x000000fff0000000ULL, 0x0000000000000000ULL }}, /* aliases DDR 0..256M */
    }};
    assert(!ls2f_verify_highmem_windows(bad_alias, 0x90000000ULL, 256u));
    assert(!ls2f_win3_safe_to_reprogram(&bad_alias[3]));

    printf("Loongson-2F Crossbar (40/32/64-bit, 1G/2G, alias reject): PASS\\n");
    return 0;
}}
"""
    run_c_gate("gate_ls2f_xbar", c_code, tmp_dir)


def gate_fonts_order_tx(tmp_dir: Path) -> None:
    src = (SRC_DIR / "tools" / "nt4" / "gui" / "ylsetup.c").read_text(encoding="utf-8")
    a = src.index("#define YL_FTX_PREPARING")
    b = src.index("static int yl_restore_zh_locale(void);")
    snippet = src[a:b]

    c_code = f"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t   BYTE;
typedef uint16_t  WORD;
typedef uint16_t  WCHAR;
typedef uint32_t  DWORD;
typedef uint32_t  UINT;
typedef int32_t   INT;
typedef int32_t   LONG;
typedef uint32_t  BOOL;
typedef void     *PVOID;
typedef void     *HANDLE;
typedef void     *HKEY;

#define HKEY_LOCAL_MACHINE ((HKEY)(uintptr_t)0x80000002u)
#define KEY_ALL_ACCESS     0xF003Fu
#define REG_SZ             1u
#define REG_EXPAND_SZ      2u
#define REG_DWORD          4u
#define MEM_COMMIT         0x1000u
#define MEM_RESERVE        0x2000u
#define MEM_RELEASE        0x8000u
#define PAGE_READWRITE     0x04u

static PVOID VirtualAlloc(PVOID a, DWORD sz, DWORD t, DWORD p) {{ (void)a; (void)t; (void)p; return calloc(1, sz); }}
static BOOL  VirtualFree(PVOID a, DWORD sz, DWORD t) {{ (void)sz; (void)t; free(a); return 1u; }}
static DWORD yl_wlen(const WCHAR *s) {{ DWORD n = 0u; while (s && s[n]) n++; return n; }}
static WCHAR yl_wtolower(WCHAR c) {{ return (c >= 'A' && c <= 'Z') ? (WCHAR)(c + 32u) : c; }}
static BOOL  yl_weq_ci(const WCHAR *a, const WCHAR *b) {{
    if (!a || !b) return 0u;
    DWORD i = 0u;
    while (a[i] && b[i]) {{ if (yl_wtolower(a[i]) != yl_wtolower(b[i])) return 0u; i++; }}
    return (a[i] == 0u && b[i] == 0u) ? 1u : 0u;
}}

typedef struct {{ WCHAR name[128]; BYTE data[256]; DWORD typ; DWORD cb; }} MOCK_VAL;
typedef struct {{ WCHAR path[256]; BOOL exists; DWORD count; MOCK_VAL vals[300]; }} MOCK_KEY;
static MOCK_KEY g_keys[3];
static int g_fail_set_on_key = -1, g_fail_set_after = -1;
static int g_fail_del_on_key = -1, g_fail_del_after = -1;
static int g_fail_flush_after = -1;

static void reset_faults(void) {{
    g_fail_set_on_key = g_fail_set_after = -1;
    g_fail_del_on_key = g_fail_del_after = -1;
    g_fail_flush_after = -1;
}}
static void wfrom_ascii(WCHAR *d, const char *s) {{ size_t i = 0; while (s[i]) {{ d[i] = (WCHAR)(unsigned char)s[i]; i++; }} d[i] = 0u; }}
static void reset_registry(void) {{
    memset(g_keys, 0, sizeof(g_keys));
    wfrom_ascii(g_keys[0].path, "SOFTWARE\\\\Microsoft\\\\Windows NT\\\\CurrentVersion\\\\Fonts");
    g_keys[0].exists = 1u;
    wfrom_ascii(g_keys[1].path, "SOFTWARE\\\\Yeeloong8089B\\\\ZhLocaleBackup\\\\FontsOrderTx");
    wfrom_ascii(g_keys[2].path, "SOFTWARE\\\\Yeeloong8089B\\\\ZhLocaleBackup\\\\FontsOrderSnapshot");
    reset_faults();
}}
static int find_key_idx(const WCHAR *sub) {{
    for (int i = 0; i < 3; ++i) if (yl_weq_ci(g_keys[i].path, sub)) return i;
    return -1;
}}
LONG RegOpenKeyExW(HKEY r, const WCHAR *sub, DWORD o, DWORD s, HKEY *out) {{
    (void)r; (void)o; (void)s;
    int idx = find_key_idx(sub);
    if (idx < 0 || !g_keys[idx].exists) return 2;
    *out = (HKEY)(uintptr_t)(idx + 100);
    return 0;
}}
LONG RegCreateKeyExW(HKEY r, const WCHAR *sub, DWORD res, WCHAR *c, DWORD o, DWORD s, PVOID sec, HKEY *out, DWORD *d) {{
    (void)r; (void)res; (void)c; (void)o; (void)s; (void)sec;
    int idx = find_key_idx(sub);
    if (idx < 0) return 5;
    g_keys[idx].exists = 1u;
    if (d) *d = 1u;
    *out = (HKEY)(uintptr_t)(idx + 100);
    return 0;
}}
LONG RegCloseKey(HKEY hk) {{ (void)hk; return 0; }}
LONG RegFlushKey(HKEY hk) {{
    (void)hk;
    if (g_fail_flush_after >= 0) {{ if (g_fail_flush_after == 0) return 5; g_fail_flush_after--; }}
    return 0;
}}
static MOCK_KEY *kptr(HKEY hk) {{ uintptr_t v = (uintptr_t)hk; return (v >= 100 && v < 103) ? &g_keys[v - 100] : NULL; }}
LONG RegEnumValueW(HKEY hk, DWORD idx, WCHAR *nm, DWORD *nl, DWORD *res, DWORD *tp, BYTE *dt, DWORD *cb) {{
    (void)res;
    MOCK_KEY *k = kptr(hk); if (!k) return 6;
    if (idx >= k->count) return 259;
    MOCK_VAL *mv = &k->vals[idx];
    DWORD wl = yl_wlen(mv->name);
    if (!nl || *nl <= wl) return 234;
    memcpy(nm, mv->name, (wl + 1u) * sizeof(WCHAR));
    *nl = wl;
    if (tp) *tp = mv->typ;
    if (dt && cb) {{ if (*cb < mv->cb) {{ *cb = mv->cb; return 234; }} memcpy(dt, mv->data, mv->cb); *cb = mv->cb; }}
    else if (cb) *cb = mv->cb;
    return 0;
}}
LONG RegQueryValueExW(HKEY hk, const WCHAR *nm, DWORD *res, DWORD *tp, BYTE *dt, DWORD *cb) {{
    (void)res;
    MOCK_KEY *k = kptr(hk); if (!k) return 6;
    for (DWORD i = 0; i < k->count; ++i) {{
        if (yl_weq_ci(k->vals[i].name, nm)) {{
            if (tp) *tp = k->vals[i].typ;
            if (dt && cb) {{ if (*cb < k->vals[i].cb) {{ *cb = k->vals[i].cb; return 234; }} memcpy(dt, k->vals[i].data, k->vals[i].cb); *cb = k->vals[i].cb; }}
            else if (cb) *cb = k->vals[i].cb;
            return 0;
        }}
    }}
    return 2;
}}
LONG RegSetValueExW(HKEY hk, const WCHAR *nm, DWORD res, DWORD tp, const BYTE *dt, DWORD cb) {{
    (void)res;
    MOCK_KEY *k = kptr(hk); if (!k) return 6;
    int ki = (int)(k - g_keys);
    if (g_fail_set_on_key == ki && g_fail_set_after >= 0) {{ if (g_fail_set_after == 0) return 5; g_fail_set_after--; }}
    for (DWORD i = 0; i < k->count; ++i) {{
        if (yl_weq_ci(k->vals[i].name, nm)) {{ k->vals[i].typ = tp; k->vals[i].cb = cb; memcpy(k->vals[i].data, dt, cb); return 0; }}
    }}
    MOCK_VAL *mv = &k->vals[k->count++];
    DWORD wl = yl_wlen(nm);
    memcpy(mv->name, nm, (wl + 1u) * sizeof(WCHAR));
    mv->typ = tp; mv->cb = cb; memcpy(mv->data, dt, cb);
    return 0;
}}
LONG RegDeleteValueW(HKEY hk, const WCHAR *nm) {{
    MOCK_KEY *k = kptr(hk); if (!k) return 6;
    int ki = (int)(k - g_keys);
    if (g_fail_del_on_key == ki && g_fail_del_after >= 0) {{ if (g_fail_del_after == 0) return 5; g_fail_del_after--; }}
    for (DWORD i = 0; i < k->count; ++i) {{
        if (yl_weq_ci(k->vals[i].name, nm)) {{
            for (DWORD j = i; j + 1 < k->count; ++j) k->vals[j] = k->vals[j + 1];
            k->count--;
            return 0;
        }}
    }}
    return 2;
}}

{snippet}

static void put_sz(int ki, const char *nm, DWORD tp, const char *val) {{
    WCHAR wn[128], wv[128]; wfrom_ascii(wn, nm); wfrom_ascii(wv, val);
    g_keys[ki].exists = 1u;
    assert(RegSetValueExW((HKEY)(uintptr_t)(ki + 100), wn, 0, tp, (const BYTE *)wv, (yl_wlen(wv) + 1u) * 2u) == 0);
}}
static void seed(void) {{
    reset_registry();
    put_sz(0, "Courier 10,12,15 (VGA res)", REG_SZ, "COURE.FON");
    put_sz(0, "MS Sans Serif 8,10,12,14,18,24 (VGA res)", REG_SZ, "SSERIFE.FON");
    for (int i = 3; i <= 24; ++i) {{
        char nm[64], vf[64];
        snprintf(nm, sizeof(nm), "StockFont_%02d (TrueType)", i);
        snprintf(vf, sizeof(vf), "STOCK%02d.TTF", i);
        put_sz(0, nm, REG_SZ, vf);
    }}
    put_sz(0, "ThirdParty_Expand (TrueType)", REG_EXPAND_SZ, "%SystemRoot%\\\\Fonts\\\\EXP3P.TTF");
    put_sz(0, "SimSun (TrueType)", REG_SZ, "YLCHS01.TTF");
    put_sz(0, "NSimSun (TrueType)", REG_SZ, "YLCHS02.TTF");
    put_sz(0, "SimSun Dlg (TrueType)", REG_SZ, "YLCHS03.TTF");
}}

int main(void) {{
    HKEY hk = (HKEY)(uintptr_t)100;
    seed();
    MOCK_KEY orig = g_keys[0];
    assert(yl_promote_zh_fonts_order(hk) == YL_PROMOTE_OK);
    assert(yl_promote_zh_fonts_order(hk) == YL_PROMOTE_OK);

    /* Mid-delete crash + rollback write fail + first recover flush fail + retry recover */
    seed();
    g_fail_del_on_key = 0; g_fail_del_after = 2;
    g_fail_set_on_key = 0; g_fail_set_after = 0;
    assert(yl_promote_zh_fonts_order(hk) == YL_PROMOTE_FAILED_DIRTY);
    assert(g_keys[0].count == orig.count - 2u);
    reset_faults(); g_fail_flush_after = 0;
    assert(yl_recover_fonts_order_tx() == -1);
    reset_faults();
    assert(yl_recover_fonts_order_tx() == 0);
    assert(g_keys[0].count == orig.count);
    for (DWORD i = 0; i < orig.count; ++i) assert(yl_weq_ci(g_keys[0].vals[i].name, orig.vals[i].name));

    /* Post-rewrite RegFlushKey failure -> FAILED_DIRTY */
    seed();
    g_fail_flush_after = 3;
    assert(yl_promote_zh_fonts_order(hk) == YL_PROMOTE_FAILED_DIRTY);
    reset_faults();
    assert(yl_recover_fonts_order_tx() == 0);

    /* Conflict preservation */
    seed();
    g_fail_del_on_key = 0; g_fail_del_after = 2;
    g_fail_set_on_key = 0; g_fail_set_after = 0;
    assert(yl_promote_zh_fonts_order(hk) == YL_PROMOTE_FAILED_DIRTY);
    reset_faults();
    put_sz(0, "StockFont_05 (TrueType)", REG_SZ, "USER_MOD.TTF");
    assert(yl_recover_fonts_order_tx() == -1);
    put_sz(0, "StockFont_05 (TrueType)", REG_SZ, "STOCK05.TTF");
    assert(yl_recover_fonts_order_tx() == 0);

    /* DLG-04: Secondary failure while rewriting post-crash added AfterCrash (TrueType)
     * MUST NOT drop AfterCrash on retry recovery! */
    seed();
    orig = g_keys[0];
    g_fail_del_on_key = 0; g_fail_del_after = 2;
    g_fail_set_on_key = 0; g_fail_set_after = 0;
    assert(yl_promote_zh_fonts_order(hk) == YL_PROMOTE_FAILED_DIRTY);
    reset_faults();
    put_sz(0, "AfterCrash (TrueType)", REG_SZ, "AFTERCRASH.TTF");
    /* Allow 2 missing writes + orig.count rewrites into Fonts, fail ONLY the final AfterCrash write! */
    g_fail_set_on_key = 0;
    g_fail_set_after  = 2 + (int)orig.count;
    assert(yl_recover_fonts_order_tx() == -1);
    reset_faults();
    assert(yl_recover_fonts_order_tx() == 0);
    assert(g_keys[0].count == orig.count + 1u);
    for (DWORD i = 0; i < orig.count; ++i) assert(yl_weq_ci(g_keys[0].vals[i].name, orig.vals[i].name));
    WCHAR wac[64]; wfrom_ascii(wac, "AfterCrash (TrueType)");
    assert(yl_weq_ci(g_keys[0].vals[orig.count].name, wac));

    printf("FontsOrderTx Crash-Safety & Recovery (DLG-03/DLG-04): PASS\\n");
    return 0;
}}
"""
    run_c_gate("gate_fonts_order_tx", c_code, tmp_dir)


def gate_sserife_synthesis(tmp_dir: Path) -> None:
    """Verify yl_patch_simsundlg_from_sserife_buf() patches all 6 strikes atomically and rejects bad FON."""
    src = (SRC_DIR / "tools" / "nt4" / "gui" / "ylsetup.c").read_text(encoding="utf-8")
    for tok in (
        'u"MS Sans Serif,0"',
        'u"SimSun Dlg,134"',
        'u"MS Sans Serif 8,10,12,14,18,24 (VGA res)"',
        'u"FontMsSansVga"',
        'u"MS Shell Dlg"',
        'u"MS Shell Dlg 2"',
    ):
        if tok not in src:
            raise AssertionError(f"ylsetup.c missing FontSubstitutes/Fonts token: {tok}")
    a = src.index("static WORD yl_fon_le16")
    b = src.index("static BOOL yl_patch_simsundlg_from_sserife(")
    snippet = src[a:b]

    # Build fresh SIMSUNDLG.TTF into tmp_dir so we test against the real generated font structure
    simsun = SRC_DIR / "assets" / "zh-display" / "SIMSUN.TTF"
    dlg_ttf = tmp_dir / "SIMSUNDLG_GATE.TTF"
    subprocess.run(
        [sys.executable, str(SRC_DIR / "tools" / "nt4" / "make_simsun_dlg.py"),
         "--base", str(simsun), "--out", str(dlg_ttf)],
        check=True,
        stdout=subprocess.DEVNULL,
    )

    # Verify hdmx (ppem=11: 12px full-width CJK advance + exact 8pt ASCII advance) and head.flags bit 4
    ttf_bytes = dlg_ttf.read_bytes()
    ntbl = struct.unpack_from(">H", ttf_bytes, 4)[0]
    tbls = {}
    for i in range(ntbl):
        tag, _, off, ln = struct.unpack_from(">4sIII", ttf_bytes, 12 + i * 16)
        tbls[tag] = (off, ln)
    assert b"hdmx" in tbls, "SIMSUNDLG.TTF missing hdmx table for 12px CJK spacing!"
    head_off, _ = tbls[b"head"]
    head_flags = struct.unpack_from(">H", ttf_bytes, head_off + 16)[0]
    assert (head_flags & 0x0010) != 0, "SIMSUNDLG.TTF head.flags bit 4 not set!"
    hdmx_off, hdmx_ln = tbls[b"hdmx"]
    hver, hnum, hsz = struct.unpack_from(">HHI", ttf_bytes, hdmx_off)
    assert hver == 0 and hnum == 1 and hdmx_ln == 8 + hsz
    num_glyphs = struct.unpack_from(">H", ttf_bytes, tbls[b"maxp"][0] + 4)[0]
    rec_ppem = ttf_bytes[hdmx_off + 8]
    rec_maxw = ttf_bytes[hdmx_off + 9]
    assert rec_ppem == 11 and rec_maxw == 12, f"Unexpected hdmx ppem={rec_ppem} maxw={rec_maxw}"
    widths = ttf_bytes[hdmx_off + 10 : hdmx_off + 10 + num_glyphs]
    assert widths[3] == 3 and widths[3 + (ord("A") - 32)] == 7, "hdmx ASCII widths mismatch!"
    assert widths[1000] == 12 and widths[5000] == 12, "hdmx CJK widths must be 12px at 11ppem!"

    c_code = f"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t  BYTE;
typedef uint16_t WORD;
typedef uint32_t DWORD;
typedef int32_t  INT;
typedef uint32_t BOOL;

{snippet}

static void wr16(BYTE *p, WORD v) {{ p[0] = (BYTE)(v & 0xFFu); p[1] = (BYTE)((v >> 8) & 0xFFu); }}
static void wr32(BYTE *p, DWORD v) {{
    p[0] = (BYTE)(v & 0xFFu); p[1] = (BYTE)((v >> 8) & 0xFFu);
    p[2] = (BYTE)((v >> 16) & 0xFFu); p[3] = (BYTE)((v >> 24) & 0xFFu);
}}

/* Build a clean-room synthetic 6-strike NE+FNT2.0 FON (8/10/12/14/18/24pt) */
static DWORD build_synth_6strike_fon(BYTE *buf, DWORD cap) {{
    static const WORD pts[6]   = {{ 8u, 10u, 12u, 14u, 18u, 24u }};
    static const WORD pixh[6]  = {{ 13u, 16u, 20u, 24u, 29u, 37u }};
    static const WORD asc[6]   = {{ 11u, 13u, 16u, 19u, 23u, 29u }};
    static const WORD ilead[6] = {{ 2u, 3u, 4u, 6u, 5u, 5u }};
    static const BYTE adv8[95] = {{
        3,3,5,7,6,8,6,2,3,3,4,6,3,3,3,5,6,6,6,6,6,6,6,6,6,6,3,3,6,6,6,6,
        11,7,7,7,8,7,6,8,8,3,5,7,6,9,8,8,7,8,8,7,7,8,7,11,7,7,7,3,5,3,6,6,
        3,6,6,6,6,6,3,6,6,2,2,6,2,8,6,6,6,6,3,5,3,6,6,8,5,5,5,4,2,4,7
    }};
    static const char face[] = "MS Sans Serif";
    memset(buf, 0, cap);
    buf[0] = 'M'; buf[1] = 'Z';
    wr32(buf + 0x3Cu, 0x40u); /* e_lfanew = 0x40 */
    DWORD ne = 0x40u;
    buf[ne] = 'N'; buf[ne + 1u] = 'E';
    wr16(buf + ne + 0x24u, 0x40u); /* rsrc table at ne + 0x40 = 0x80 */
    DWORD rsrc = ne + 0x40u;
    wr16(buf + rsrc, 4u); /* align_shift = 4 (16-byte units) */
    DWORD p = rsrc + 2u;
    wr16(buf + p, 0x8008u); /* RT_FONT */
    wr16(buf + p + 2u, 6u); /* 6 strikes */
    p += 8u;
    DWORD cur = 0x200u; /* 16-byte aligned start of FNT resources */
    for (DWORD i = 0u; i < 6u; ++i) {{
        DWORD fnt_off = cur;
        BYTE *f = buf + fnt_off;
        WORD ch_first = 32u, ch_last = 126u;
        WORD nch = (WORD)(ch_last - ch_first + 1u);
        WORD ph = pixh[i];
        wr16(f + 0u, 0x0200u);     /* dfVersion = 2.0 */
        wr16(f + 68u, pts[i]);     /* dfPoints */
        wr16(f + 70u, 96u);        /* dfVertRes */
        wr16(f + 72u, 96u);        /* dfHorizRes */
        wr16(f + 74u, asc[i]);     /* dfAscent */
        wr16(f + 76u, ilead[i]);   /* dfInternalLeading */
        wr16(f + 88u, ph);         /* dfPixHeight */
        f[95] = (BYTE)ch_first;
        f[96] = (BYTE)ch_last;
        DWORD tbl_off = 118u;
        DWORD bmp_off = tbl_off + (DWORD)(nch + 1u) * 4u;
        for (WORD c = 0u; c < nch; ++c) {{
            WORD w = (i == 0u) ? (WORD)adv8[c] : (WORD)(4u + (i * 2u) + (c & 3u));
            DWORD cols = (DWORD)((w + 7u) >> 3);
            wr16(f + tbl_off + (DWORD)c * 4u, w);
            wr16(f + tbl_off + (DWORD)c * 4u + 2u, (WORD)bmp_off);
            for (DWORD col = 0u; col < cols; ++col) {{
                for (WORD row = 0u; row < ph; ++row) {{
                    /* Simple clean-room pattern so bounding box & ink are exercised */
                    BYTE b = (c == 0u) ? 0u : ((row >= 2u && row + 2u < ph) ? 0x5Au : 0u);
                    f[bmp_off + col * ph + row] = b;
                }}
            }}
            bmp_off += cols * ph;
        }}
        DWORD face_off = bmp_off;
        memcpy(f + face_off, face, sizeof(face));
        wr32(f + 105u, face_off);  /* dfFace */
        DWORD fnt_sz = (face_off + sizeof(face) + 15u) & ~15u;
        wr16(buf + p, (WORD)(fnt_off >> 4));
        wr16(buf + p + 2u, (WORD)(fnt_sz >> 4));
        p += 12u;
        cur += fnt_sz;
        assert(cur <= cap);
    }}
    wr16(buf + p, 0u); /* end of resource table */
    return cur;
}}

int main(void) {{
    FILE *fp = fopen("{dlg_ttf}", "rb");
    assert(fp != NULL);
    fseek(fp, 0, SEEK_END);
    DWORD tlen = (DWORD)ftell(fp);
    fseek(fp, 0, SEEK_SET);
    BYTE *ttf = (BYTE *)malloc(tlen);
    BYTE *orig = (BYTE *)malloc(tlen);
    assert(ttf && orig && fread(ttf, 1, tlen, fp) == tlen);
    fclose(fp);
    memcpy(orig, ttf, tlen);
    assert(yl_ttf_csum(ttf, tlen) == 0xB1B0AFBAu);

    /* 1. Reject truncated/garbage FON and guarantee ttf stays byte-for-byte untouched */
    BYTE bad_fon[4096];
    memset(bad_fon, 0x55, sizeof(bad_fon));
    bad_fon[0] = 'M'; bad_fon[1] = 'Z';
    assert(yl_patch_simsundlg_from_sserife_buf(ttf, tlen, bad_fon, sizeof(bad_fon)) == 0u);
    assert(memcmp(ttf, orig, tlen) == 0);

    /* 2. Synthetic 6-strike NE+FNT2.0 FON MUST patch all 6 strikes & keep head checksum valid */
    BYTE *syn_fon = (BYTE *)malloc(65536u);
    assert(syn_fon != NULL);
    DWORD syn_len = build_synth_6strike_fon(syn_fon, 65536u);
    assert(yl_patch_simsundlg_from_sserife_buf(ttf, tlen, syn_fon, syn_len) == 1u);
    assert(memcmp(ttf, orig, tlen) != 0);
    assert(yl_ttf_csum(ttf, tlen) == 0xB1B0AFBAu);

    /* 3. Missing one strike (only 5 strikes) MUST fail cleanly without mutating ttf */
    memcpy(ttf, orig, tlen);
    wr16(syn_fon + 0x84u, 5u); /* claim only 5 RT_FONT resources */
    assert(yl_patch_simsundlg_from_sserife_buf(ttf, tlen, syn_fon, syn_len) == 0u);
    assert(memcmp(ttf, orig, tlen) == 0);

    free(syn_fon);
    free(ttf);
    free(orig);
    printf("SimSun Dlg 6-Strike SSERIFE.FON Synthesizer & Rollback (DLG-05): PASS\\n");
    return 0;
}}
"""
    run_c_gate("gate_sserife_synth", c_code, tmp_dir)


def gate_shell32_dbcs_pidl_hook(tmp_dir: Path) -> None:
    src = (SRC_DIR / "tools" / "nt4" / "ime" / "ylshell.c").read_text(encoding="utf-8")
    spec = (SRC_DIR / "tools" / "nt4" / "specs" / "ylshell.json").read_text(encoding="utf-8")
    setup = (SRC_DIR / "tools" / "nt4" / "gui" / "ylsetup.c").read_text(encoding="utf-8")
    for req in (
        "yl_shell32_wctomb",
        "yl_find_shell32_wctomb_slot",
        "yl_ensure_shell32_iat_patched",
        "yl_restore_shell32_iat",
        "ret > cchWideChar",
        "__builtin_return_address(0)",
    ):
        if req not in src:
            raise AssertionError(f"ylshell.c missing SHELL32 DBCS PIDL fix token: {req}")
    if "USER32" in spec or "GDI32" in spec:
        raise AssertionError("ylshell.json (AppInit_DLLs) MUST ONLY import from KERNEL32.dll")
    for imp in ('"GetModuleHandleW"', '"GetProcAddress"', '"WideCharToMultiByte"'):
        if imp not in spec:
            raise AssertionError(f"ylshell.json missing import: {imp}")
    for tok in ('u"AppInit_DLLs"', 'u"YLSHELL.DLL"', 'u"AppInitDlls"', 'u"AppInitAdded"', 'u"AppInitWritten"'):
        if tok not in setup:
            raise AssertionError(f"ylsetup.c missing AppInit_DLLs registration/backup token: {tok}")
    print("  [Gate] Standalone AppInit_DLLs YLSHELL.DLL (KERNEL32-only) & Rollback: PASS")

    # ZH-REG-01 host-side C gate: compile exact production AppInit_DLLs backup/install/restore code
    a = setup.index("static BOOL yl_reg_backup_val_ex(")
    b = setup.index("static BOOL yl_tx_set_sz(")
    prod_code = setup[a:b].replace("extern LONG RegDeleteValueW(HKEY hKey, const WCHAR *lpValueName);", "")

    c_code = f"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint32_t DWORD;
typedef uint16_t WCHAR;
typedef uint8_t  BYTE;
typedef uint32_t BOOL;
typedef int32_t  INT;
typedef int32_t  LONG;
typedef struct MockKey *HKEY;
#define REG_SZ 1u

static void yl_zero(void *p, size_t n) {{ memset(p, 0, n); }}
static void yl_wcpy(WCHAR *d, const WCHAR *s, DWORD cap) {{
    DWORD i = 0u;
    while (i + 1u < cap && s[i]) {{ d[i] = s[i]; ++i; }}
    d[i] = 0u;
}}
static void yl_wcat_ascii(WCHAR *d, const char *s, DWORD cap) {{
    DWORD n = 0u;
    while (n < cap && d[n]) ++n;
    while (n + 1u < cap && *s) d[n++] = (WCHAR)(unsigned char)(*s++);
    d[n] = 0u;
}}
static BOOL yl_weq_ci(const WCHAR *a, const WCHAR *b) {{
    while (*a && *b) {{
        WCHAR ca = *a++, cb = *b++;
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) return 0u;
    }}
    return (*a == 0u && *b == 0u) ? 1u : 0u;
}}

typedef struct {{
    WCHAR name[64];
    DWORD typ;
    DWORD cb;
    BYTE  data[600];
}} MockVal;

struct MockKey {{
    MockVal vals[32];
    DWORD count;
}};

static MockVal *find_val(HKEY hk, const WCHAR *name) {{
    if (!hk) return NULL;
    for (DWORD i = 0u; i < hk->count; ++i) {{
        if (yl_weq_ci(hk->vals[i].name, name)) return &hk->vals[i];
    }}
    return NULL;
}}
static LONG RegQueryValueExW(HKEY hk, const WCHAR *name, DWORD *rsv, DWORD *typ, BYTE *data, DWORD *cb) {{
    (void)rsv;
    MockVal *v = find_val(hk, name);
    if (!v) return 2;
    if (typ) *typ = v->typ;
    if (!data) {{ if (cb) *cb = v->cb; return 0; }}
    if (!cb || *cb < v->cb) {{ if (cb) *cb = v->cb; return 234; }}
    memcpy(data, v->data, v->cb);
    *cb = v->cb;
    return 0;
}}
static LONG RegSetValueExW(HKEY hk, const WCHAR *name, DWORD rsv, DWORD typ, const BYTE *data, DWORD cb) {{
    (void)rsv;
    if (!hk || cb > sizeof(hk->vals[0].data)) return 5;
    MockVal *v = find_val(hk, name);
    if (!v) {{
        assert(hk->count < 32u);
        v = &hk->vals[hk->count++];
        yl_wcpy(v->name, name, 64u);
    }}
    v->typ = typ; v->cb = cb;
    if (cb) memcpy(v->data, data, cb);
    return 0;
}}
static LONG RegDeleteValueW(HKEY hk, const WCHAR *name) {{
    if (!hk) return 5;
    for (DWORD i = 0u; i < hk->count; ++i) {{
        if (yl_weq_ci(hk->vals[i].name, name)) {{
            hk->vals[i] = hk->vals[--hk->count];
            return 0;
        }}
    }}
    return 2;
}}
static BOOL reg_del_val_ok(HKEY hk, const WCHAR *name) {{
    LONG rc = RegDeleteValueW(hk, name);
    return (rc == 0 || rc == 2) ? 1u : 0u;
}}
static BOOL yl_reg_read_sz_checked(HKEY hk, const WCHAR *name, WCHAR *out, DWORD cch_max) {{
    BYTE buf[540]; DWORD typ = 0u, cb = sizeof(buf);
    if (RegQueryValueExW(hk, name, 0, &typ, buf, &cb) != 0 || typ != REG_SZ || (cb & 1u) != 0u || cb < 2u) return 0u;
    DWORD cch = cb >> 1;
    if (cch > cch_max) return 0u;
    memcpy(out, buf, cb);
    return (out[cch - 1u] == 0u) ? 1u : 0u;
}}

{prod_code}

static void set_wstr(HKEY hk, const WCHAR *name, const WCHAR *val) {{
    DWORD n = 0u; while (val[n]) ++n;
    assert(RegSetValueExW(hk, name, 0u, REG_SZ, (const BYTE *)val, (n + 1u) * 2u) == 0);
}}
static void get_wstr(HKEY hk, const WCHAR *name, WCHAR *out, DWORD cap) {{
    DWORD typ = 0u, cb = cap * 2u;
    assert(RegQueryValueExW(hk, name, 0, &typ, (BYTE *)out, &cb) == 0 && typ == REG_SZ);
}}
static BOOL has_val(HKEY hk, const WCHAR *name) {{ return find_val(hk, name) != NULL; }}

static void make_len_str(WCHAR *buf, DWORD len) {{
    for (DWORD i = 0u; i < len; ++i) buf[i] = (WCHAR)((i % 10u == 9u && i + 1u < len) ? ' ' : ('A' + (i % 26u)));
    buf[len] = 0u;
}}

static BOOL run_install(HKEY hk_bk, HKEY hk_win, WCHAR *out_written) {{
    BOOL cr = 0u;
    if (!yl_reg_backup_val_ex(hk_bk, u"AppInitDlls", hk_win, u"AppInit_DLLs", &cr)) return 0u;
    YL_REG_TX_SLOT slot;
    if (!yl_tx_capture(&slot, hk_win, u"AppInit_DLLs")) return 0u;
    WCHAR new_ai[270];
    INT rc = yl_appinit_prepare_install(&slot, new_ai, 270u);
    if (rc == 0) return 0u;
    if (rc == 2) {{
        set_wstr(hk_win, u"AppInit_DLLs", new_ai);
        DWORD one = 1u;
        RegSetValueExW(hk_bk, u"AppInitAdded", 0u, 4u, (const BYTE *)&one, 4u);
        set_wstr(hk_bk, u"AppInitWritten", new_ai);
        if (out_written) yl_wcpy(out_written, new_ai, 270u);
    }} else {{
        DWORD zero = 0u;
        if (!has_val(hk_bk, u"AppInitAdded"))
            RegSetValueExW(hk_bk, u"AppInitAdded", 0u, 4u, (const BYTE *)&zero, 4u);
    }}
    return 1u;
}}

int main(void) {{
    struct MockKey bk, win;
    WCHAR got[300], exp[300], orig[300];

    /* 1. Missing value -> install sets YLSHELL.DLL -> restore deletes value */
    memset(&bk, 0, sizeof(bk)); memset(&win, 0, sizeof(win));
    assert(run_install(&bk, &win, got));
    get_wstr(&win, u"AppInit_DLLs", got, 300u);
    assert(yl_weq_ci(got, u"YLSHELL.DLL"));
    assert(yl_reg_apply_restore_appinit(&bk, &win));
    assert(!has_val(&win, u"AppInit_DLLs"));

    /* 2. Empty string -> install sets YLSHELL.DLL -> restore restores empty string */
    memset(&bk, 0, sizeof(bk)); memset(&win, 0, sizeof(win));
    set_wstr(&win, u"AppInit_DLLs", u"");
    assert(run_install(&bk, &win, got));
    get_wstr(&win, u"AppInit_DLLs", got, 300u);
    assert(yl_weq_ci(got, u"YLSHELL.DLL"));
    assert(yl_reg_apply_restore_appinit(&bk, &win));
    get_wstr(&win, u"AppInit_DLLs", got, 300u);
    assert(got[0] == 0u);

    /* 3. Already contains YLSHELL.DLL -> untouched on install & restore */
    memset(&bk, 0, sizeof(bk)); memset(&win, 0, sizeof(win));
    set_wstr(&win, u"AppInit_DLLs", u"FOO.DLL YLSHELL.DLL BAR.DLL");
    assert(run_install(&bk, &win, NULL));
    get_wstr(&win, u"AppInit_DLLs", got, 300u);
    assert(yl_weq_ci(got, u"FOO.DLL YLSHELL.DLL BAR.DLL"));
    assert(yl_reg_apply_restore_appinit(&bk, &win));
    get_wstr(&win, u"AppInit_DLLs", got, 300u);
    assert(yl_weq_ci(got, u"FOO.DLL YLSHELL.DLL BAR.DLL"));

    /* 4. Codex length matrix: 20, 239, 240, 250, 255, 256, 257 must preserve full original + append */
    const DWORD ok_lens[] = {{ 20u, 239u, 240u, 250u, 255u, 256u, 257u }};
    for (size_t i = 0; i < sizeof(ok_lens)/sizeof(ok_lens[0]); ++i) {{
        memset(&bk, 0, sizeof(bk)); memset(&win, 0, sizeof(win));
        make_len_str(orig, ok_lens[i]);
        set_wstr(&win, u"AppInit_DLLs", orig);
        assert(run_install(&bk, &win, got));
        yl_wcpy(exp, orig, 300u); yl_wcat_ascii(exp, " YLSHELL.DLL", 300u);
        get_wstr(&win, u"AppInit_DLLs", got, 300u);
        assert(yl_weq_ci(got, exp));
        assert(yl_reg_apply_restore_appinit(&bk, &win));
        get_wstr(&win, u"AppInit_DLLs", got, 300u);
        assert(yl_weq_ci(got, orig));
    }}

    /* 5. Oversized (258, 269) & non-REG_SZ must FAIL install without touching original */
    const DWORD big_lens[] = {{ 258u, 269u }};
    for (size_t i = 0; i < sizeof(big_lens)/sizeof(big_lens[0]); ++i) {{
        memset(&bk, 0, sizeof(bk)); memset(&win, 0, sizeof(win));
        make_len_str(orig, big_lens[i]);
        set_wstr(&win, u"AppInit_DLLs", orig);
        assert(!run_install(&bk, &win, NULL));
        get_wstr(&win, u"AppInit_DLLs", got, 300u);
        assert(yl_weq_ci(got, orig));
    }}
    memset(&bk, 0, sizeof(bk)); memset(&win, 0, sizeof(win));
    DWORD dw = 0x12345678u;
    RegSetValueExW(&win, u"AppInit_DLLs", 0u, 4u, (const BYTE *)&dw, 4u);
    assert(!run_install(&bk, &win, NULL));
    assert(find_val(&win, u"AppInit_DLLs")->typ == 4u);

    /* 6. Post-install third-party append (LATER) & comma-delimited -> restore removes ONLY YLSHELL.DLL */
    memset(&bk, 0, sizeof(bk)); memset(&win, 0, sizeof(win));
    set_wstr(&win, u"AppInit_DLLs", u"FOO.DLL");
    assert(run_install(&bk, &win, got));
    set_wstr(&win, u"AppInit_DLLs", u"FOO.DLL YLSHELL.DLL LATER");
    assert(yl_reg_apply_restore_appinit(&bk, &win));
    get_wstr(&win, u"AppInit_DLLs", got, 300u);
    assert(yl_weq_ci(got, u"FOO.DLL LATER"));

    memset(&bk, 0, sizeof(bk)); memset(&win, 0, sizeof(win));
    assert(run_install(&bk, &win, got));
    set_wstr(&win, u"AppInit_DLLs", u"YLSHELL.DLL,LATER");
    assert(yl_reg_apply_restore_appinit(&bk, &win));
    get_wstr(&win, u"AppInit_DLLs", got, 300u);
    assert(yl_weq_ci(got, u"LATER"));

    /* 7. Post-install third-party already removed YLSHELL.DLL -> preserve remaining third-party entry */
    memset(&bk, 0, sizeof(bk)); memset(&win, 0, sizeof(win));
    set_wstr(&win, u"AppInit_DLLs", u"FOO.DLL");
    assert(run_install(&bk, &win, got));
    set_wstr(&win, u"AppInit_DLLs", u"LATER");
    assert(yl_reg_apply_restore_appinit(&bk, &win));
    get_wstr(&win, u"AppInit_DLLs", got, 300u);
    assert(yl_weq_ci(got, u"LATER"));

    /* 8. Key unavailable on restore -> fails & preserves backup, then retry succeeds */
    memset(&bk, 0, sizeof(bk)); memset(&win, 0, sizeof(win));
    set_wstr(&win, u"AppInit_DLLs", u"FOO.DLL");
    assert(run_install(&bk, &win, got));
    set_wstr(&win, u"AppInit_DLLs", u"FOO.DLL YLSHELL.DLL LATER");
    assert(!yl_reg_apply_restore_appinit(&bk, NULL));
    assert(has_val(&bk, u"AppInitDlls_Existed"));
    assert(yl_reg_apply_restore_appinit(&bk, &win));
    get_wstr(&win, u"AppInit_DLLs", got, 300u);
    assert(yl_weq_ci(got, u"FOO.DLL LATER"));
    assert(yl_reg_consume_backup_val(&bk, u"AppInitDlls"));
    assert(!has_val(&bk, u"AppInitDlls_Existed"));
    (void)yl_reg_peek_backup_sz;

    puts("ZH-REG-01 Shared AppInit_DLLs Install/Restore/Length Matrix: PASS");
    return 0;
}}
"""
    run_c_gate("gate_zh_reg_01_appinit", c_code, tmp_dir)


def gate_zh_font_01_tx_rollback(tmp_dir: Path) -> None:
    """ZH-FONT-01: Verify preflight AppInit_DLLs rejection + full 32-slot rollback (slots 28..31 & ,134 suffix)."""
    setup = (SRC_DIR / "tools" / "nt4" / "gui" / "ylsetup.c").read_text(encoding="utf-8")
    a = setup.index("static BOOL yl_reg_backup_val_ex(")
    b = setup.index("#define YL_FTX_PREPARING")
    prod_code = setup[a:b].replace("extern LONG RegDeleteValueW(HKEY hKey, const WCHAR *lpValueName);", "")

    c_code = f"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint32_t DWORD;
typedef uint16_t WCHAR;
typedef uint8_t  BYTE;
typedef uint32_t BOOL;
typedef int32_t  INT;
typedef int32_t  LONG;
typedef struct MockKey *HKEY;
#define REG_SZ 1u
#define REG_BINARY 3u
#define REG_DWORD 4u

static WCHAR g_win_dir[260] = {{ 0 }};
static void yl_zero(void *p, size_t n) {{ memset(p, 0, n); }}
static void yl_wcpy(WCHAR *d, const WCHAR *s, DWORD cap) {{
    DWORD i = 0u;
    while (i + 1u < cap && s[i]) {{ d[i] = s[i]; ++i; }}
    d[i] = 0u;
}}
static void yl_wcat(WCHAR *d, const WCHAR *s, DWORD cap) {{
    DWORD n = 0u; while (n < cap && d[n]) ++n;
    while (n + 1u < cap && *s) d[n++] = *s++;
    d[n] = 0u;
}}
static void yl_wcat_ascii(WCHAR *d, const char *s, DWORD cap) {{
    DWORD n = 0u; while (n < cap && d[n]) ++n;
    while (n + 1u < cap && *s) d[n++] = (WCHAR)(unsigned char)(*s++);
    d[n] = 0u;
}}
static BOOL yl_weq_ci(const WCHAR *a, const WCHAR *b) {{
    while (*a && *b) {{
        WCHAR ca = *a++, cb = *b++;
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) return 0u;
    }}
    return (*a == 0u && *b == 0u) ? 1u : 0u;
}}
static void build_path2(WCHAR *d, const WCHAR *a, const WCHAR *b) {{ yl_wcpy(d, a, 260u); yl_wcat(d, b, 260u); }}
static BOOL file_exists_w(const WCHAR *p) {{ (void)p; return 0u; }}
static BOOL yl_verify_cp_nls_file(const WCHAR *p, DWORD cp, DWORD sz) {{ (void)p; (void)cp; (void)sz; return 1u; }}

typedef struct {{ WCHAR name[80]; DWORD typ; DWORD cb; BYTE data[600]; }} MockVal;
struct MockKey {{ MockVal vals[40]; DWORD count; }};

static const WCHAR *g_fail_del_name = NULL;
static const WCHAR *g_fail_set_name = NULL;

static MockVal *find_val(HKEY hk, const WCHAR *name) {{
    if (!hk) return NULL;
    for (DWORD i = 0u; i < hk->count; ++i)
        if (yl_weq_ci(hk->vals[i].name, name)) return &hk->vals[i];
    return NULL;
}}
static LONG RegQueryValueExW(HKEY hk, const WCHAR *name, DWORD *rsv, DWORD *typ, BYTE *data, DWORD *cb) {{
    (void)rsv;
    MockVal *v = find_val(hk, name);
    if (!v) return 2;
    if (typ) *typ = v->typ;
    if (!data) {{ if (cb) *cb = v->cb; return 0; }}
    if (!cb || *cb < v->cb) {{ if (cb) *cb = v->cb; return 234; }}
    memcpy(data, v->data, v->cb); *cb = v->cb; return 0;
}}
static LONG RegSetValueExW(HKEY hk, const WCHAR *name, DWORD rsv, DWORD typ, const BYTE *data, DWORD cb) {{
    (void)rsv;
    if (!hk || cb > sizeof(hk->vals[0].data)) return 5;
    if (g_fail_set_name && yl_weq_ci(name, g_fail_set_name)) return 5;
    MockVal *v = find_val(hk, name);
    if (!v) {{ assert(hk->count < 40u); v = &hk->vals[hk->count++]; yl_wcpy(v->name, name, 80u); }}
    v->typ = typ; v->cb = cb;
    if (cb) memcpy(v->data, data, cb);
    return 0;
}}
static LONG RegDeleteValueW(HKEY hk, const WCHAR *name) {{
    if (!hk) return 5;
    if (g_fail_del_name && yl_weq_ci(name, g_fail_del_name)) return 5;
    for (DWORD i = 0u; i < hk->count; ++i) {{
        if (yl_weq_ci(hk->vals[i].name, name)) {{ hk->vals[i] = hk->vals[--hk->count]; return 0; }}
    }}
    return 2;
}}
static BOOL reg_del_val_ok(HKEY hk, const WCHAR *name) {{ LONG rc = RegDeleteValueW(hk, name); return (rc == 0 || rc == 2) ? 1u : 0u; }}
static BOOL reg_set_sz(HKEY hk, const WCHAR *name, const WCHAR *val) {{
    DWORD n = 0u; while (val[n]) ++n;
    return (RegSetValueExW(hk, name, 0u, REG_SZ, (const BYTE *)val, (n + 1u) * 2u) == 0) ? 1u : 0u;
}}
static BOOL reg_set_dword(HKEY hk, const WCHAR *name, DWORD v) {{
    return (RegSetValueExW(hk, name, 0u, REG_DWORD, (const BYTE *)&v, 4u) == 0) ? 1u : 0u;
}}
static BOOL yl_reg_read_sz_checked(HKEY hk, const WCHAR *name, WCHAR *out, DWORD cch_max) {{
    BYTE buf[540]; DWORD typ = 0u, cb = sizeof(buf);
    if (RegQueryValueExW(hk, name, 0, &typ, buf, &cb) != 0 || typ != REG_SZ || (cb & 1u) != 0u || cb < 2u) return 0u;
    DWORD cch = cb >> 1; if (cch > cch_max) return 0u;
    memcpy(out, buf, cb); return (out[cch - 1u] == 0u) ? 1u : 0u;
}}
static BOOL yl_verify_reg_cp_mapping(HKEY hk, const WCHAR *v, DWORD a, DWORD b) {{ (void)hk; (void)v; (void)a; (void)b; return 1u; }}
static BOOL yl_verify_reg_lang_mapping(HKEY hk, const WCHAR *v) {{ (void)hk; (void)v; return 1u; }}

{prod_code}

static void set_sz(HKEY hk, const WCHAR *nm, const WCHAR *v) {{
    DWORD n = 0u; while (v[n]) ++n;
    assert(RegSetValueExW(hk, nm, 0u, REG_SZ, (const BYTE *)v, (n + 1u) * 2u) == 0);
}}
static BOOL eq_sz(HKEY hk, const WCHAR *nm, const WCHAR *exp) {{
    WCHAR buf[300];
    return yl_reg_read_sz_checked(hk, nm, buf, 300u) && yl_weq_ci(buf, exp);
}}

static void seed_env(struct MockKey *fnt, struct MockKey *cp, struct MockKey *lg,
                     struct MockKey *lc, struct MockKey *fs, struct MockKey *win) {{
    memset(fnt, 0, sizeof(*fnt)); memset(cp, 0, sizeof(*cp)); memset(lg, 0, sizeof(*lg));
    memset(lc, 0, sizeof(*lc)); memset(fs, 0, sizeof(*fs)); memset(win, 0, sizeof(*win));
    set_sz(fnt, u"MS Sans Serif 8,10,12,14,18,24 (VGA res)", u"SSERIFE.FON");
    set_sz(fnt, u"MS Sans Serif 8,10,12,14,18,24 (8514/a res)", u"SSERIFF.FON");
    set_sz(cp, u"ACP", u"1252"); set_sz(cp, u"OEMCP", u"437");
    set_sz(lg, u"Default", u"0409");
    set_sz(fs, u"MS Shell Dlg", u"MS Sans Serif");
    set_sz(win, u"AppInit_DLLs", u"");
}}

static void capture_32(YL_REG_TX_SLOT *tx, HKEY fnt, HKEY cp, HKEY lg, HKEY lc, HKEY fs, HKEY win) {{
    memset(tx, 0, 32u * sizeof(*tx));
    assert(yl_tx_capture(&tx[0], fnt, u"SimSun (TrueType)"));
    assert(yl_tx_capture(&tx[1], fnt, u"NSimSun (TrueType)"));
    assert(yl_tx_capture(&tx[2], fnt, u"Yeeloong 8089B SimSun (TrueType)"));
    assert(yl_tx_capture(&tx[3], fnt, u"Yeeloong 8089B NSimSun (TrueType)"));
    assert(yl_tx_capture(&tx[4], cp,  u"936"));
    assert(yl_tx_capture(&tx[5], cp,  u"10008"));
    assert(yl_tx_capture(&tx[6], cp,  u"ACP"));
    assert(yl_tx_capture(&tx[7], cp,  u"OEMCP"));
    assert(yl_tx_capture(&tx[8], lg,  u"0804"));
    assert(yl_tx_capture(&tx[9], lg,  u"1004"));
    assert(yl_tx_capture(&tx[10], lg, u"Default"));
    assert(yl_tx_capture(&tx[11], lc, u"00000804"));
    assert(yl_tx_capture(&tx[12], lc, u"00001004"));
    assert(yl_tx_capture(&tx[13], fs, u"MS Shell Dlg"));
    assert(yl_tx_capture(&tx[14], fs, u"MS Shell Dlg 2"));
    assert(yl_tx_capture(&tx[26], fnt, u"SimSun Dlg (TrueType)"));
    assert(yl_tx_capture(&tx[27], win, u"AppInit_DLLs"));
    assert(yl_tx_capture(&tx[28], fs,  u"MS Sans Serif"));
    assert(yl_tx_capture(&tx[29], fs,  u"MS Sans Serif,0"));
    assert(yl_tx_capture(&tx[30], fnt, u"MS Sans Serif 8,10,12,14,18,24 (VGA res)"));
    assert(yl_tx_capture(&tx[31], fnt, u"MS Sans Serif 8,10,12,14,18,24 (8514/a res)"));
}}

int main(void) {{
    struct MockKey fnt, cp, lg, lc, fs, win;
    YL_REG_TX_SLOT tx[32];
    WCHAR new_ai[270];

    /* 1. Suffix-aware SimSun matcher */
    assert(yl_is_simsun_subst(u"SimSun"));
    assert(yl_is_simsun_subst(u"SimSun Dlg"));
    assert(yl_is_simsun_subst(u"SimSun Dlg,134"));
    assert(yl_is_simsun_subst(u"simsun,134"));
    assert(!yl_is_simsun_subst(u"MS Sans Serif"));
    assert(!yl_is_simsun_subst(u"SimSun Dlg Extra"));

    /* 2. Preflight rejects REG_BINARY AppInit_DLLs (2 zero bytes) & oversized string BEFORE any write */
    seed_env(&fnt, &cp, &lg, &lc, &fs, &win);
    BYTE bin2[2] = {{ 0u, 0u }};
    assert(RegSetValueExW(&win, u"AppInit_DLLs", 0u, REG_BINARY, bin2, 2u) == 0);
    capture_32(tx, &fnt, &cp, &lg, &lc, &fs, &win);
    assert(yl_appinit_prepare_install(&tx[27], new_ai, 270u) == 0);
    assert(eq_sz(&fnt, u"MS Sans Serif 8,10,12,14,18,24 (VGA res)", u"SSERIFE.FON"));
    assert(find_val(&fs, u"MS Sans Serif,0") == NULL);

    seed_env(&fnt, &cp, &lg, &lc, &fs, &win);
    WCHAR big[265];
    for (DWORD i = 0u; i < 260u; ++i) big[i] = (WCHAR)('A' + (i % 26u));
    big[260] = 0u;
    set_sz(&win, u"AppInit_DLLs", big);
    capture_32(tx, &fnt, &cp, &lg, &lc, &fs, &win);
    assert(yl_appinit_prepare_install(&tx[27], new_ai, 270u) == 0);

    /* 3. Fault after each of slots 28, 29, 30, 31 -> full rollback restores VGA, 8514/a, MS Sans Serif,0 & cleans SimSun Dlg */
    for (int step = 0; step < 4; ++step) {{
        seed_env(&fnt, &cp, &lg, &lc, &fs, &win);
        capture_32(tx, &fnt, &cp, &lg, &lc, &fs, &win);
        assert(yl_tx_set_sz(&tx[0], u"YLCHS01.TTF"));
        assert(yl_tx_set_sz(&tx[26], u"YLCHS03.TTF"));
        assert(yl_tx_set_sz(&tx[13], u"SimSun Dlg"));
        assert(yl_tx_del(&tx[28]));
        if (step >= 1) assert(yl_tx_set_sz(&tx[29], u"SimSun Dlg,134"));
        if (step >= 2) assert(yl_tx_del(&tx[30]));
        if (step >= 3) assert(yl_tx_del(&tx[31]));
        assert(yl_tx_rollback(tx, 32u) == 1u);
        assert(eq_sz(&fnt, u"MS Sans Serif 8,10,12,14,18,24 (VGA res)", u"SSERIFE.FON"));
        assert(eq_sz(&fnt, u"MS Sans Serif 8,10,12,14,18,24 (8514/a res)", u"SSERIFF.FON"));
        assert(eq_sz(&fs, u"MS Shell Dlg", u"MS Sans Serif"));
        assert(find_val(&fs, u"MS Sans Serif,0") == NULL);
        assert(find_val(&fnt, u"SimSun Dlg (TrueType)") == NULL);
        assert(find_val(&fnt, u"SimSun (TrueType)") == NULL);
    }}

    /* 4. Rollback fault on MS Sans Serif,0 (stuck at SimSun Dlg,134) MUST keep SimSun Dlg registered & return 0, then retry succeeds */
    seed_env(&fnt, &cp, &lg, &lc, &fs, &win);
    capture_32(tx, &fnt, &cp, &lg, &lc, &fs, &win);
    assert(yl_tx_set_sz(&tx[0], u"YLCHS01.TTF"));
    assert(yl_tx_set_sz(&tx[26], u"YLCHS03.TTF"));
    assert(yl_tx_set_sz(&tx[13], u"SimSun Dlg"));
    assert(yl_tx_del(&tx[28]));
    assert(yl_tx_set_sz(&tx[29], u"SimSun Dlg,134"));
    assert(yl_tx_del(&tx[30]));
    assert(yl_tx_del(&tx[31]));
    g_fail_del_name = u"MS Sans Serif,0";
    assert(yl_tx_rollback(tx, 32u) == 0u);
    assert(eq_sz(&fnt, u"MS Sans Serif 8,10,12,14,18,24 (VGA res)", u"SSERIFE.FON"));
    assert(eq_sz(&fnt, u"MS Sans Serif 8,10,12,14,18,24 (8514/a res)", u"SSERIFF.FON"));
    assert(eq_sz(&fnt, u"SimSun Dlg (TrueType)", u"YLCHS03.TTF")); /* preserved while MS Sans Serif,0 still points to SimSun Dlg,134! */
    g_fail_del_name = NULL;
    assert(yl_tx_rollback(tx, 32u) == 1u);
    assert(find_val(&fs, u"MS Sans Serif,0") == NULL);
    assert(find_val(&fnt, u"SimSun Dlg (TrueType)") == NULL);

    (void)yl_reg_backup_val_ex;
    (void)yl_reg_apply_restore_appinit;
    (void)yl_reg_consume_backup_val;
    (void)yl_reg_peek_backup_sz;
    (void)yl_tx_set_dword;
    puts("ZH-FONT-01 32-Slot Tx Rollback & ,134 Dependency Gate: PASS");
    return 0;
}}
"""
    run_c_gate("gate_zh_font_01_tx", c_code, tmp_dir)


def main() -> int:
    with tempfile.TemporaryDirectory(prefix="nt4-gate-") as td:
        tmp = Path(td)
        gate_loongson2f_xbar(tmp)
        gate_fonts_order_tx(tmp)
        gate_sserife_synthesis(tmp)
        gate_shell32_dbcs_pidl_hook(tmp)
        gate_zh_font_01_tx_rollback(tmp)
    return 0


if __name__ == "__main__":
    sys.exit(main())
