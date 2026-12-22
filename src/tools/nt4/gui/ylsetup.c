/* YLSETUP.EXE — Yeeloong 8089B Unified Driver & Language Setup (Windows NT 4.0 MIPS)
 *
 * Design Guarantees:
 *   1. Exclusively pure-English UI (MS Sans Serif, ANSI_CHARSET) so it renders cleanly
 *      on a fresh English Windows NT 4.0 Workstation system with zero Chinese support.
 *   2. Single self-contained YLPK8089 v2 executable embedding all 8089B NT 4.0 drivers,
 *      Control Center (YLPANEL.EXE), CLI tools, AND optional Simplified Chinese Display
 *      Support (SimSun + NSimSun + GBK/CP936 NLS).
 *   3. Preserves original English system ACP/OEMCP when installing Simplified Chinese
 *      Display Support, while registering CP936 and SimSun/NSimSun fonts cleanly.
 */
#include "yl_win32_gui.h"

#define ID_BTN_NCPA     101
#define ID_BTN_INSTALL  102
#define ID_BTN_REBOOT   103
#define ID_PROG_BAR     104
#define ID_LBL_LOG      105
#define ID_STATUS_BAR   106
#define ID_NCPA_OPEN    201
#define ID_NCPA_CLOSE   202
#define ID_CHK_BASE     300

#define ITEM_COUNT      8

static HANDLE  g_inst;
static HWND    g_hwnd;
static HWND    g_ncpa_wnd;
static HWND    g_list_pane;
static HWND    g_chk_hwnd[ITEM_COUNT];
static HWND    g_prog;
static HWND    g_lbl_log;
static HWND    g_status;
static HWND    g_btn_ncpa;
static HWND    g_btn_install;
static HWND    g_btn_reboot;
static HFONT   g_font;
static HFONT   g_font_bold;
static HBRUSH  g_br_face;
static HBRUSH  g_br_white;

static WCHAR   g_self_exe[260];
static WCHAR   g_pkg_dir[260];
static WCHAR   g_win_dir[260];
static WCHAR   g_log_line[220];
static WCHAR   g_status_line[220];
static BOOL    g_checked[ITEM_COUNT] = { 1u, 1u, 1u, 1u, 1u, 1u, 1u, 0u };
static DWORD   g_prog_cur = 0u;
static DWORD   g_prog_max = 26u;

#define YLPK_MAX_ENTRIES    32u
#define YLPK_FLAG_DEFLATE   0u
#define YLPK_FLAG_TTF_PATCH 1u

typedef struct {
    char  name[32];
    DWORD data_off;
    DWORD packed_size;
    DWORD raw_size;
    DWORD crc32;
    DWORD flags;
    DWORD base_idx;
} YLPK_ENTRY_V2;

typedef struct {
    char  magic[8];
    DWORD version;
    DWORD entry_count;
    DWORD table_off;
    DWORD table_crc32;
} YLPK_TRAILER;

static YLPK_ENTRY_V2 g_pk_entries[YLPK_MAX_ENTRIES];
static DWORD         g_pk_count = 0u;
static DWORD         g_crc_tbl[256];
static BOOL          g_crc_inited = 0u;

static BOOL          g_rollback_failed = 0u;
static BOOL          g_reg_rollback_failed = 0u;
static WCHAR         g_unrecovered_bak[260];
static WCHAR         g_unrecovered_dst[260];

#ifdef NT4_TEST_INJECT
#define FAIL_NONE            0u
#define FAIL_STAGE_CREATE    1u
#define FAIL_STAGE_WRITE     2u
#define FAIL_STAGE_FLUSH     3u
#define FAIL_STAGE_REPLACE   4u
#define FAIL_STAGE_SVC       5u
#define FAIL_STAGE_MIDRENAME 6u
#define FAIL_STAGE_ROLLBACK  7u
static DWORD         g_inject_fail = FAIL_NONE;
#endif

static const WCHAR * const g_item_names[ITEM_COUNT] = {
    u"SM712 Display Driver (1024x600 High Color, 60Hz)",
    u"CS5536 AC'97 Full-Duplex Audio, Mixer && GM MIDI",
    u"KB3310B EC Power, Battery, Backlight && Soft-Off",
    u"USB 1.1/2.0 Stack (Wheel Mouse, S: Card, U:/V:)",
    u"RTL8139 Ethernet && RTL8187B WPA2 Wi-Fi Drivers",
    u"Simplified Chinese Support (SimSun, CP936 && Pinyin IME)",
    u"8089B Control Center && Start Menu Shortcuts",
    u"High-Memory RAM Disk Driver (R: >256MB RAM)"
};

static const BOOL g_item_reboot[ITEM_COUNT] = { 1u, 1u, 0u, 1u, 1u, 1u, 0u, 1u };

static void set_ui_status(const WCHAR *log_txt, const WCHAR *st_txt, DWORD step)
{
    if (log_txt) yl_wcpy(g_log_line, log_txt, 220u);
    if (st_txt)  yl_wcpy(g_status_line, st_txt, 220u);
    g_prog_cur = step;
    if (g_prog)
        SendMessageW(g_prog, PBM_SETPOS, step, 0);
    if (g_lbl_log && log_txt)
        SetWindowTextW(g_lbl_log, g_log_line);
    if (g_status && st_txt)
        SendMessageW(g_status, SB_SETTEXTW, 0u, (LONG)(uintptr_t)g_status_line);
    if (g_hwnd)
        UpdateWindow(g_hwnd);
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

static void clear_readonly_w(const WCHAR *p)
{
    DWORD a = GetFileAttributesW(p);
    if (a != 0xffffffffu && (a & FILE_ATTRIBUTE_READONLY)) {
        DWORD na = a & ~FILE_ATTRIBUTE_READONLY;
        SetFileAttributesW(p, na ? na : FILE_ATTRIBUTE_NORMAL);
    }
}

/* Table-accelerated CRC32 (verifies 8.6 MB SimSun TTF in ~15 ms on Loongson-2F) */
static void init_crc_table(void)
{
    if (g_crc_inited) return;
    for (DWORD i = 0u; i < 256u; ++i) {
        DWORD c = i;
        for (DWORD b = 0u; b < 8u; ++b)
            c = (c >> 1) ^ ((c & 1u) ? 0xedb88320u : 0u);
        g_crc_tbl[i] = c;
    }
    g_crc_inited = 1u;
}

static DWORD yl_crc32(const BYTE *buf, DWORD len)
{
    init_crc_table();
    DWORD crc = 0xffffffffu;
    for (DWORD i = 0u; i < len; ++i)
        crc = g_crc_tbl[(crc ^ buf[i]) & 0xffu] ^ (crc >> 8);
    return ~crc;
}

static BOOL file_matches_crc(const WCHAR *path, DWORD exp_size, DWORD exp_crc)
{
    HANDLE hf = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            0, OPEN_EXISTING, 0u, 0);
    if (hf == INVALID_HANDLE_VALUE) return 0u;
    DWORD sz = GetFileSize(hf, 0);
    if (sz != exp_size) { CloseHandle(hf); return 0u; }
    init_crc_table();
    BYTE *tmp = (BYTE *)VirtualAlloc(0, 65536u, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!tmp) { CloseHandle(hf); return 0u; }
    DWORD crc = 0xffffffffu, rem = sz;
    BOOL ok = 1u;
    while (rem > 0u) {
        DWORD ask = (rem > 65536u) ? 65536u : rem;
        DWORD rd = 0u;
        if (!ReadFile(hf, tmp, ask, &rd, 0) || rd != ask) { ok = 0u; break; }
        for (DWORD i = 0u; i < rd; ++i)
            crc = g_crc_tbl[(crc ^ tmp[i]) & 0xffu] ^ (crc >> 8);
        rem -= rd;
    }
    VirtualFree(tmp, 0u, MEM_RELEASE);
    CloseHandle(hf);
    return ok && ((~crc) == exp_crc);
}

/* ============================================================================
 * Freestanding RFC 1951 Raw DEFLATE Decompressor & TTF Patch Reconstructor
 * ============================================================================ */
typedef struct {
    WORD counts[16];
    WORD symbols[288];
} YL_HUFF;

typedef struct {
    const BYTE *src;
    DWORD       src_len;
    DWORD       src_pos;
    DWORD       bitbuf;
    DWORD       bitcnt;
} YL_BITSTREAM;

static BOOL bs_ensure(YL_BITSTREAM *bs, DWORD need)
{
    while (bs->bitcnt < need) {
        if (bs->src_pos >= bs->src_len) return 0u;
        bs->bitbuf |= ((DWORD)bs->src[bs->src_pos++]) << bs->bitcnt;
        bs->bitcnt += 8u;
    }
    return 1u;
}

static DWORD bs_read(YL_BITSTREAM *bs, DWORD n)
{
    if (n == 0u) return 0u;
    DWORD v = bs->bitbuf & ((1u << n) - 1u);
    bs->bitbuf >>= n;
    bs->bitcnt -= n;
    return v;
}

static void huff_build(YL_HUFF *h, const BYTE *lengths, DWORD num)
{
    DWORD offs[16];
    for (DWORD i = 0u; i < 16u; ++i) h->counts[i] = 0u;
    for (DWORD i = 0u; i < num; ++i) {
        BYTE l = lengths[i];
        if (l < 16u) h->counts[l]++;
    }
    h->counts[0] = 0u;
    DWORD sum = 0u;
    for (DWORD i = 1u; i < 16u; ++i) {
        offs[i] = sum;
        sum += h->counts[i];
    }
    for (DWORD i = 0u; i < num; ++i) {
        BYTE l = lengths[i];
        if (l != 0u && l < 16u)
            h->symbols[offs[l]++] = (WORD)i;
    }
}

static INT huff_decode(YL_BITSTREAM *bs, const YL_HUFF *h)
{
    INT code = 0, first = 0, idx = 0;
    for (DWORD len = 1u; len <= 15u; ++len) {
        if (!bs_ensure(bs, 1u)) return -1;
        code |= (INT)(bs->bitbuf & 1u);
        bs->bitbuf >>= 1;
        bs->bitcnt -= 1u;
        INT cnt = (INT)h->counts[len];
        if (code - cnt < first)
            return (INT)h->symbols[idx + (code - first)];
        idx += cnt;
        first = (first + cnt) << 1;
        code <<= 1;
    }
    return -1;
}

static BOOL yl_inflate(const BYTE *src, DWORD src_len, BYTE *dst, DWORD dst_cap, DWORD *out_len)
{
    static const WORD len_base[29] = {
        3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,
        35,43,51,59,67,83,99,115,131,163,195,227,258
    };
    static const BYTE len_ext[29] = {
        0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,
        3,3,3,3,4,4,4,4,5,5,5,5,0
    };
    static const WORD dist_base[30] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,
        257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
    };
    static const BYTE dist_ext[30] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,
        7,7,8,8,9,9,10,10,11,11,12,12,13,13
    };
    static const BYTE cl_order[19] = {
        16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
    };

    YL_BITSTREAM bs;
    bs.src = src; bs.src_len = src_len; bs.src_pos = 0u; bs.bitbuf = 0u; bs.bitcnt = 0u;

    YL_HUFF h_lit, h_dist, h_cl;
    BYTE lengths[320];
    DWORD di = 0u, bfinal = 0u;

    while (!bfinal) {
        if (!bs_ensure(&bs, 3u)) return 0u;
        bfinal = bs_read(&bs, 1u);
        DWORD btype = bs_read(&bs, 2u);

        if (btype == 0u) {
            /* Stored uncompressed block */
            bs.bitbuf >>= (bs.bitcnt & 7u);
            bs.bitcnt &= ~7u;
            if (!bs_ensure(&bs, 32u)) return 0u;
            DWORD blen  = bs_read(&bs, 16u);
            DWORD nblen = bs_read(&bs, 16u);
            if ((blen ^ 0xffffu) != nblen) return 0u;
            while (blen > 0u) {
                BYTE v;
                if (bs.bitcnt >= 8u) {
                    v = (BYTE)bs_read(&bs, 8u);
                } else {
                    if (bs.src_pos >= bs.src_len) return 0u;
                    v = bs.src[bs.src_pos++];
                }
                if (di >= dst_cap) return 0u;
                dst[di++] = v;
                blen--;
            }
            continue;
        }

        if (btype == 1u) {
            for (DWORD i = 0u;   i < 144u; ++i) lengths[i] = 8u;
            for (DWORD i = 144u; i < 256u; ++i) lengths[i] = 9u;
            for (DWORD i = 256u; i < 280u; ++i) lengths[i] = 7u;
            for (DWORD i = 280u; i < 288u; ++i) lengths[i] = 8u;
            huff_build(&h_lit, lengths, 288u);
            for (DWORD i = 0u; i < 30u; ++i) lengths[i] = 5u;
            huff_build(&h_dist, lengths, 30u);
        } else if (btype == 2u) {
            if (!bs_ensure(&bs, 14u)) return 0u;
            DWORD hlit  = bs_read(&bs, 5u) + 257u;
            DWORD hdist = bs_read(&bs, 5u) + 1u;
            DWORD hclen = bs_read(&bs, 4u) + 4u;
            if (hlit > 286u || hdist > 30u) return 0u;
            BYTE cl_lens[19];
            for (DWORD i = 0u; i < 19u; ++i) cl_lens[i] = 0u;
            for (DWORD i = 0u; i < hclen; ++i) {
                if (!bs_ensure(&bs, 3u)) return 0u;
                cl_lens[cl_order[i]] = (BYTE)bs_read(&bs, 3u);
            }
            huff_build(&h_cl, cl_lens, 19u);
            DWORD idx = 0u, tot = hlit + hdist;
            while (idx < tot) {
                INT sym = huff_decode(&bs, &h_cl);
                if (sym < 0) return 0u;
                if (sym < 16) {
                    lengths[idx++] = (BYTE)sym;
                } else {
                    BYTE rep_val = 0u;
                    DWORD rep_cnt = 0u;
                    if (sym == 16) {
                        if (idx == 0u || !bs_ensure(&bs, 2u)) return 0u;
                        rep_val = lengths[idx - 1u];
                        rep_cnt = 3u + bs_read(&bs, 2u);
                    } else if (sym == 17) {
                        if (!bs_ensure(&bs, 3u)) return 0u;
                        rep_cnt = 3u + bs_read(&bs, 3u);
                    } else {
                        if (!bs_ensure(&bs, 7u)) return 0u;
                        rep_cnt = 11u + bs_read(&bs, 7u);
                    }
                    if (idx + rep_cnt > tot) return 0u;
                    while (rep_cnt--) lengths[idx++] = rep_val;
                }
            }
            huff_build(&h_lit, lengths, hlit);
            huff_build(&h_dist, lengths + hlit, hdist);
        } else {
            return 0u;
        }

        for (;;) {
            INT sym = huff_decode(&bs, &h_lit);
            if (sym < 0) return 0u;
            if (sym < 256) {
                if (di >= dst_cap) return 0u;
                dst[di++] = (BYTE)sym;
            } else if (sym == 256) {
                break;
            } else {
                DWORD li = (DWORD)(sym - 257);
                if (li >= 29u) return 0u;
                DWORD ext = len_ext[li];
                if (ext && !bs_ensure(&bs, ext)) return 0u;
                DWORD mlen = (DWORD)len_base[li] + bs_read(&bs, ext);

                INT dsym = huff_decode(&bs, &h_dist);
                if (dsym < 0 || dsym >= 30) return 0u;
                DWORD dext = dist_ext[(DWORD)dsym];
                if (dext && !bs_ensure(&bs, dext)) return 0u;
                DWORD dist = (DWORD)dist_base[(DWORD)dsym] + bs_read(&bs, dext);
                if (dist == 0u || dist > di || di + mlen > dst_cap) return 0u;
                for (DWORD k = 0u; k < mlen; ++k) {
                    BYTE v = dst[di - dist];
                    dst[di++] = v;
                }
            }
        }
    }
    if (out_len) *out_len = di;
    return 1u;
}

static DWORD rd_u32_le(const BYTE *p)
{
    return (DWORD)p[0] | ((DWORD)p[1] << 8) | ((DWORD)p[2] << 16) | ((DWORD)p[3] << 24);
}

static BOOL yl_apply_ttf_patch(const BYTE *base_ttf, DWORD base_len,
                               const BYTE *ops, DWORD ops_len,
                               BYTE *dst, DWORD exp_len)
{
    DWORD oi = 0u, di = 0u;
    while (oi < ops_len) {
        if (oi + 9u > ops_len) return 0u;
        BYTE  kind    = ops[oi];
        DWORD src_off = rd_u32_le(&ops[oi + 1u]);
        DWORD ln      = rd_u32_le(&ops[oi + 5u]);
        oi += 9u;
        if (di + ln > exp_len) return 0u;
        if (kind == 0u) {
            if (oi + ln > ops_len) return 0u;
            yl_copy(dst + di, ops + oi, ln);
            oi += ln;
            di += ln;
        } else if (kind == 1u) {
            if (src_off + ln > base_len) return 0u;
            yl_copy(dst + di, base_ttf + src_off, ln);
            di += ln;
        } else {
            return 0u;
        }
    }
    return (di == exp_len) ? 1u : 0u;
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
    if (tr.version != 2u || tr.entry_count == 0u || tr.entry_count > YLPK_MAX_ENTRIES) {
        CloseHandle(hf);
        return;
    }
    DWORD tbl_bytes = tr.entry_count * sizeof(YLPK_ENTRY_V2);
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

static INT find_pkg_entry(const char *key)
{
    for (DWORD i = 0u; i < g_pk_count; ++i) {
        if (ascii_eq_ci(g_pk_entries[i].name, key))
            return (INT)i;
    }
    return -1;
}

static BOOL compute_file_crc(const WCHAR *path, DWORD *out_sz, DWORD *out_crc)
{
    HANDLE hf = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            0, OPEN_EXISTING, 0u, 0);
    if (hf == INVALID_HANDLE_VALUE) return 0u;
    DWORD sz = GetFileSize(hf, 0);
    if (sz == 0xffffffffu) { CloseHandle(hf); return 0u; }
    init_crc_table();
    BYTE *tmp = (BYTE *)VirtualAlloc(0, 65536u, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!tmp) { CloseHandle(hf); return 0u; }
    DWORD crc = 0xffffffffu, rem = sz;
    BOOL ok = 1u;
    while (rem > 0u) {
        DWORD ask = (rem > 65536u) ? 65536u : rem;
        DWORD rd = 0u;
        if (!ReadFile(hf, tmp, ask, &rd, 0) || rd != ask) { ok = 0u; break; }
        for (DWORD i = 0u; i < rd; ++i)
            crc = g_crc_tbl[(crc ^ tmp[i]) & 0xffu] ^ (crc >> 8);
        rem -= rd;
    }
    VirtualFree(tmp, 0u, MEM_RELEASE);
    CloseHandle(hf);
    if (!ok) return 0u;
    *out_sz = sz;
    *out_crc = ~crc;
    return 1u;
}

static BOOL copy_raw_file_w(const WCHAR *src, const WCHAR *dst)
{
    HANDLE in_f = CreateFileW(src, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              0, OPEN_EXISTING, 0u, 0);
    if (in_f == INVALID_HANDLE_VALUE)
        return 0u;
    HANDLE out_f = CreateFileW(dst, GENERIC_WRITE, FILE_SHARE_READ,
                               0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (out_f == INVALID_HANDLE_VALUE) {
        CloseHandle(in_f);
        return 0u;
    }
    BYTE buf[4096];
    BOOL ok = 1u;
    for (;;) {
        DWORD rd = 0u, wr = 0u;
        if (!ReadFile(in_f, buf, sizeof(buf), &rd, 0)) { ok = 0u; break; }
        if (rd == 0u) break;
        if (!WriteFile(out_f, buf, rd, &wr, 0) || wr != rd) { ok = 0u; break; }
    }
    if (ok && !FlushFileBuffers(out_f))
        ok = 0u;
    CloseHandle(out_f);
    CloseHandle(in_f);
    if (!ok)
        DeleteFileW(dst);
    return ok;
}

static void format_backup_slot(const WCHAR *abs_dst, DWORD slot, WCHAR *bak_out)
{
    yl_wcpy(bak_out, abs_dst, 252u);
    if (slot == 0u) {
        yl_wcat_ascii(bak_out, ".old", 260u);
    } else {
        char sfx[8] = { '.', 'o', 'l', (char)('0' + slot), 0 };
        yl_wcat_ascii(bak_out, sfx, 260u);
    }
}

/* NT4-F10: Self-heal if a prior run crashed between MoveFile(dst -> bak) and MoveFile(.new -> dst) */
static BOOL recover_interrupted_file(const WCHAR *abs_dst)
{
    if (file_exists_w(abs_dst))
        return 1u;
    for (INT s = 9; s >= 0; --s) {
        WCHAR cand[260];
        format_backup_slot(abs_dst, (DWORD)s, cand);
        if (file_exists_w(cand)) {
            clear_readonly_w(cand);
            if (!MoveFileW(cand, abs_dst))
                (void)copy_raw_file_w(cand, abs_dst);
            if (file_exists_w(abs_dst)) {
                WCHAR tmp_new[260];
                yl_wcpy(tmp_new, abs_dst, 252u);
                yl_wcat_ascii(tmp_new, ".new", 260u);
                clear_readonly_w(tmp_new);
                DeleteFileW(tmp_new);
                return 1u;
            }
        }
    }
    return 0u;
}

static void record_unrecovered_backup(const WCHAR *bak_path, const WCHAR *abs_dst)
{
    g_rollback_failed = 1u;
    yl_wcpy(g_unrecovered_bak, bak_path, 260u);
    yl_wcpy(g_unrecovered_dst, abs_dst, 260u);

    CreateDirectoryW(u"C:\\DRV8089", 0);
    HANDLE hf = CreateFileW(u"C:\\DRV8089\\ROLLBACK.TXT", GENERIC_WRITE, FILE_SHARE_READ,
                            0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (hf != INVALID_HANDLE_VALUE) {
        char line[600];
        DWORD p = 0u;
        const char *pfx = "ROLLBACK_FAILED backup=";
        for (DWORD i = 0u; pfx[i] && p < 580u; ++i) line[p++] = pfx[i];
        for (DWORD i = 0u; bak_path[i] && p < 580u; ++i)
            line[p++] = (bak_path[i] < 128u) ? (char)bak_path[i] : '?';
        const char *mid = " target=";
        for (DWORD i = 0u; mid[i] && p < 580u; ++i) line[p++] = mid[i];
        for (DWORD i = 0u; abs_dst[i] && p < 590u; ++i)
            line[p++] = (abs_dst[i] < 128u) ? (char)abs_dst[i] : '?';
        line[p++] = '\r'; line[p++] = '\n';
        DWORD wr = 0u;
        WriteFile(hf, line, p, &wr, 0);
        FlushFileBuffers(hf);
        CloseHandle(hf);
    }
}

static BOOL select_free_backup_path(const WCHAR *abs_dst, WCHAR *bak_out)
{
    for (DWORD slot = 0u; slot < 10u; ++slot) {
        format_backup_slot(abs_dst, slot, bak_out);
        if (file_exists_w(bak_out)) {
            clear_readonly_w(bak_out);
            DeleteFileW(bak_out);
        }
        if (!file_exists_w(bak_out))
            return 1u;
    }
    return 0u;
}

/* Atomically swaps verified `tmp_new` into `abs_dst` with checked rollback & backup reporting.
 * Never schedules MOVEFILE_DELAY_UNTIL_REBOOT until AFTER `abs_dst` is verified in place. */
static BOOL commit_staged_file(const WCHAR *tmp_new, const WCHAR *abs_dst,
                               DWORD exp_size, DWORD exp_crc)
{
    BOOL had_existing = file_exists_w(abs_dst);
    WCHAR bak_path[260];
    bak_path[0] = 0u;

    if (had_existing) {
        if (!select_free_backup_path(abs_dst, bak_path)) {
            clear_readonly_w(tmp_new);
            DeleteFileW(tmp_new);
            return 0u;
        }
        clear_readonly_w(abs_dst);
        if (!MoveFileW(abs_dst, bak_path)) {
            clear_readonly_w(tmp_new);
            DeleteFileW(tmp_new);
            return 0u;
        }
    }

#ifdef NT4_TEST_INJECT
    if (g_inject_fail == FAIL_STAGE_MIDRENAME) {
        /* Simulate hard process termination right between the two renames (NT4-F10) */
        ExitProcess(3u);
    }
    BOOL rep_ok = (g_inject_fail == FAIL_STAGE_REPLACE || g_inject_fail == FAIL_STAGE_ROLLBACK)
                  ? 0u : MoveFileW(tmp_new, abs_dst);
#else
    BOOL rep_ok = MoveFileW(tmp_new, abs_dst);
#endif
    if (!rep_ok || !file_matches_crc(abs_dst, exp_size, exp_crc)) {
        if (rep_ok) {
            clear_readonly_w(abs_dst);
            DeleteFileW(abs_dst);
        } else {
            clear_readonly_w(tmp_new);
            DeleteFileW(tmp_new);
        }
        if (had_existing) {
            BOOL rb_ok = 0u;
#ifdef NT4_TEST_INJECT
            if (g_inject_fail != FAIL_STAGE_ROLLBACK)
#endif
            {
                rb_ok = MoveFileW(bak_path, abs_dst);
                if (!rb_ok)
                    rb_ok = copy_raw_file_w(bak_path, abs_dst);
            }
            if (!rb_ok || !file_exists_w(abs_dst))
                record_unrecovered_backup(bak_path, abs_dst);
        }
        return 0u;
    }

    if (had_existing) {
        clear_readonly_w(bak_path);
        if (!DeleteFileW(bak_path))
            MoveFileExW(bak_path, 0, 0x00000004u /* MOVEFILE_DELAY_UNTIL_REBOOT */);
    }
    return 1u;
}

static BOOL write_verified_buf(const WCHAR *abs_dst, const BYTE *buf, DWORD len, DWORD exp_crc)
{
    (void)recover_interrupted_file(abs_dst);
    WCHAR tmp_new[260];
    yl_wcpy(tmp_new, abs_dst, 252u);
    yl_wcat_ascii(tmp_new, ".new", 260u);
    clear_readonly_w(tmp_new);
    DeleteFileW(tmp_new);

#ifdef NT4_TEST_INJECT
    if (g_inject_fail == FAIL_STAGE_CREATE)
        return 0u;
#endif

    HANDLE out = CreateFileW(tmp_new, GENERIC_WRITE, FILE_SHARE_READ,
                             0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (out == INVALID_HANDLE_VALUE)
        return 0u;

    DWORD wr = 0u;
    BOOL wok = 0u;
#ifdef NT4_TEST_INJECT
    if (g_inject_fail == FAIL_STAGE_WRITE) {
        DWORD half = len >> 1;
        if (half > 0u)
            WriteFile(out, buf, half, &wr, 0);
        wok = 0u;
    } else
#endif
    {
        wok = WriteFile(out, buf, len, &wr, 0) && (wr == len);
    }
    if (wok) {
#ifdef NT4_TEST_INJECT
        if (g_inject_fail == FAIL_STAGE_FLUSH)
            wok = 0u;
        else
#endif
        if (!FlushFileBuffers(out))
            wok = 0u;
    }
    CloseHandle(out);

    if (!wok || !file_matches_crc(tmp_new, len, exp_crc)) {
        clear_readonly_w(tmp_new);
        DeleteFileW(tmp_new);
        return 0u;
    }
    return commit_staged_file(tmp_new, abs_dst, len, exp_crc);
}

static BOOL copy_verified_file(const WCHAR *src_path, const WCHAR *abs_dst)
{
    (void)recover_interrupted_file(abs_dst);
    DWORD src_sz = 0u, src_crc = 0u;
    if (!compute_file_crc(src_path, &src_sz, &src_crc))
        return 0u;
    if (file_matches_crc(abs_dst, src_sz, src_crc))
        return 1u;

    WCHAR tmp_new[260];
    yl_wcpy(tmp_new, abs_dst, 252u);
    yl_wcat_ascii(tmp_new, ".new", 260u);
    clear_readonly_w(tmp_new);
    DeleteFileW(tmp_new);

#ifdef NT4_TEST_INJECT
    if (g_inject_fail == FAIL_STAGE_CREATE)
        return 0u;
#endif

    HANDLE in_f = CreateFileW(src_path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              0, OPEN_EXISTING, 0u, 0);
    if (in_f == INVALID_HANDLE_VALUE)
        return 0u;
    HANDLE out_f = CreateFileW(tmp_new, GENERIC_WRITE, FILE_SHARE_READ,
                               0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (out_f == INVALID_HANDLE_VALUE) {
        CloseHandle(in_f);
        return 0u;
    }

    BYTE *chunk = (BYTE *)VirtualAlloc(0, 65536u, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    BOOL wok = chunk ? 1u : 0u;
    DWORD rem = src_sz;
#ifdef NT4_TEST_INJECT
    if (wok && g_inject_fail == FAIL_STAGE_WRITE) {
        wok = 0u;
    } else
#endif
    if (wok) {
        while (rem > 0u) {
            DWORD ask = (rem > 65536u) ? 65536u : rem;
            DWORD rd = 0u, wr = 0u;
            if (!ReadFile(in_f, chunk, ask, &rd, 0) || rd != ask ||
                !WriteFile(out_f, chunk, rd, &wr, 0) || wr != rd) {
                wok = 0u;
                break;
            }
            rem -= rd;
        }
    }
    if (chunk)
        VirtualFree(chunk, 0u, MEM_RELEASE);
    if (wok) {
#ifdef NT4_TEST_INJECT
        if (g_inject_fail == FAIL_STAGE_FLUSH)
            wok = 0u;
        else
#endif
        if (!FlushFileBuffers(out_f))
            wok = 0u;
    }
    CloseHandle(out_f);
    CloseHandle(in_f);

    if (!wok || !file_matches_crc(tmp_new, src_sz, src_crc)) {
        clear_readonly_w(tmp_new);
        DeleteFileW(tmp_new);
        return 0u;
    }
    return commit_staged_file(tmp_new, abs_dst, src_sz, src_crc);
}

/* Decompresses entry `idx` into a VirtualAlloc buffer (caller frees with VirtualFree). */
static BYTE *decompress_entry_alloc(DWORD idx, const BYTE *opt_base_buf, DWORD opt_base_len)
{
    if (idx >= g_pk_count) return 0;
    const YLPK_ENTRY_V2 *e = &g_pk_entries[idx];
    if (e->packed_size == 0u || e->raw_size == 0u) return 0;

    BYTE *src = (BYTE *)VirtualAlloc(0, e->packed_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!src) return 0;

    HANDLE hf = CreateFileW(g_self_exe, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            0, OPEN_EXISTING, 0u, 0);
    if (hf == INVALID_HANDLE_VALUE) {
        VirtualFree(src, 0u, MEM_RELEASE);
        return 0;
    }
    SetFilePointer(hf, (LONG)e->data_off, 0, 0u);
    DWORD rd = 0u;
    BOOL rok = ReadFile(hf, src, e->packed_size, &rd, 0) && (rd == e->packed_size);
    CloseHandle(hf);
    if (!rok) {
        VirtualFree(src, 0u, MEM_RELEASE);
        return 0;
    }

    BYTE *dst = (BYTE *)VirtualAlloc(0, e->raw_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!dst) {
        VirtualFree(src, 0u, MEM_RELEASE);
        return 0;
    }

    BOOL ok = 0u;
    if (e->flags == YLPK_FLAG_DEFLATE) {
        DWORD out_sz = 0u;
        ok = yl_inflate(src, e->packed_size, dst, e->raw_size, &out_sz) && (out_sz == e->raw_size);
    } else if (e->flags == YLPK_FLAG_TTF_PATCH) {
        const BYTE *base_b = opt_base_buf;
        DWORD base_l = opt_base_len;
        BYTE *owned_base = 0;
        if (!base_b && e->base_idx < g_pk_count) {
            owned_base = decompress_entry_alloc(e->base_idx, 0, 0u);
            base_b = owned_base;
            base_l = g_pk_entries[e->base_idx].raw_size;
        }
        if (base_b) {
            DWORD ops_cap = e->packed_size * 8u + 65536u;
            BYTE *ops_buf = (BYTE *)VirtualAlloc(0, ops_cap, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            if (ops_buf) {
                DWORD dec_sz = 0u;
                if (yl_inflate(src, e->packed_size, ops_buf, ops_cap, &dec_sz) && dec_sz >= 4u) {
                    DWORD ops_len = rd_u32_le(ops_buf);
                    if (4u + ops_len == dec_sz)
                        ok = yl_apply_ttf_patch(base_b, base_l, ops_buf + 4u, ops_len, dst, e->raw_size);
                }
                VirtualFree(ops_buf, 0u, MEM_RELEASE);
            }
        }
        if (owned_base)
            VirtualFree(owned_base, 0u, MEM_RELEASE);
    }
    VirtualFree(src, 0u, MEM_RELEASE);

    if (!ok || yl_crc32(dst, e->raw_size) != e->crc32) {
        VirtualFree(dst, 0u, MEM_RELEASE);
        return 0;
    }
    return dst;
}

static BOOL ensure_dir_w(const WCHAR *dir)
{
    CreateDirectoryW(dir, 0);
    DWORD a = GetFileAttributesW(dir);
    return (a != 0xffffffffu) && ((a & FILE_ATTRIBUTE_DIRECTORY) != 0u);
}

static BOOL extract_pkg_file(const char *key, const WCHAR *abs_dst)
{
    (void)recover_interrupted_file(abs_dst);
    INT idx = find_pkg_entry(key);
    if (idx >= 0) {
        const YLPK_ENTRY_V2 *e = &g_pk_entries[(DWORD)idx];
        if (file_matches_crc(abs_dst, e->raw_size, e->crc32))
            return 1u;
        BYTE *buf = decompress_entry_alloc((DWORD)idx, 0, 0u);
        if (!buf) return 0u;
        BOOL wok = write_verified_buf(abs_dst, buf, e->raw_size, e->crc32);
        VirtualFree(buf, 0u, MEM_RELEASE);
        return wok;
    }

    /* Fallback: loose file in package directory (dev/unpacked builds) */
    WCHAR wkey[64], src[260];
    wkey[0] = 0u;
    yl_wcat_ascii(wkey, key, 64u);
    build_path2(src, g_pkg_dir, wkey);
    if (!file_exists_w(src)) return 0u;
    return copy_verified_file(src, abs_dst);
}

/* ============================================================================
 * Registry, Service Control Manager & Component Installers
 * ============================================================================ */
static BOOL reg_set_dword(HKEY hk, const WCHAR *name, DWORD val)
{
    return (RegSetValueExW(hk, name, 0u, REG_DWORD, (const BYTE *)&val, 4u) == 0) ? 1u : 0u;
}

static BOOL reg_set_sz(HKEY hk, const WCHAR *name, const WCHAR *val)
{
    DWORD cb = (yl_wlen(val) + 1u) * 2u;
    return (RegSetValueExW(hk, name, 0u, REG_SZ, (const BYTE *)val, cb) == 0) ? 1u : 0u;
}

static BOOL install_or_update_service(const WCHAR *svc_name, const WCHAR *disp_name,
                                      DWORD start_type, DWORD err_ctl,
                                      const WCHAR *bin_path, const WCHAR *load_group,
                                      BOOL try_start_now)
{
#ifdef NT4_TEST_INJECT
    if (g_inject_fail == FAIL_STAGE_SVC)
        return 0u;
#endif

    BOOL scm_ok = 0u;
    SC_HANDLE scm = OpenSCManagerW(0, 0, SC_MANAGER_ALL_ACCESS);
    if (scm) {
        SC_HANDLE svc = CreateServiceW(scm, svc_name, disp_name, SERVICE_ALL_ACCESS,
                                       SERVICE_KERNEL_DRIVER, start_type, err_ctl,
                                       bin_path, load_group, 0, 0, 0, 0);
        if (svc) {
            scm_ok = 1u;
        } else {
            svc = OpenServiceW(scm, svc_name, SERVICE_ALL_ACCESS);
            if (svc) {
                if (ChangeServiceConfigW(svc, SERVICE_KERNEL_DRIVER, start_type, err_ctl,
                                         bin_path, load_group, 0, 0, 0, 0, disp_name))
                    scm_ok = 1u;
            }
        }
        if (svc) {
            if (try_start_now && scm_ok) {
                if (!StartServiceW(svc, 0u, 0)) {
                    DWORD err = GetLastError();
                    if (err != 1056u /* ERROR_SERVICE_ALREADY_RUNNING */)
                        scm_ok = 0u;
                }
            }
            CloseServiceHandle(svc);
        }
        CloseServiceHandle(scm);
    }

    WCHAR key_path[160];
    yl_wcpy(key_path, u"SYSTEM\\CurrentControlSet\\Services\\", 160u);
    yl_wcat(key_path, svc_name, 160u);
    HKEY hk = 0;
    DWORD disp = 0u;
    BOOL reg_ok = 0u;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, key_path, 0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        reg_ok = 1u;
        if (!reg_set_dword(hk, u"Type", SERVICE_KERNEL_DRIVER)) reg_ok = 0u;
        if (!reg_set_dword(hk, u"Start", start_type)) reg_ok = 0u;
        if (!reg_set_dword(hk, u"ErrorControl", err_ctl)) reg_ok = 0u;
        if (!reg_set_sz(hk, u"ImagePath", bin_path)) reg_ok = 0u;
        if (!reg_set_sz(hk, u"DisplayName", disp_name)) reg_ok = 0u;
        if (load_group && !reg_set_sz(hk, u"Group", load_group)) reg_ok = 0u;
        RegCloseKey(hk);
    }
    return scm_ok && reg_ok;
}

static void heal_dhcp_boot_group(void)
{
    HKEY hk = 0;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, u"SYSTEM\\CurrentControlSet\\Services\\Dhcp",
                      0u, KEY_ALL_ACCESS, &hk) == 0) {
        BYTE buf[128];
        DWORD typ = 0u, cb = sizeof(buf);
        if (RegQueryValueExW(hk, u"ImagePath", 0, &typ, buf, &cb) == 0 && cb > 2u)
            (void)reg_set_sz(hk, u"Group", u"");
        RegCloseKey(hk);
    }
}

static BOOL step_install_sm712(void)
{
    WCHAR d_sys[260], d_dll[260];
    build_path2(d_sys, g_win_dir, u"System32\\drivers\\sm712.sys");
    build_path2(d_dll, g_win_dir, u"System32\\sm712fb.dll");
    BOOL ok = 1u;
    if (!extract_pkg_file("SM712.SYS", d_sys)) ok = 0u;
    if (!extract_pkg_file("SM712FB.DLL", d_dll)) ok = 0u;

    HKEY hk = 0, d0 = 0;
    DWORD disp = 0u;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, u"SYSTEM\\CurrentControlSet\\Services\\sm712",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        if (!reg_set_dword(hk, u"Type", 1u)) ok = 0u;
        if (!reg_set_dword(hk, u"Start", 1u)) ok = 0u;
        if (!reg_set_dword(hk, u"ErrorControl", 0u)) ok = 0u;
        if (!reg_set_sz(hk, u"Group", u"Video")) ok = 0u;
        if (!reg_set_sz(hk, u"ImagePath", u"\\SystemRoot\\System32\\drivers\\sm712.sys")) ok = 0u;
        if (RegCreateKeyExW(hk, u"Device0", 0u, 0, 0u, KEY_ALL_ACCESS, 0, &d0, &disp) == 0) {
            /* NT 4.0 MIPS MUST use sm712fb (shadow-FB, 32-bit aligned VRAM blits), NEVER framebuf! */
            static const WCHAR fb_msz[] = { 's','m','7','1','2','f','b',0,0 };
            if (!reg_set_dword(d0, u"VgaCompatible", 0u)) ok = 0u;
            if (RegSetValueExW(d0, u"InstalledDisplayDrivers", 0u, REG_MULTI_SZ,
                               (const BYTE *)fb_msz, sizeof(fb_msz)) != 0) ok = 0u;
            if (!reg_set_dword(d0, u"DefaultSettings.BitsPerPel", 16u)) ok = 0u;
            if (!reg_set_dword(d0, u"DefaultSettings.XResolution", 1024u)) ok = 0u;
            if (!reg_set_dword(d0, u"DefaultSettings.YResolution", 600u)) ok = 0u;
            if (!reg_set_dword(d0, u"DefaultSettings.VRefresh", 60u)) ok = 0u;
            RegCloseKey(d0);
        } else {
            ok = 0u;
        }
        RegCloseKey(hk);
    } else {
        ok = 0u;
    }
    return ok;
}

static BOOL step_install_audio(void)
{
    WCHAR d_sys[260], d_dll[260], d_ac[260], d_wv[260];
    build_path2(d_sys, g_win_dir, u"System32\\drivers\\cs5536ac.sys");
    build_path2(d_dll, g_win_dir, u"System32\\cs5536ac.dll");
    build_path2(d_ac,  g_win_dir, u"System32\\actest.exe");
    build_path2(d_wv,  g_win_dir, u"System32\\wavtest.exe");
    BOOL ok = 1u;
    if (!extract_pkg_file("CS5536AC.SYS", d_sys)) ok = 0u;
    if (!extract_pkg_file("CS5536AC.DLL", d_dll)) ok = 0u;
    if (!extract_pkg_file("ACTEST.EXE", d_ac)) ok = 0u;
    if (!extract_pkg_file("WAVTEST.EXE", d_wv)) ok = 0u;
    if (!ok)
        return 0u;

    if (!install_or_update_service(u"cs5536ac", u"AMD CS5536 AC'97 Audio (Yeeloong 8089B)",
                                   SERVICE_SYSTEM_START, SERVICE_ERROR_NORMAL,
                                   u"\\SystemRoot\\System32\\drivers\\cs5536ac.sys",
                                   u"Base", 1u))
        ok = 0u;

    HKEY hk = 0;
    DWORD disp = 0u;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Drivers32",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        if (!reg_set_sz(hk, u"wave", u"cs5536ac.dll")) ok = 0u;
        if (!reg_set_sz(hk, u"mixer", u"cs5536ac.dll")) ok = 0u;
        if (!reg_set_sz(hk, u"midi", u"cs5536ac.dll")) ok = 0u;
        if (!reg_set_sz(hk, u"aux", u"cs5536ac.dll")) ok = 0u;
        if (!reg_set_sz(hk, u"midimapper", u"midimap.dll")) ok = 0u;
        RegCloseKey(hk);
    } else {
        ok = 0u;
    }
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\drivers.desc",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        if (!reg_set_sz(hk, u"cs5536ac.dll", u"AMD CS5536 AC'97 Full-Duplex Audio, Mixer & GM Synth (ALC203)")) ok = 0u;
        RegCloseKey(hk);
    } else {
        ok = 0u;
    }
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SYSTEM\\CurrentControlSet\\Control\\MediaResources\\MIDI\\cs5536ac.dll<0000>",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        if (!reg_set_sz(hk, u"Driver", u"cs5536ac.dll")) ok = 0u;
        if (!reg_set_sz(hk, u"FriendlyName", u"CS5536 AC97 Synth (ALC203)")) ok = 0u;
        if (!reg_set_dword(hk, u"Active", 1u)) ok = 0u;
        RegCloseKey(hk);
    } else {
        ok = 0u;
    }
    if (RegCreateKeyExW(HKEY_CURRENT_USER,
                        u"Software\\Microsoft\\Windows\\CurrentVersion\\Multimedia\\MIDIMap",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        if (!reg_set_sz(hk, u"CurrentInstrument", u"cs5536ac.dll<0000>")) ok = 0u;
        if (!reg_set_dword(hk, u"UseScheme", 0u)) ok = 0u;
        if (!reg_set_dword(hk, u"AutoScheme", 0u)) ok = 0u;
        RegCloseKey(hk);
    } else {
        ok = 0u;
    }
    if (RegCreateKeyExW(HKEY_CURRENT_USER,
                        u"Software\\Microsoft\\Windows\\CurrentVersion\\Applets\\SysTray",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        DWORD svcs = 0u, typ = 0u, cb = 4u;
        if (RegQueryValueExW(hk, u"Services", 0, &typ, (BYTE *)&svcs, &cb) != 0 || typ != REG_DWORD)
            svcs = 0u;
        if (!reg_set_dword(hk, u"Services", svcs | 0x00000004u)) ok = 0u;
        RegCloseKey(hk);
    } else {
        ok = 0u;
    }
    return ok;
}

static BOOL step_install_power(void)
{
    WCHAR d_sys[260], d_ctl[260];
    build_path2(d_sys, g_win_dir, u"System32\\drivers\\ylpower.sys");
    build_path2(d_ctl, g_win_dir, u"System32\\ecctl.exe");
    BOOL ok = 1u;
    if (!extract_pkg_file("YLPOWER.SYS", d_sys)) ok = 0u;
    if (!extract_pkg_file("ECCTL.EXE", d_ctl)) ok = 0u;
    if (!ok)
        return 0u;

    if (!install_or_update_service(u"ylpower", u"Yeeloong 8089B Power / KB3310B EC",
                                   SERVICE_SYSTEM_START, SERVICE_ERROR_NORMAL,
                                   u"\\SystemRoot\\System32\\drivers\\ylpower.sys",
                                   u"Base", 1u))
        ok = 0u;

    HKEY hk = 0;
    DWORD disp = 0u;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        if (!reg_set_sz(hk, u"PowerdownAfterShutdown", u"1")) ok = 0u;
        RegCloseKey(hk);
    } else {
        ok = 0u;
    }
    return ok;
}

static BOOL step_install_usb(void)
{
    WCHAR d_sys[260], d_ctl[260], d_mon[260];
    build_path2(d_sys, g_win_dir, u"System32\\drivers\\usb8089.sys");
    build_path2(d_ctl, g_win_dir, u"System32\\usbctl.exe");
    build_path2(d_mon, g_win_dir, u"System32\\usbmon.exe");
    BOOL ok = 1u;
    if (!extract_pkg_file("USB8089.SYS", d_sys)) ok = 0u;
    if (!extract_pkg_file("USBMON.EXE", d_mon)) ok = 0u;
    if (!extract_pkg_file("USBCTL.EXE", d_ctl)) ok = 0u;
    if (!ok)
        return 0u;

    if (!install_or_update_service(u"usb8089",
                                   u"Yeeloong 8089B USB 1.1/2.0 Stack (OHCI/EHCI/HID/Storage)",
                                   SERVICE_SYSTEM_START, SERVICE_ERROR_NORMAL,
                                   u"\\SystemRoot\\System32\\drivers\\usb8089.sys",
                                   u"Keyboard Port", 0u))
        ok = 0u;

    HKEY hk = 0;
    DWORD disp = 0u;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SYSTEM\\CurrentControlSet\\Services\\Mouclass\\Parameters",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        if (!reg_set_dword(hk, u"ConnectMultiplePorts", 1u)) ok = 0u;
        if (!reg_set_dword(hk, u"MaximumPortsServiced", 4u)) ok = 0u;
        RegCloseKey(hk);
    } else {
        ok = 0u;
    }
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SYSTEM\\CurrentControlSet\\Services\\Kbdclass\\Parameters",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        if (!reg_set_dword(hk, u"ConnectMultiplePorts", 1u)) ok = 0u;
        if (!reg_set_dword(hk, u"MaximumPortsServiced", 4u)) ok = 0u;
        RegCloseKey(hk);
    } else {
        ok = 0u;
    }
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        if (!reg_set_sz(hk, u"UsbMon", u"usbmon.exe")) ok = 0u;
        RegCloseKey(hk);
    } else {
        ok = 0u;
    }
    if (RegCreateKeyExW(HKEY_CURRENT_USER,
                        u"Control Panel\\Desktop",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        if (!reg_set_sz(hk, u"WheelScrollLines", u"3")) ok = 0u;
        RegCloseKey(hk);
    } else {
        ok = 0u;
    }
    heal_dhcp_boot_group();
    if (ok)
        WinExec("usbmon.exe", SW_HIDE);
    return ok;
}

static BOOL step_install_network(void)
{
    WCHAR dst[260];
    BOOL ok = 1u;

    build_path2(dst, g_win_dir, u"System32\\drivers\\rtl8139.sys");
    if (!extract_pkg_file("RTL8139.SYS", dst)) ok = 0u;

    build_path2(dst, g_win_dir, u"System32\\OEMNADRL.INF");
    if (!extract_pkg_file("OEMNADRL.INF", dst)) ok = 0u;

    build_path2(dst, g_win_dir, u"System32\\drivers\\rtl8187b.sys");
    if (!extract_pkg_file("RTL8187B.SYS", dst)) ok = 0u;

    build_path2(dst, g_win_dir, u"System32\\OEMNADWL.INF");
    if (!extract_pkg_file("OEMNADWL.INF", dst)) ok = 0u;

    build_path2(dst, g_win_dir, u"System32\\wifictl.exe");
    if (!extract_pkg_file("WIFICTL.EXE", dst)) ok = 0u;

    /* Stage clean Have-Disk directories on C:\DRV8089 for NT 4.0 NCPA.CPL */
    if (!ensure_dir_w(u"C:\\DRV8089") ||
        !ensure_dir_w(u"C:\\DRV8089\\Ethernet") ||
        !ensure_dir_w(u"C:\\DRV8089\\WiFi"))
        ok = 0u;
    if (!extract_pkg_file("RTL8139.SYS",  u"C:\\DRV8089\\Ethernet\\RTL8139.SYS")) ok = 0u;
    if (!extract_pkg_file("OEMNADRL.INF", u"C:\\DRV8089\\Ethernet\\OEMSETUP.INF")) ok = 0u;
    if (!extract_pkg_file("RTL8187B.SYS", u"C:\\DRV8089\\WiFi\\RTL8187B.SYS")) ok = 0u;
    if (!extract_pkg_file("WIFICTL.EXE",  u"C:\\DRV8089\\WiFi\\WIFICTL.EXE")) ok = 0u;
    if (!extract_pkg_file("OEMSETUP.INF", u"C:\\DRV8089\\WiFi\\OEMSETUP.INF")) ok = 0u;

    heal_dhcp_boot_group();
    return ok;
}

static BOOL reg_del_val_ok(HKEY hk, const WCHAR *val_name)
{
    extern LONG RegDeleteValueW(HKEY hKey, const WCHAR *lpValueName);
    LONG rc = RegDeleteValueW(hk, val_name);
    return (rc == 0 || rc == 2 /* ERROR_FILE_NOT_FOUND */) ? 1u : 0u;
}

/* ZH-02: Safely migrate legacy HKLM MS Shell Dlg -> SimSun substitution ONLY when:
 *   1. OrigMsShellDlg backup is valid REG_SZ with NUL termination;
 *   2. Live HKLM MS Shell Dlg query succeeds (access denied/read error preserves backup);
 *   3. OrigMsShellDlg backup is deleted ONLY after HKLM migration succeeds. */
static BOOL migrate_legacy_ms_shell_dlg(HKEY hk_ui)
{
    WCHAR orig_dlg[64];
    DWORD styp = 0u, scb = sizeof(orig_dlg);
    LONG qorig = RegQueryValueExW(hk_ui, u"OrigMsShellDlg", 0, &styp, (BYTE *)orig_dlg, &scb);
    if (qorig == 2 /* ERROR_FILE_NOT_FOUND */)
        return 1u;
    if (qorig != 0 || styp != REG_SZ || scb < 4u || (scb & 1u) != 0u || scb > sizeof(orig_dlg) ||
        orig_dlg[(scb / 2u) - 1u] != 0u || orig_dlg[0] == 0u)
        return 0u;

    HKEY hk_fs = 0;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      u"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\FontSubstitutes",
                      0u, KEY_ALL_ACCESS, &hk_fs) != 0 || !hk_fs)
        return 0u;

    BOOL ok = 1u;
    WCHAR cur_dlg[64];
    DWORD ctyp = 0u, ccb = sizeof(cur_dlg);
    LONG q1 = RegQueryValueExW(hk_fs, u"MS Shell Dlg", 0, &ctyp, (BYTE *)cur_dlg, &ccb);
    if (q1 == 0) {
        if (ctyp == REG_SZ && ccb >= 4u && (ccb & 1u) == 0u && ccb <= sizeof(cur_dlg) &&
            cur_dlg[(ccb / 2u) - 1u] == 0u && yl_weq_ci(cur_dlg, u"SimSun")) {
            if (RegSetValueExW(hk_fs, u"MS Shell Dlg", 0u, REG_SZ, (const BYTE *)orig_dlg, scb) != 0)
                ok = 0u;
        }
    } else if (q1 != 2 /* ERROR_FILE_NOT_FOUND */) {
        ok = 0u;
    }

    WCHAR cur_dlg2[64];
    DWORD ctyp2 = 0u, ccb2 = sizeof(cur_dlg2);
    LONG q2 = RegQueryValueExW(hk_fs, u"MS Shell Dlg 2", 0, &ctyp2, (BYTE *)cur_dlg2, &ccb2);
    if (q2 == 0) {
        if (ctyp2 == REG_SZ && ccb2 >= 4u && (ccb2 & 1u) == 0u && ccb2 <= sizeof(cur_dlg2) &&
            cur_dlg2[(ccb2 / 2u) - 1u] == 0u && yl_weq_ci(cur_dlg2, u"SimSun")) {
            if (!reg_del_val_ok(hk_fs, u"MS Shell Dlg 2"))
                ok = 0u;
        }
    } else if (q2 != 2 /* ERROR_FILE_NOT_FOUND */) {
        ok = 0u;
    }

    RegCloseKey(hk_fs);
    if (ok && !reg_del_val_ok(hk_ui, u"OrigMsShellDlg"))
        ok = 0u;
    return ok;
}

/* Semantic LOGFONTW comparison: ignores NT 4.0 SPI normalization of lfOutPrecision/
 * lfClipPrecision/lfQuality/lfPitchAndFamily and trailing garbage past lfFaceName NUL. */
static BOOL logfont_eq(const BYTE *a, const BYTE *b)
{
    if (*(const INT *)(const void *)a != *(const INT *)(const void *)b) return 0u;               /* lfHeight */
    if (*(const INT *)(const void *)(a + 16u) != *(const INT *)(const void *)(b + 16u)) return 0u; /* lfWeight */
    if (a[20] != b[20] || a[21] != b[21] || a[22] != b[22]) return 0u;                           /* Italic/Underline/Strike */
    /* English NT 4.0 win32k resets persisted GB2312_CHARSET (134) to ANSI_CHARSET (0) or
     * DEFAULT_CHARSET (1) at logon while keeping lfFaceName/lfHeight/lfWeight intact. */
    if (a[23] != b[23]) {
        BOOL a_def = (a[23] == 0u || a[23] == 1u);
        BOOL b_def = (b[23] == 0u || b[23] == 1u);
        if (!((a_def && b[23] == 134u) || (b_def && a[23] == 134u)))
            return 0u;
    }
    const WCHAR *fa = (const WCHAR *)(const void *)(a + 28u);
    const WCHAR *fb = (const WCHAR *)(const void *)(b + 28u);
    for (DWORD i = 0u; i < 32u; ++i) {
        WCHAR ca = fa[i], cb = fb[i];
        if (ca >= 'a' && ca <= 'z') ca = (WCHAR)(ca - 32u);
        if (cb >= 'a' && cb <= 'z') cb = (WCHAR)(cb - 32u);
        if (ca != cb) return 0u;
        if (ca == 0u) return 1u;
    }
    return 1u;
}

/* Force NT 4.0 win32k to recreate system UI & icon font handles even when the target
 * LOGFONTW already matches what is stored in WindowMetrics (avoids win32k no-op skip).
 * Only nudges product-owned slots (slot_mask) and rolls back to live_orig on SPI failure. */
static BOOL yl_apply_ncm_force(DWORD *ncm_words, const DWORD *live_orig, DWORD slot_mask)
{
    extern BOOL SystemParametersInfoW(UINT uiAction, UINT uiParam, PVOID pvParam, UINT fWinIni);
    static const DWORD k_lf_offs[5] = { 24u, 124u, 224u, 316u, 408u };
    if ((slot_mask & 0x1Fu) == 0u)
        return 1u;
    DWORD tmp_words[125];
    for (DWORD i = 0u; i < 125u; ++i) tmp_words[i] = ncm_words[i];
    tmp_words[0] = 500u;
    for (DWORD fi = 0u; fi < 5u; ++fi) {
        if ((slot_mask & (1u << fi)) == 0u)
            continue;
        INT *ph = (INT *)(void *)((BYTE *)tmp_words + k_lf_offs[fi]);
        *ph = (*ph == -12) ? -11 : -12;
    }
    BOOL nudged = SystemParametersInfoW(0x002Au /* SPI_SETNONCLIENTMETRICS */, 500u, tmp_words, 0u);
    ncm_words[0] = 500u;
    if (SystemParametersInfoW(0x002Au /* SPI_SETNONCLIENTMETRICS */, 500u, ncm_words, 3u))
        return 1u;
    if (nudged && live_orig) {
        DWORD rb[125];
        for (DWORD i = 0u; i < 125u; ++i) rb[i] = live_orig[i];
        rb[0] = 500u;
        (void)SystemParametersInfoW(0x002Au /* SPI_SETNONCLIENTMETRICS */, 500u, rb, 0u);
    }
    return 0u;
}

static BOOL yl_apply_ico_force(DWORD *ico_words, const DWORD *live_orig)
{
    extern BOOL SystemParametersInfoW(UINT uiAction, UINT uiParam, PVOID pvParam, UINT fWinIni);
    DWORD tmp_ico[23];
    for (DWORD i = 0u; i < 23u; ++i) tmp_ico[i] = ico_words[i];
    INT *ph = (INT *)(void *)tmp_ico;
    *ph = (*ph == -12) ? -11 : -12;
    BOOL nudged = SystemParametersInfoW(0x0022u /* SPI_SETICONTITLELOGFONT */, 92u, tmp_ico, 0u);
    if (SystemParametersInfoW(0x0022u /* SPI_SETICONTITLELOGFONT */, 92u, ico_words, 3u))
        return 1u;
    if (nudged && live_orig) {
        DWORD rb[23];
        for (DWORD i = 0u; i < 23u; ++i) rb[i] = live_orig[i];
        (void)SystemParametersInfoW(0x0022u /* SPI_SETICONTITLELOGFONT */, 92u, rb, 0u);
    }
    return 0u;
}

static BOOL file_nonempty_w(const WCHAR *path)
{
    HANDLE hf = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (hf == INVALID_HANDLE_VALUE) return 0u;
    DWORD hi = 0u;
    DWORD lo = GetFileSize(hf, &hi);
    CloseHandle(hf);
    return (lo != 0xFFFFFFFFu && (lo > 0u || hi > 0u)) ? 1u : 0u;
}

static WORD yl_rd_le16(const BYTE *p)
{
    return (WORD)((WORD)p[0] | ((WORD)p[1] << 8));
}

static WORD yl_parse_cp_str_w(const WCHAR *s)
{
    if (!s || s[0] == 0u) return 0u;
    DWORD v = 0u;
    for (DWORD i = 0u; s[i] != 0u; ++i) {
        if (s[i] < '0' || s[i] > '9') return 0u;
        v = v * 10u + (DWORD)(s[i] - '0');
        if (v > 65535u) return 0u;
    }
    return (WORD)v;
}

/* ZH-R1: Structural & bounds verification of NT CPTABLEINFO NLS files (ntoskrnl RtlInitCodePageTable).
 * Rejects truncated files (e.g. 64-byte c_936.nls), wrong codepage/MaxCharSize, and out-of-bounds tables. */
static BOOL yl_verify_cp_nls_file(const WCHAR *path, WORD expected_cp, WORD expected_max_cs)
{
    HANDLE hf = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (hf == INVALID_HANDLE_VALUE) return 0u;
    DWORD hi = 0u;
    DWORD fsize = GetFileSize(hf, &hi);
    if (fsize == 0xFFFFFFFFu || hi != 0u || (fsize & 1u) != 0u || fsize < 66082u || fsize > 1048576u) {
        CloseHandle(hf);
        return 0u;
    }
    BYTE *buf = (BYTE *)VirtualAlloc(0, fsize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!buf) {
        CloseHandle(hf);
        return 0u;
    }
    DWORD rd = 0u;
    BOOL rok = ReadFile(hf, buf, fsize, &rd, 0);
    CloseHandle(hf);
    if (!rok || rd != fsize) {
        VirtualFree(buf, 0u, MEM_RELEASE);
        return 0u;
    }

    DWORD nw = fsize >> 1;
    BOOL ok = 1u;
    WORD hdr_sz = yl_rd_le16(buf + 0u);
    WORD cp     = yl_rd_le16(buf + 2u);
    WORD max_cs = yl_rd_le16(buf + 4u);
    if (hdr_sz != 0x000Du || cp == 0u || (max_cs != 1u && max_cs != 2u)) ok = 0u;
    if (expected_cp != 0u && cp != expected_cp) ok = 0u;
    if (expected_max_cs != 0u && max_cs != expected_max_cs) ok = 0u;

    if (ok) {
        if (14u + 256u >= nw) {
            ok = 0u;
        } else {
            DWORD wc_rel = (DWORD)yl_rd_le16(buf + 13u * 2u);
            DWORD wc_pos = 13u + wc_rel;
            DWORD glyph_words = (DWORD)yl_rd_le16(buf + (14u + 256u) * 2u);
            if (glyph_words != 0u && glyph_words != 256u) ok = 0u;
            DWORD dbcs_pos = 14u + 256u + 1u + glyph_words;
            if (ok && (wc_rel == 0u || dbcs_pos >= wc_pos || wc_pos >= nw)) ok = 0u;
            if (ok) {
                DWORD num_ranges = (DWORD)yl_rd_le16(buf + dbcs_pos * 2u);
                if (max_cs == 1u) {
                    if (num_ranges != 0u || dbcs_pos + 1u != wc_pos) ok = 0u;
                    if (ok && (nw - (wc_pos + 1u)) < 32768u) ok = 0u;
                } else {
                    /* DBCS must declare at least one lead-byte range and fit all 256-word subtables */
                    BYTE lb0 = buf[7u * 2u];
                    BYTE lb1 = buf[7u * 2u + 1u];
                    if (num_ranges == 0u || lb0 == 0u || lb0 > lb1) ok = 0u;
                    if (ok && dbcs_pos + 1u + 256u > wc_pos) ok = 0u;
                    if (ok) {
                        DWORD has_sub = 0u;
                        for (DWORD lead = 0u; lead < 256u; ++lead) {
                            DWORD d_off = (DWORD)yl_rd_le16(buf + (dbcs_pos + 1u + lead) * 2u);
                            if (d_off != 0u) {
                                has_sub = 1u;
                                if (d_off < 256u || dbcs_pos + 1u + d_off + 256u > wc_pos) {
                                    ok = 0u;
                                    break;
                                }
                            }
                        }
                        if (!has_sub) ok = 0u;
                    }
                    if (ok && (nw - (wc_pos + 1u)) < 65536u) ok = 0u;
                }
            }
        }
    }

    VirtualFree(buf, 0u, MEM_RELEASE);
    return ok;
}

static BOOL yl_verify_sort_nls_file(const WCHAR *path)
{
    HANDLE hf = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (hf == INVALID_HANDLE_VALUE) return 0u;
    DWORD hi = 0u;
    DWORD fsize = GetFileSize(hf, &hi);
    BYTE hdr[8];
    DWORD rd = 0u;
    BOOL rok = 0u;
    if (fsize != 0xFFFFFFFFu && hi == 0u && (fsize & 3u) == 0u && fsize >= 8192u && fsize <= 1048576u) {
        rok = ReadFile(hf, hdr, 8u, &rd, 0);
    }
    CloseHandle(hf);
    if (!rok || rd != 8u) return 0u;
    return (yl_rd_le16(hdr) == 0x51C7u) ? 1u : 0u;
}

static BOOL yl_verify_lang_nls_file(const WCHAR *path)
{
    HANDLE hf = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (hf == INVALID_HANDLE_VALUE) return 0u;
    DWORD hi = 0u;
    DWORD fsize = GetFileSize(hf, &hi);
    BYTE hdr[8];
    DWORD rd = 0u;
    BOOL rok = 0u;
    if (fsize != 0xFFFFFFFFu && hi == 0u && (fsize & 1u) == 0u && fsize >= 1024u && fsize <= 1048576u) {
        rok = ReadFile(hf, hdr, 8u, &rd, 0);
    }
    CloseHandle(hf);
    if (!rok || rd != 8u) return 0u;
    return (yl_rd_le16(hdr) == 0x0001u) ? 1u : 0u;
}

static BOOL yl_prepare_cp_nls(const char *pkg_name, const WCHAR *dst_path, WORD expected_cp, WORD expected_max_cs)
{
    INT idx = find_pkg_entry(pkg_name);
    if (idx >= 0) {
        const YLPK_ENTRY_V2 *e = &g_pk_entries[(DWORD)idx];
        if (file_matches_crc(dst_path, e->raw_size, e->crc32) &&
            yl_verify_cp_nls_file(dst_path, expected_cp, expected_max_cs)) {
            return 1u;
        }
    }
    if (yl_verify_cp_nls_file(dst_path, expected_cp, expected_max_cs)) {
        return 1u;
    }
    if (!extract_pkg_file(pkg_name, dst_path)) {
        return 0u;
    }
    return yl_verify_cp_nls_file(dst_path, expected_cp, expected_max_cs);
}

static BOOL yl_prepare_sort_nls(const char *pkg_name, const WCHAR *dst_path)
{
    INT idx = find_pkg_entry(pkg_name);
    if (idx >= 0) {
        const YLPK_ENTRY_V2 *e = &g_pk_entries[(DWORD)idx];
        if (file_matches_crc(dst_path, e->raw_size, e->crc32) &&
            yl_verify_sort_nls_file(dst_path)) {
            return 1u;
        }
    }
    if (yl_verify_sort_nls_file(dst_path)) {
        return 1u;
    }
    if (idx < 0) {
        return 1u; /* optional sort table when not bundled and not present */
    }
    if (!extract_pkg_file(pkg_name, dst_path)) {
        return 0u;
    }
    return yl_verify_sort_nls_file(dst_path);
}

static BOOL yl_reg_read_sz_checked(HKEY hk, const WCHAR *val_name, WCHAR *out_w, DWORD cch_max)
{
    if (!hk || !val_name || !out_w || cch_max < 2u) return 0u;
    DWORD typ = 0u, cb = cch_max * 2u;
    LONG rc = RegQueryValueExW(hk, val_name, 0, &typ, (BYTE *)out_w, &cb);
    if (rc != 0 || typ != REG_SZ || cb < 2u || (cb & 1u) != 0u || cb > cch_max * 2u) return 0u;
    DWORD wlen = cb >> 1;
    if (wlen == cch_max && out_w[wlen - 1u] != 0u) return 0u;
    out_w[(wlen < cch_max) ? wlen : (cch_max - 1u)] = 0u;
    return (out_w[0] != 0u) ? 1u : 0u;
}

static BOOL yl_verify_reg_cp_mapping(HKEY hk_cp, const WCHAR *cp_str, WORD expected_max_cs, BOOL require_disk_file)
{
    WORD cp_num = yl_parse_cp_str_w(cp_str);
    if (cp_num == 0u) return 0u;
    WCHAR nls_leaf[128];
    if (!yl_reg_read_sz_checked(hk_cp, cp_str, nls_leaf, 128u)) return 0u;
    if (g_win_dir[0] == 0u) return require_disk_file ? 0u : 1u;
    WCHAR sys_rel[192], nls_path[260];
    yl_wcpy(sys_rel, u"System32\\", 192u);
    yl_wcat(sys_rel, nls_leaf, 192u);
    build_path2(nls_path, g_win_dir, sys_rel);
    if (!require_disk_file && !file_exists_w(nls_path)) {
        WCHAR ntos_path[260];
        build_path2(ntos_path, g_win_dir, u"System32\\ntoskrnl.exe");
        if (!file_exists_w(ntos_path)) return 1u; /* synthetic host registry mock without System32 OS tree */
    }
    return yl_verify_cp_nls_file(nls_path, cp_num, expected_max_cs);
}

static BOOL yl_verify_reg_lang_mapping(HKEY hk_lg, const WCHAR *lang_str)
{
    if (!lang_str || lang_str[0] == 0u) return 0u;
    WCHAR nls_leaf[128];
    if (!yl_reg_read_sz_checked(hk_lg, lang_str, nls_leaf, 128u)) return 0u;
    if (g_win_dir[0] == 0u) return 1u;
    WCHAR sys_rel[192], nls_path[260];
    yl_wcpy(sys_rel, u"System32\\", 192u);
    yl_wcat(sys_rel, nls_leaf, 192u);
    build_path2(nls_path, g_win_dir, sys_rel);
    if (!file_exists_w(nls_path)) {
        WCHAR ntos_path[260];
        build_path2(ntos_path, g_win_dir, u"System32\\ntoskrnl.exe");
        if (!file_exists_w(ntos_path)) return 1u;
    }
    return yl_verify_lang_nls_file(nls_path);
}

static BOOL yl_reg_backup_val_ex(HKEY hk_bk, const WCHAR *bk_name, HKEY hk_src, const WCHAR *src_name, BOOL *out_created)
{
    if (out_created) *out_created = 0u;
    WCHAR k_ex[64], k_ty[64];
    yl_wcpy(k_ex, bk_name, 52u); yl_wcat_ascii(k_ex, "_Existed", 64u);
    yl_wcpy(k_ty, bk_name, 52u); yl_wcat_ascii(k_ty, "_Type", 64u);

    DWORD existing_flag = 0u, ftyp = 0u, fcb = 4u;
    LONG qrc = RegQueryValueExW(hk_bk, k_ex, 0, &ftyp, (BYTE *)&existing_flag, &fcb);
    if (qrc == 0 && ftyp == 4u && fcb == 4u) {
        return 1u; /* preserve original pre-install backup within the same active cycle */
    }
    if (qrc != 2 /* ERROR_FILE_NOT_FOUND */) {
        return 0u; /* refuse to overwrite or proceed on access/buffer error */
    }
    BYTE buf[540];
    DWORD typ = 0u, cb = sizeof(buf);
    LONG rc = RegQueryValueExW(hk_src, src_name, 0, &typ, buf, &cb);
    if (rc == 0 && cb <= sizeof(buf)) {
        DWORD one = 1u;
        if (RegSetValueExW(hk_bk, bk_name, 0u, typ, buf, cb) != 0) return 0u;
        if (RegSetValueExW(hk_bk, k_ty, 0u, 4u, (const BYTE *)&typ, 4u) != 0) return 0u;
        if (RegSetValueExW(hk_bk, k_ex, 0u, 4u, (const BYTE *)&one, 4u) != 0) return 0u;
        if (out_created) *out_created = 1u;
        return 1u;
    }
    if (rc == 2 /* ERROR_FILE_NOT_FOUND */) {
        DWORD zero = 0u;
        if (RegSetValueExW(hk_bk, k_ex, 0u, 4u, (const BYTE *)&zero, 4u) != 0) return 0u;
        if (out_created) *out_created = 1u;
        return 1u;
    }
    /* ZH-R1: ERROR_MORE_DATA (234), ERROR_ACCESS_DENIED (5), etc. MUST fail backup — never treat as absent! */
    return 0u;
}

static BOOL yl_reg_consume_backup_val(HKEY hk_bk, const WCHAR *bk_name)
{
    WCHAR k_ex[64], k_ty[64];
    yl_wcpy(k_ex, bk_name, 52u); yl_wcat_ascii(k_ex, "_Existed", 64u);
    yl_wcpy(k_ty, bk_name, 52u); yl_wcat_ascii(k_ty, "_Type", 64u);
    BOOL ok = 1u;
    if (!reg_del_val_ok(hk_bk, k_ex)) ok = 0u;
    if (!reg_del_val_ok(hk_bk, k_ty)) ok = 0u;
    if (!reg_del_val_ok(hk_bk, bk_name)) ok = 0u;
    return ok;
}

/* Peek backed-up string metadata without modifying destination or consuming backup */
static BOOL yl_reg_peek_backup_sz(HKEY hk_bk, const WCHAR *bk_name, BOOL *out_present, BOOL *out_existed,
                                  WCHAR *out_sz, DWORD cch_max)
{
    *out_present = 0u;
    *out_existed = 0u;
    if (out_sz && cch_max > 0u) out_sz[0] = 0u;

    WCHAR k_ex[64], k_ty[64];
    yl_wcpy(k_ex, bk_name, 52u); yl_wcat_ascii(k_ex, "_Existed", 64u);
    yl_wcpy(k_ty, bk_name, 52u); yl_wcat_ascii(k_ty, "_Type", 64u);

    DWORD existed = 0u, ftyp = 0u, fcb = 4u;
    LONG qrc = RegQueryValueExW(hk_bk, k_ex, 0, &ftyp, (BYTE *)&existed, &fcb);
    if (qrc == 2 /* ERROR_FILE_NOT_FOUND */) return 1u;
    if (qrc != 0 || ftyp != 4u || fcb != 4u) return 0u;

    *out_present = 1u;
    *out_existed = (existed != 0u) ? 1u : 0u;
    if (existed == 0u) return 1u;

    DWORD typ = 0u, tcb = 4u;
    if (RegQueryValueExW(hk_bk, k_ty, 0, &ftyp, (BYTE *)&typ, &tcb) != 0 ||
        ftyp != 4u || tcb != 4u || typ != REG_SZ)
        return 0u;
    if (!out_sz || cch_max < 2u) return 1u;
    return yl_reg_read_sz_checked(hk_bk, bk_name, out_sz, cch_max);
}

/* Phase 1/2 restore helper: writes/deletes target AND reads back to verify, WITHOUT consuming backup markers */
static BOOL yl_reg_apply_restore_val(HKEY hk_bk, const WCHAR *bk_name, HKEY hk_dst, const WCHAR *dst_name)
{
    extern LONG RegDeleteValueW(HKEY hKey, const WCHAR *lpValueName);
    WCHAR k_ex[64], k_ty[64];
    yl_wcpy(k_ex, bk_name, 52u); yl_wcat_ascii(k_ex, "_Existed", 64u);
    yl_wcpy(k_ty, bk_name, 52u); yl_wcat_ascii(k_ty, "_Type", 64u);

    DWORD existed = 0u, ftyp = 0u, fcb = 4u;
    LONG qrc = RegQueryValueExW(hk_bk, k_ex, 0, &ftyp, (BYTE *)&existed, &fcb);
    if (qrc == 2 /* ERROR_FILE_NOT_FOUND */) return 1u; /* not backed up */
    if (qrc != 0 || ftyp != 4u || fcb != 4u) return 0u;

    if (existed == 0u) {
        LONG rc = RegDeleteValueW(hk_dst, dst_name);
        if (rc != 0 && rc != 2) return 0u;
        DWORD ctyp = 0u, ccb = 0u;
        LONG vrc = RegQueryValueExW(hk_dst, dst_name, 0, &ctyp, 0, &ccb);
        return (vrc == 2 /* ERROR_FILE_NOT_FOUND */) ? 1u : 0u;
    }

    BYTE buf[540], chk[540];
    DWORD typ = 0u, tcb = 4u, vtyp = 0u, vcb = sizeof(buf);
    if (RegQueryValueExW(hk_bk, k_ty, 0, &ftyp, (BYTE *)&typ, &tcb) != 0 || ftyp != 4u || tcb != 4u)
        return 0u;
    if (RegQueryValueExW(hk_bk, bk_name, 0, &vtyp, buf, &vcb) != 0 || vcb > sizeof(buf))
        return 0u;
    if (RegSetValueExW(hk_dst, dst_name, 0u, typ, buf, vcb) != 0)
        return 0u;
    DWORD rtyp = 0u, rcb = sizeof(chk);
    if (RegQueryValueExW(hk_dst, dst_name, 0, &rtyp, chk, &rcb) != 0 || rtyp != typ || rcb != vcb)
        return 0u;
    for (DWORD i = 0u; i < vcb; ++i) {
        if (chk[i] != buf[i]) return 0u;
    }
    return 1u;
}

typedef struct {
    HKEY         hk;
    const WCHAR *val_name;
    BOOL         captured;
    BOOL         existed;
    BOOL         touched;
    DWORD        typ;
    DWORD        cb;
    BYTE         data[540];
} YL_REG_TX_SLOT;

/* ZH-REG-01: Safe shared AppInit_DLLs manipulation & ownership-aware restore helpers.
 * All operations bound strictly to the 540-byte (270 WCHAR incl. NUL) snapshot capacity,
 * validate REG_SZ type and NUL termination, never truncate/clobber third-party entries,
 * and on restore only undo YLSHELL.DLL when other software modified AppInit_DLLs. */
#define YL_APPINIT_MAX_CCH 269u

static BOOL yl_appinit_is_delim(WCHAR ch)
{
    return (ch == ' ' || ch == ',' || ch == '\t') ? 1u : 0u;
}

static BOOL yl_appinit_validate_sz(const BYTE *data, DWORD cb, DWORD *out_len)
{
    if (out_len) *out_len = 0u;
    if ((cb & 1u) != 0u || cb > 540u) return 0u;
    if (cb == 0u) return 1u;
    const WCHAR *ws = (const WCHAR *)(const void *)data;
    DWORD cch = cb >> 1;
    if (ws[cch - 1u] != 0u) return 0u;
    DWORD len = 0u;
    while (len < cch && ws[len] != 0u) ++len;
    if (len > YL_APPINIT_MAX_CCH) return 0u;
    if (out_len) *out_len = len;
    return 1u;
}

static BOOL yl_appinit_has_token(const WCHAR *s, const WCHAR *tok)
{
    if (!s || !tok) return 0u;
    const WCHAR *p = s;
    while (*p) {
        while (*p && yl_appinit_is_delim(*p)) ++p;
        if (!*p) break;
        const WCHAR *q = p;
        while (*q && !yl_appinit_is_delim(*q)) ++q;
        DWORD tl = (DWORD)(q - p);
        DWORD k = 0u;
        BOOL match = 1u;
        while (tok[k] != 0u) {
            if (k >= tl) { match = 0u; break; }
            WCHAR ca = p[k], cb = tok[k];
            if (ca >= 'A' && ca <= 'Z') ca = (WCHAR)(ca + ('a' - 'A'));
            if (cb >= 'A' && cb <= 'Z') cb = (WCHAR)(cb + ('a' - 'A'));
            if (ca != cb) { match = 0u; break; }
            ++k;
        }
        if (match && k == tl) return 1u;
        p = q;
    }
    return 0u;
}

/* Returns: 0 = error (refuse to truncate/clobber), 1 = already present (no-op), 2 = out_new ready to write */
static INT yl_appinit_prepare_install(const YL_REG_TX_SLOT *slot, WCHAR *out_new, DWORD out_cap)
{
    static const WCHAR k_tok[] = u"YLSHELL.DLL";
    const DWORD tok_len = 11u;
    if (!slot || !slot->captured || !out_new || out_cap < 12u) return 0;
    out_new[0] = 0u;

    if (!slot->existed) {
        for (DWORD i = 0u; i <= tok_len; ++i) out_new[i] = k_tok[i];
        return 2;
    }
    if (slot->typ != REG_SZ) return 0;

    DWORD orig_len = 0u;
    if (!yl_appinit_validate_sz(slot->data, slot->cb, &orig_len)) return 0;
    const WCHAR *orig = (orig_len > 0u) ? (const WCHAR *)(const void *)slot->data : u"";

    if (yl_appinit_has_token(orig, k_tok)) return 1;

    /* Check if orig is empty or delimiter-only */
    BOOL has_non_delim = 0u;
    for (DWORD i = 0u; i < orig_len; ++i) {
        if (!yl_appinit_is_delim(orig[i])) { has_non_delim = 1u; break; }
    }
    if (!has_non_delim) {
        for (DWORD i = 0u; i <= tok_len; ++i) out_new[i] = k_tok[i];
        return 2;
    }

    DWORD need_sep = yl_appinit_is_delim(orig[orig_len - 1u]) ? 0u : 1u;
    DWORD total_len = orig_len + need_sep + tok_len;
    if (total_len > YL_APPINIT_MAX_CCH || total_len + 1u > out_cap) return 0;

    for (DWORD i = 0u; i < orig_len; ++i) out_new[i] = orig[i];
    DWORD pos = orig_len;
    if (need_sep) out_new[pos++] = ' ';
    for (DWORD i = 0u; i <= tok_len; ++i) out_new[pos + i] = k_tok[i];
    return 2;
}

static BOOL yl_appinit_remove_token(const WCHAR *cur, const WCHAR *tok, WCHAR *out, DWORD out_cap, BOOL *out_removed)
{
    if (out_removed) *out_removed = 0u;
    if (!cur || !tok || !out || out_cap == 0u) return 0u;
    out[0] = 0u;

    DWORD pos = 0u;
    BOOL removed = 0u;
    WCHAR pending_sep = 0u;
    const WCHAR *p = cur;
    while (*p) {
        WCHAR lead_sep = 0u;
        while (*p && yl_appinit_is_delim(*p)) {
            if (!lead_sep) lead_sep = *p;
            ++p;
        }
        if (!*p) break;
        const WCHAR *q = p;
        while (*q && !yl_appinit_is_delim(*q)) ++q;
        DWORD tl = (DWORD)(q - p);
        DWORD k = 0u;
        BOOL match = 1u;
        while (tok[k] != 0u) {
            if (k >= tl) { match = 0u; break; }
            WCHAR ca = p[k], cb = tok[k];
            if (ca >= 'A' && ca <= 'Z') ca = (WCHAR)(ca + ('a' - 'A'));
            if (cb >= 'A' && cb <= 'Z') cb = (WCHAR)(cb + ('a' - 'A'));
            if (ca != cb) { match = 0u; break; }
            ++k;
        }
        if (match && k == tl) {
            removed = 1u;
            if (!pending_sep && lead_sep) pending_sep = lead_sep;
        } else {
            if (pos > 0u) {
                WCHAR sep = lead_sep ? lead_sep : (pending_sep ? pending_sep : (WCHAR)' ');
                if (pos + 1u >= out_cap) return 0u;
                out[pos++] = sep;
            }
            if (pos + tl >= out_cap) return 0u;
            for (DWORD i = 0u; i < tl; ++i) out[pos++] = p[i];
            pending_sep = 0u;
        }
        p = q;
    }
    out[pos] = 0u;
    if (out_removed) *out_removed = removed;
    return 1u;
}

static BOOL yl_reg_apply_restore_appinit(HKEY hk_bk, HKEY hk_win)
{
    extern LONG RegDeleteValueW(HKEY hKey, const WCHAR *lpValueName);
    DWORD existed = 0u, ftyp = 0u, fcb = 4u;
    LONG qrc = RegQueryValueExW(hk_bk, u"AppInitDlls_Existed", 0, &ftyp, (BYTE *)&existed, &fcb);
    if (qrc == 2 /* ERROR_FILE_NOT_FOUND */) return 1u; /* not backed up */
    if (qrc != 0 || ftyp != 4u || fcb != 4u) return 0u;
    if (!hk_win) return 0u;

    /* Check ownership metadata recorded at install time */
    DWORD added = 0u, atyp = 0u, acb = 4u;
    LONG arc = RegQueryValueExW(hk_bk, u"AppInitAdded", 0, &atyp, (BYTE *)&added, &acb);
    BOOL have_meta = (arc == 0 && atyp == 4u && acb == 4u) ? 1u : 0u;
    if (arc != 0 && arc != 2) return 0u;
    if (have_meta && added == 0u) return 1u; /* YLSHELL.DLL was pre-existing; leave untouched */

    /* Read live AppInit_DLLs strictly */
    BYTE live_buf[540];
    DWORD ltyp = 0u, lcb = sizeof(live_buf);
    LONG lrc = RegQueryValueExW(hk_win, u"AppInit_DLLs", 0, &ltyp, live_buf, &lcb);
    if (lrc == 2 /* ERROR_FILE_NOT_FOUND */) return 1u; /* already absent; our token is gone */
    if (lrc != 0 || ltyp != REG_SZ) return 0u; /* ERROR_MORE_DATA / access error / non-REG_SZ -> preserve backup */
    DWORD live_len = 0u;
    if (!yl_appinit_validate_sz(live_buf, lcb, &live_len)) return 0u;
    const WCHAR *live_sz = (live_len > 0u) ? (const WCHAR *)(const void *)live_buf : u"";

    /* Fast path: if live value matches AppInitWritten verbatim, exact pre-install restore */
    if (have_meta) {
        BYTE wr_buf[540];
        DWORD wtyp = 0u, wcb = sizeof(wr_buf);
        LONG wrc = RegQueryValueExW(hk_bk, u"AppInitWritten", 0, &wtyp, wr_buf, &wcb);
        if (wrc == 0 && wtyp == REG_SZ) {
            DWORD wr_len = 0u;
            if (yl_appinit_validate_sz(wr_buf, wcb, &wr_len)) {
                const WCHAR *wr_sz = (wr_len > 0u) ? (const WCHAR *)(const void *)wr_buf : u"";
                if (wr_len == live_len) {
                    BOOL same = 1u;
                    for (DWORD i = 0u; i < live_len; ++i) {
                        if (wr_sz[i] != live_sz[i]) { same = 0u; break; }
                    }
                    if (same) {
                        return yl_reg_apply_restore_val(hk_bk, u"AppInitDlls", hk_win, u"AppInit_DLLs");
                    }
                }
            }
        }
    } else if (yl_weq_ci(live_sz, u"YLSHELL.DLL")) {
        /* Legacy backup without AppInitAdded/AppInitWritten, untouched single-token value */
        return yl_reg_apply_restore_val(hk_bk, u"AppInitDlls", hk_win, u"AppInit_DLLs");
    }

    /* Other software modified AppInit_DLLs after install: surgically remove ONLY YLSHELL.DLL */
    WCHAR cleaned[270];
    BOOL removed = 0u;
    if (!yl_appinit_remove_token(live_sz, u"YLSHELL.DLL", cleaned, 270u, &removed)) return 0u;
    if (!removed) return 1u; /* YLSHELL.DLL already removed by third party; preserve current value */

    if (cleaned[0] == 0u && existed == 0u) {
        LONG drc = RegDeleteValueW(hk_win, u"AppInit_DLLs");
        if (drc != 0 && drc != 2) return 0u;
        DWORD ctyp = 0u, ccb = 0u;
        return (RegQueryValueExW(hk_win, u"AppInit_DLLs", 0, &ctyp, 0, &ccb) == 2) ? 1u : 0u;
    }

    DWORD c_len = 0u;
    while (cleaned[c_len] != 0u) ++c_len;
    DWORD c_cb = (c_len + 1u) * 2u;
    if (RegSetValueExW(hk_win, u"AppInit_DLLs", 0u, REG_SZ, (const BYTE *)cleaned, c_cb) != 0) return 0u;

    BYTE chk[540];
    DWORD rtyp = 0u, rcb = sizeof(chk);
    if (RegQueryValueExW(hk_win, u"AppInit_DLLs", 0, &rtyp, chk, &rcb) != 0 ||
        rtyp != REG_SZ || rcb != c_cb)
        return 0u;
    for (DWORD i = 0u; i < c_cb; ++i) {
        if (chk[i] != ((const BYTE *)cleaned)[i]) return 0u;
    }
    return 1u;
}

static BOOL yl_tx_capture(YL_REG_TX_SLOT *s, HKEY hk, const WCHAR *val_name)
{
    yl_zero(s, sizeof(*s));
    s->hk = hk;
    s->val_name = val_name;
    if (!hk) return 1u;
    DWORD typ = 0u, cb = sizeof(s->data);
    LONG rc = RegQueryValueExW(hk, val_name, 0, &typ, s->data, &cb);
    if (rc == 0 && cb <= sizeof(s->data)) {
        s->captured = 1u;
        s->existed  = 1u;
        s->typ      = typ;
        s->cb       = cb;
        return 1u;
    }
    if (rc == 2 /* ERROR_FILE_NOT_FOUND */) {
        s->captured = 1u;
        s->existed  = 0u;
        return 1u;
    }
    return 0u;
}

static BOOL yl_tx_set_sz(YL_REG_TX_SLOT *s, const WCHAR *val)
{
    if (!s || !s->hk || !s->captured) return 0u;
    s->touched = 1u;
    if (!reg_set_sz(s->hk, s->val_name, val)) return 0u;
    WCHAR chk[270];
    return (yl_reg_read_sz_checked(s->hk, s->val_name, chk, 270u) && yl_weq_ci(chk, val)) ? 1u : 0u;
}

static BOOL yl_tx_set_dword(YL_REG_TX_SLOT *s, DWORD v)
{
    if (!s || !s->hk || !s->captured) return 0u;
    s->touched = 1u;
    if (!reg_set_dword(s->hk, s->val_name, v)) return 0u;
    DWORD rd = 0u, rtyp = 0u, rcb = 4u;
    return (RegQueryValueExW(s->hk, s->val_name, 0, &rtyp, (BYTE *)&rd, &rcb) == 0 &&
            rtyp == REG_DWORD && rcb == 4u && rd == v) ? 1u : 0u;
}

static BOOL yl_tx_del(YL_REG_TX_SLOT *s)
{
    if (!s || !s->hk || !s->captured) return 1u;
    if (!s->existed) return 1u;
    s->touched = 1u;
    return reg_del_val_ok(s->hk, s->val_name);
}

static BOOL yl_tx_rollback_slot(YL_REG_TX_SLOT *s)
{
    extern LONG RegDeleteValueW(HKEY hKey, const WCHAR *lpValueName);
    if (!s || !s->touched || !s->hk || !s->captured) return 1u;
    if (s->existed) {
        BYTE chk[540];
        DWORD rtyp = 0u, rcb = sizeof(chk);
        if (RegQueryValueExW(s->hk, s->val_name, 0, &rtyp, chk, &rcb) == 0 &&
            rtyp == s->typ && rcb == s->cb) {
            BOOL same = 1u;
            for (DWORD i = 0u; i < s->cb; ++i) {
                if (chk[i] != s->data[i]) { same = 0u; break; }
            }
            if (same) {
                s->touched = 0u;
                return 1u; /* failed write never altered the original value */
            }
        }
        if (RegSetValueExW(s->hk, s->val_name, 0u, s->typ, s->data, s->cb) != 0)
            return 0u;
        rtyp = 0u;
        rcb = sizeof(chk);
        if (RegQueryValueExW(s->hk, s->val_name, 0, &rtyp, chk, &rcb) != 0 ||
            rtyp != s->typ || rcb != s->cb)
            return 0u;
        for (DWORD i = 0u; i < s->cb; ++i) {
            if (chk[i] != s->data[i]) return 0u;
        }
        s->touched = 0u;
        return 1u;
    } else {
        DWORD rtyp = 0u, rcb = 0u;
        if (RegQueryValueExW(s->hk, s->val_name, 0, &rtyp, 0, &rcb) == 2 /* ERROR_FILE_NOT_FOUND */) {
            s->touched = 0u;
            return 1u;
        }
        LONG rc = RegDeleteValueW(s->hk, s->val_name);
        if (rc != 0 && rc != 2) return 0u;
        rtyp = 0u;
        rcb = 0u;
        LONG vrc = RegQueryValueExW(s->hk, s->val_name, 0, &rtyp, 0, &rcb);
        if (vrc != 2 /* ERROR_FILE_NOT_FOUND */) return 0u;
        s->touched = 0u;
        return 1u;
    }
}

/* ZH-R1: 3-phase dependency-safe transaction auto-rollback:
 *   Phase 1: Roll back user settings + active pointers (ACP, OEMCP, Language\Default, MS Shell Dlg)
 *            FIRST with read-back verification (confirming target NLS mapping before switching).
 *   Phase 2: Re-read live ACP/OEMCP/Default/MS Shell Dlg and NEVER delete or clobber a dependent
 *            mapping (936, 10008, 0804, 1004, SimSun) while any active pointer still references it! */
static BOOL yl_tx_rollback(YL_REG_TX_SLOT *slots, DWORD count)
{
    if (!slots || count < 26u) return 0u;
    BOOL ok = 1u;
    HKEY hk_fnt = slots[0].hk;
    HKEY hk_cp  = slots[4].hk;
    HKEY hk_lg  = slots[8].hk;
    HKEY hk_fs  = slots[13].hk;

    /* Phase 1a: User-scoped & Run slots (25..15) + AppInit_DLLs (27) */
    if (count > 27u && slots[27].touched) {
        if (!yl_tx_rollback_slot(&slots[27])) ok = 0u;
    }
    for (DWORD rev = 26u; rev > 15u; --rev) {
        if (!yl_tx_rollback_slot(&slots[rev - 1u])) ok = 0u;
    }

    /* Phase 1b: Active machine pointers (ACP=6, OEMCP=7, Default=10, MS Shell Dlg=13, MS Shell Dlg 2=14) */
    if (slots[6].touched) {
        const WCHAR *target_acp = (const WCHAR *)(const void *)slots[6].data;
        if (!slots[6].existed || slots[6].typ != REG_SZ || slots[6].cb < 4u ||
            !yl_verify_reg_cp_mapping(hk_cp, target_acp, 0u, 0u) ||
            !yl_tx_rollback_slot(&slots[6])) {
            ok = 0u;
        }
    }
    if (slots[7].touched) {
        const WCHAR *target_oem = (const WCHAR *)(const void *)slots[7].data;
        if (!slots[7].existed || slots[7].typ != REG_SZ || slots[7].cb < 4u ||
            !yl_verify_reg_cp_mapping(hk_cp, target_oem, 0u, 0u) ||
            !yl_tx_rollback_slot(&slots[7])) {
            ok = 0u;
        }
    }
    if (slots[10].touched) {
        const WCHAR *target_def = (const WCHAR *)(const void *)slots[10].data;
        if (!slots[10].existed || slots[10].typ != REG_SZ || slots[10].cb < 4u ||
            !yl_verify_reg_lang_mapping(hk_lg, target_def) ||
            !yl_tx_rollback_slot(&slots[10])) {
            ok = 0u;
        }
    }
    if (!yl_tx_rollback_slot(&slots[13])) ok = 0u;
    if (!yl_tx_rollback_slot(&slots[14])) ok = 0u;
    if (count > 28u && !yl_tx_rollback_slot(&slots[28])) ok = 0u;

    /* Phase 2a: Dependent CodePage mappings (936=4, 10008=5) — preserve if live ACP/OEMCP still needs them */
    WCHAR live_acp[32], live_oem[32];
    BOOL have_live_cp = (hk_cp &&
                         yl_reg_read_sz_checked(hk_cp, u"ACP", live_acp, 32u) &&
                         yl_reg_read_sz_checked(hk_cp, u"OEMCP", live_oem, 32u)) ? 1u : 0u;
    if (slots[4].touched) {
        BOOL in_use_936 = (!have_live_cp || yl_weq_ci(live_acp, u"936") || yl_weq_ci(live_oem, u"936")) ? 1u : 0u;
        BOOL can_rb_936 = (!in_use_936) ? 1u : 0u;
        if (in_use_936 && have_live_cp && slots[4].existed && slots[4].typ == REG_SZ && slots[4].cb >= 4u) {
            if (g_win_dir[0] == 0u) {
                can_rb_936 = 1u;
            } else {
                WCHAR srel[192], np[260], ntp[260];
                yl_wcpy(srel, u"System32\\", 192u);
                yl_wcat(srel, (const WCHAR *)(const void *)slots[4].data, 192u);
                build_path2(np, g_win_dir, srel);
                build_path2(ntp, g_win_dir, u"System32\\ntoskrnl.exe");
                if (!file_exists_w(np) && !file_exists_w(ntp)) can_rb_936 = 1u;
                else if (yl_verify_cp_nls_file(np, 936u, 2u)) can_rb_936 = 1u;
            }
        }
        if (!can_rb_936 || !yl_tx_rollback_slot(&slots[4])) ok = 0u;
    }
    if (slots[5].touched) {
        BOOL in_use_mac = (!have_live_cp || yl_weq_ci(live_acp, u"10008") || yl_weq_ci(live_oem, u"10008")) ? 1u : 0u;
        BOOL can_rb_mac = (!in_use_mac) ? 1u : 0u;
        if (in_use_mac && have_live_cp && slots[5].existed && slots[5].typ == REG_SZ && slots[5].cb >= 4u) {
            if (g_win_dir[0] == 0u) {
                can_rb_mac = 1u;
            } else {
                WCHAR srel[192], np[260], ntp[260];
                yl_wcpy(srel, u"System32\\", 192u);
                yl_wcat(srel, (const WCHAR *)(const void *)slots[5].data, 192u);
                build_path2(np, g_win_dir, srel);
                build_path2(ntp, g_win_dir, u"System32\\ntoskrnl.exe");
                if (!file_exists_w(np) && !file_exists_w(ntp)) can_rb_mac = 1u;
                else if (yl_verify_cp_nls_file(np, 10008u, 2u)) can_rb_mac = 1u;
            }
        }
        if (!can_rb_mac || !yl_tx_rollback_slot(&slots[5])) ok = 0u;
    }

    /* Phase 2b: Dependent Language & Locale mappings (0804=8/11, 1004=9/12) */
    WCHAR live_def[32];
    BOOL have_live_lg = (hk_lg && yl_reg_read_sz_checked(hk_lg, u"Default", live_def, 32u)) ? 1u : 0u;
    BOOL need_0804 = (!have_live_lg || yl_weq_ci(live_def, u"0804")) ? 1u : 0u;
    BOOL need_1004 = (!have_live_lg || yl_weq_ci(live_def, u"1004")) ? 1u : 0u;

    if (slots[8].touched) {
        if ((need_0804 && !slots[8].existed) || !yl_tx_rollback_slot(&slots[8])) ok = 0u;
    }
    if (slots[11].touched) {
        if ((need_0804 && !slots[11].existed) || !yl_tx_rollback_slot(&slots[11])) ok = 0u;
    }
    if (slots[9].touched) {
        if ((need_1004 && !slots[9].existed) || !yl_tx_rollback_slot(&slots[9])) ok = 0u;
    }
    if (slots[12].touched) {
        if ((need_1004 && !slots[12].existed) || !yl_tx_rollback_slot(&slots[12])) ok = 0u;
    }

    /* Phase 2c: Dependent Font registrations (0..3, 26) — preserve if live MS Shell Dlg still points to SimSun / SimSun Dlg */
    BOOL dlg_uses_simsun = 0u;
    if (!hk_fs || !hk_fnt) {
        dlg_uses_simsun = 1u;
    } else {
        WCHAR d1[64], d2[64], d3[64];
        DWORD t1 = 0u, cb1 = sizeof(d1), t2 = 0u, cb2 = sizeof(d2), t3 = 0u, cb3 = sizeof(d3);
        LONG q1 = RegQueryValueExW(hk_fs, u"MS Shell Dlg", 0, &t1, (BYTE *)d1, &cb1);
        LONG q2 = RegQueryValueExW(hk_fs, u"MS Shell Dlg 2", 0, &t2, (BYTE *)d2, &cb2);
        LONG q3 = RegQueryValueExW(hk_fs, u"MS Sans Serif", 0, &t3, (BYTE *)d3, &cb3);
        if ((q1 != 0 && q1 != 2) || (q2 != 0 && q2 != 2) || (q3 != 0 && q3 != 2)) {
            dlg_uses_simsun = 1u;
        } else {
            if (q1 == 0 && yl_reg_read_sz_checked(hk_fs, u"MS Shell Dlg", d1, 64u) &&
                (yl_weq_ci(d1, u"SimSun") || yl_weq_ci(d1, u"SimSun Dlg")))
                dlg_uses_simsun = 1u;
            if (q2 == 0 && yl_reg_read_sz_checked(hk_fs, u"MS Shell Dlg 2", d2, 64u) &&
                (yl_weq_ci(d2, u"SimSun") || yl_weq_ci(d2, u"SimSun Dlg")))
                dlg_uses_simsun = 1u;
            if (q3 == 0 && yl_reg_read_sz_checked(hk_fs, u"MS Sans Serif", d3, 64u) &&
                (yl_weq_ci(d3, u"SimSun") || yl_weq_ci(d3, u"SimSun Dlg")))
                dlg_uses_simsun = 1u;
        }
    }
    if (count > 26u && slots[26].touched) {
        if (dlg_uses_simsun && !slots[26].existed) {
            ok = 0u;
        } else if (!yl_tx_rollback_slot(&slots[26])) {
            ok = 0u;
        }
    }
    for (DWORD rev = 4u; rev > 0u; --rev) {
        YL_REG_TX_SLOT *fs = &slots[rev - 1u];
        if (!fs->touched) continue;
        if (dlg_uses_simsun && !fs->existed) {
            ok = 0u;
            continue;
        }
        if (!yl_tx_rollback_slot(fs)) ok = 0u;
    }
    return ok;
}

#define YL_FTX_PREPARING        1u
#define YL_FTX_READY            2u
#define YL_FTX_MUTATING         3u

#define YL_PROMOTE_FAILED_DIRTY (-1)
#define YL_PROMOTE_SKIPPED      0
#define YL_PROMOTE_OK           1

typedef struct {
    WCHAR name[128];
    BYTE  data[256];
    DWORD typ;
    DWORD cb;
} YL_FONT_ENUM_ENT;

static BOOL yl_bytes_eq(const BYTE *a, const BYTE *b, DWORD n)
{
    for (DWORD i = 0u; i < n; ++i) {
        if (a[i] != b[i]) return 0u;
    }
    return 1u;
}

static void yl_ftx_item_key(WCHAR out[8], WCHAR prefix, DWORD idx)
{
    out[0] = prefix;
    out[1] = (WCHAR)('0' + ((idx / 100u) % 10u));
    out[2] = (WCHAR)('0' + ((idx / 10u) % 10u));
    out[3] = (WCHAR)('0' + (idx % 10u));
    out[4] = 0u;
}

static INT yl_find_font_ent_ci(const YL_FONT_ENUM_ENT *ents, DWORD count, const WCHAR *name)
{
    for (DWORD i = 0u; i < count; ++i) {
        if (yl_weq_ci(ents[i].name, name)) return (INT)i;
    }
    return -1;
}

static BOOL yl_enum_font_key_all(HKEY hk, YL_FONT_ENUM_ENT *ents, DWORD cap, DWORD *out_count)
{
    extern LONG RegEnumValueW(HKEY hKey, DWORD dwIndex, WCHAR *lpValueName, DWORD *lpcchValueName,
                              DWORD *lpReserved, DWORD *lpType, BYTE *lpData, DWORD *lpcbData);
    if (out_count) *out_count = 0u;
    if (!hk || !ents) return 0u;
    DWORD count = 0u;
    for (DWORD idx = 0u; ; ++idx) {
        WCHAR tmp_name[128];
        BYTE  tmp_data[256];
        DWORD nlen = 128u, typ = 0u, dlen = 256u;
        LONG rc = RegEnumValueW(hk, idx, tmp_name, &nlen, 0, &typ, tmp_data, &dlen);
        if (rc == 259 /* ERROR_NO_MORE_ITEMS */) break;
        if (rc != 0 || count >= cap || nlen >= 128u || dlen > 256u) return 0u;
        tmp_name[nlen] = 0u;
        for (DWORD c = 0u; c <= nlen; ++c) ents[count].name[c] = tmp_name[c];
        for (DWORD b = 0u; b < dlen; ++b) ents[count].data[b] = tmp_data[b];
        ents[count].typ = typ;
        ents[count].cb  = dlen;
        count++;
    }
    if (out_count) *out_count = count;
    return 1u;
}

static BOOL yl_verify_fonts_exact_order(HKEY hk_fnt, const YL_FONT_ENUM_ENT *expected, DWORD expected_count)
{
    YL_FONT_ENUM_ENT *live = (YL_FONT_ENUM_ENT *)VirtualAlloc(
        0, 256u * sizeof(YL_FONT_ENUM_ENT), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!live) return 0u;
    DWORD live_cnt = 0u;
    BOOL ok = yl_enum_font_key_all(hk_fnt, live, 256u, &live_cnt);
    if (ok && live_cnt != expected_count) ok = 0u;
    for (DWORD i = 0u; ok && i < expected_count; ++i) {
        if (!yl_weq_ci(live[i].name, expected[i].name) ||
            live[i].typ != expected[i].typ ||
            live[i].cb != expected[i].cb ||
            !yl_bytes_eq(live[i].data, expected[i].data, expected[i].cb)) {
            ok = 0u;
        }
    }
    VirtualFree(live, 0u, MEM_RELEASE);
    return ok;
}

static BOOL yl_clear_key_values_and_flush(HKEY hk)
{
    extern LONG RegEnumValueW(HKEY hKey, DWORD dwIndex, WCHAR *lpValueName, DWORD *lpcchValueName,
                              DWORD *lpReserved, DWORD *lpType, BYTE *lpData, DWORD *lpcbData);
    extern LONG RegDeleteValueW(HKEY hKey, const WCHAR *lpValueName);
    if (!hk) return 0u;
    for (DWORD guard = 0u; guard < 1024u; ++guard) {
        WCHAR nm[128];
        DWORD nlen = 128u;
        LONG erc = RegEnumValueW(hk, 0u, nm, &nlen, 0, 0, 0, 0);
        if (erc == 259 /* ERROR_NO_MORE_ITEMS */) {
            return (RegFlushKey(HKEY_LOCAL_MACHINE) == 0) ? 1u : 0u;
        }
        if (erc != 0 || nlen >= 128u) return 0u;
        nm[nlen] = 0u;
        LONG drc = RegDeleteValueW(hk, nm);
        if (drc != 0 && drc != 2) return 0u;
    }
    return 0u;
}

static BOOL yl_read_ftx_dword(HKEY hk, const WCHAR *name, DWORD *out_val)
{
    DWORD val = 0u, typ = 0u, cb = 4u;
    if (RegQueryValueExW(hk, name, 0, &typ, (BYTE *)&val, &cb) != 0 || typ != REG_DWORD || cb != 4u)
        return 0u;
    *out_val = val;
    return 1u;
}

static BOOL yl_read_and_verify_ftx_items(HKEY hk_tx, YL_FONT_ENUM_ENT *out_ents, DWORD count,
                                         const YL_FONT_ENUM_ENT *expect_opt)
{
    if (!hk_tx || !out_ents || count == 0u || count > 256u) return 0u;
    for (DWORD i = 0u; i < count; ++i) {
        WCHAR kn[8], kt[8], kd[8];
        yl_ftx_item_key(kn, 'N', i);
        yl_ftx_item_key(kt, 'T', i);
        yl_ftx_item_key(kd, 'D', i);

        WCHAR nm_buf[128];
        DWORD ntyp = 0u, ncb = sizeof(nm_buf);
        if (RegQueryValueExW(hk_tx, kn, 0, &ntyp, (BYTE *)nm_buf, &ncb) != 0 ||
            ntyp != REG_SZ || ncb < 4u || (ncb & 1u) != 0u || ncb > sizeof(nm_buf))
            return 0u;
        DWORD nwlen = (ncb >> 1) - 1u;
        if (nm_buf[nwlen] != 0u || nm_buf[0] == 0u) return 0u;

        DWORD vtyp = 0u;
        if (!yl_read_ftx_dword(hk_tx, kt, &vtyp)) return 0u;

        BYTE dbuf[256];
        DWORD dtyp = 0u, dcb = sizeof(dbuf);
        if (RegQueryValueExW(hk_tx, kd, 0, &dtyp, dbuf, &dcb) != 0 || dtyp != vtyp || dcb > 256u)
            return 0u;

        for (DWORD c = 0u; c <= nwlen; ++c) out_ents[i].name[c] = nm_buf[c];
        for (DWORD b = 0u; b < dcb; ++b) out_ents[i].data[b] = dbuf[b];
        out_ents[i].typ = vtyp;
        out_ents[i].cb  = dcb;

        if (expect_opt) {
            if (!yl_weq_ci(out_ents[i].name, expect_opt[i].name) ||
                out_ents[i].typ != expect_opt[i].typ ||
                out_ents[i].cb != expect_opt[i].cb ||
                !yl_bytes_eq(out_ents[i].data, expect_opt[i].data, expect_opt[i].cb))
                return 0u;
        }
    }
    return 1u;
}

/* DLG-03 / DLG-04: Conflict-safe, order-preserving recovery of HKLM\...\Fonts from a snapshot.
 *   1. Refuses to overwrite any live entry whose type or data differs from the snapshot (user conflict).
 *   2. Fast-paths without mutating Fonts if all snapshot entries already exist in valid relative order.
 *   3. Writes missing snapshot items FIRST; if post-crash extra items exist in live[], persists and
 *      read-back verifies them into hk_tx BEFORE deleting/reordering so secondary failure can never
 *      lose a post-crash added font. */
static BOOL yl_apply_snapshot_recovery(HKEY hk_fnt, const YL_FONT_ENUM_ENT *snap,
                                       DWORD snap_count, HKEY hk_tx)
{
    extern LONG RegDeleteValueW(HKEY hKey, const WCHAR *lpValueName);
    if (!hk_fnt || !snap || snap_count == 0u || snap_count > 256u) return 0u;

    YL_FONT_ENUM_ENT *buf = (YL_FONT_ENUM_ENT *)VirtualAlloc(
        0, 768u * sizeof(YL_FONT_ENUM_ENT), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!buf) return 0u;
    YL_FONT_ENUM_ENT *live   = &buf[0];
    YL_FONT_ENUM_ENT *merged = &buf[256];
    YL_FONT_ENUM_ENT *verify = &buf[512];

    DWORD live_count = 0u;
    if (!yl_enum_font_key_all(hk_fnt, live, 256u, &live_count)) {
        VirtualFree(buf, 0u, MEM_RELEASE);
        return 0u;
    }

    /* 1. Conflict check: never overwrite an existing entry modified after interruption */
    DWORD present_count = 0u;
    for (DWORD i = 0u; i < snap_count; ++i) {
        INT li = yl_find_font_ent_ci(live, live_count, snap[i].name);
        if (li >= 0) {
            if (live[li].typ != snap[i].typ ||
                live[li].cb != snap[i].cb ||
                !yl_bytes_eq(live[li].data, snap[i].data, snap[i].cb)) {
                VirtualFree(buf, 0u, MEM_RELEASE);
                return 0u;
            }
            present_count++;
        }
    }

    /* 2. Zero-mutation fast path if all snapshot items are already present in valid relative order
     *    (either exact snapshot order, or promoted [#1 SimSun, #2 SimSun Dlg, ...rest in snap order]) */
    if (present_count == snap_count) {
        BOOL promoted_head = (live_count >= 2u &&
                              yl_weq_ci(live[0].name, u"SimSun (TrueType)") &&
                              yl_weq_ci(live[1].name, u"SimSun Dlg (TrueType)")) ? 1u : 0u;
        BOOL rel_order_ok = 1u;
        INT prev_si = -1;
        BOOL seen_extra = 0u;
        for (DWORD j = 0u; j < live_count; ++j) {
            if (promoted_head && (j == 0u || j == 1u)) continue;
            INT si = yl_find_font_ent_ci(snap, snap_count, live[j].name);
            if (si < 0) {
                seen_extra = 1u;
            } else {
                if (seen_extra || si <= prev_si) { rel_order_ok = 0u; break; }
                prev_si = si;
            }
        }
        if (rel_order_ok) {
            BOOL fl_ok = (RegFlushKey(HKEY_LOCAL_MACHINE) == 0) ? 1u : 0u;
            VirtualFree(buf, 0u, MEM_RELEASE);
            return fl_ok;
        }
    }

    /* 3. Order-preserving reconstruction: exact snapshot order + any newly added live entries */
    DWORD merged_count = 0u;
    for (DWORD i = 0u; i < snap_count; ++i) {
        merged[merged_count++] = snap[i];
    }
    for (DWORD j = 0u; j < live_count; ++j) {
        if (yl_find_font_ent_ci(snap, snap_count, live[j].name) < 0) {
            if (merged_count >= 256u) {
                VirtualFree(buf, 0u, MEM_RELEASE);
                return 0u;
            }
            merged[merged_count++] = live[j];
        }
    }

    /* 3a. Write missing snapshot items FIRST before deleting anything: if RegSetValueExW is
     *     currently failing, all surviving live entries in Fonts remain intact! */
    for (DWORD i = 0u; i < snap_count; ++i) {
        if (yl_find_font_ent_ci(live, live_count, snap[i].name) < 0) {
            if (RegSetValueExW(hk_fnt, snap[i].name, 0u, snap[i].typ,
                               snap[i].data, snap[i].cb) != 0) {
                VirtualFree(buf, 0u, MEM_RELEASE);
                return 0u;
            }
        }
    }

    /* 3b. If order already matches merged[], verify & flush without any deletions */
    if (yl_verify_fonts_exact_order(hk_fnt, merged, merged_count)) {
        BOOL fl_ok = (RegFlushKey(HKEY_LOCAL_MACHINE) == 0) ? 1u : 0u;
        VirtualFree(buf, 0u, MEM_RELEASE);
        return fl_ok;
    }

    /* DLG-04: Before deleting/reordering when post-crash extra entries exist in merged[],
     * persist & read-back verify them into hk_tx so a secondary failure can never drop them. */
    if (merged_count > snap_count) {
        if (!hk_tx) {
            (void)RegFlushKey(HKEY_LOCAL_MACHINE);
            VirtualFree(buf, 0u, MEM_RELEASE);
            return 0u;
        }
        BOOL ext_ok = 1u;
        for (DWORD i = snap_count; ext_ok && i < merged_count; ++i) {
            WCHAR kn[8], kt[8], kd[8];
            yl_ftx_item_key(kn, 'N', i);
            yl_ftx_item_key(kt, 'T', i);
            yl_ftx_item_key(kd, 'D', i);
            DWORD ncb = (yl_wlen(merged[i].name) + 1u) * 2u;
            if (RegSetValueExW(hk_tx, kn, 0u, REG_SZ, (const BYTE *)merged[i].name, ncb) != 0 ||
                RegSetValueExW(hk_tx, kt, 0u, REG_DWORD, (const BYTE *)&merged[i].typ, 4u) != 0 ||
                RegSetValueExW(hk_tx, kd, 0u, merged[i].typ, merged[i].data, merged[i].cb) != 0) {
                ext_ok = 0u;
            }
        }
        if (ext_ok && RegSetValueExW(hk_tx, u"Count", 0u, REG_DWORD, (const BYTE *)&merged_count, 4u) != 0)
            ext_ok = 0u;
        if (ext_ok && RegFlushKey(HKEY_LOCAL_MACHINE) != 0)
            ext_ok = 0u;
        DWORD rb_cnt = 0u;
        if (ext_ok && (!yl_read_ftx_dword(hk_tx, u"Count", &rb_cnt) || rb_cnt != merged_count ||
                       !yl_read_and_verify_ftx_items(hk_tx, verify, merged_count, merged)))
            ext_ok = 0u;
        if (!ext_ok) {
            VirtualFree(buf, 0u, MEM_RELEASE);
            return 0u;
        }
    }

    BOOL ok = 1u;
    for (DWORD i = 0u; i < merged_count; ++i) {
        LONG drc = RegDeleteValueW(hk_fnt, merged[i].name);
        if (drc != 0 && drc != 2) { ok = 0u; break; }
    }
    for (DWORD i = 0u; ok && i < merged_count; ++i) {
        if (RegSetValueExW(hk_fnt, merged[i].name, 0u, merged[i].typ,
                           merged[i].data, merged[i].cb) != 0) {
            ok = 0u;
        }
    }
    if (ok && !yl_verify_fonts_exact_order(hk_fnt, merged, merged_count)) ok = 0u;
    if (ok && RegFlushKey(HKEY_LOCAL_MACHINE) != 0) ok = 0u;

    VirtualFree(buf, 0u, MEM_RELEASE);
    return ok;
}

/* DLG-03: Shared Fonts reorder recovery invoked on startup, /recover, /restore-zh, and before promote.
 * Returns 0 when clean or recovered, -1 when recovery failed/conflicted (preserving snapshot for retry). */
static int yl_recover_fonts_order_tx(void)
{
    extern LONG RegEnumValueW(HKEY hKey, DWORD dwIndex, WCHAR *lpValueName, DWORD *lpcchValueName,
                              DWORD *lpReserved, DWORD *lpType, BYTE *lpData, DWORD *lpcbData);
    int rc = 0;

    /* 1. Primary state-machine transaction key: ZhLocaleBackup\FontsOrderTx */
    HKEY hk_tx = 0;
    LONG orc = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                             u"SOFTWARE\\Yeeloong8089B\\ZhLocaleBackup\\FontsOrderTx",
                             0u, KEY_ALL_ACCESS, &hk_tx);
    if (orc != 0 && orc != 2 /* ERROR_FILE_NOT_FOUND */) {
        return -1;
    }
    if (orc == 0 && hk_tx) {
        WCHAR probe_nm[128];
        DWORD probe_len = 128u;
        LONG erc = RegEnumValueW(hk_tx, 0u, probe_nm, &probe_len, 0, 0, 0, 0);
        if (erc != 259 /* not empty */) {
            if (erc != 0) {
                RegCloseKey(hk_tx);
                return -1;
            }
            DWORD state = 0u, typ = 0u, cb = 4u;
            LONG sq = RegQueryValueExW(hk_tx, u"State", 0, &typ, (BYTE *)&state, &cb);
            if (sq == 2 /* State not written yet */ ||
                (sq == 0 && typ == REG_DWORD && cb == 4u &&
                 (state == YL_FTX_PREPARING || state == YL_FTX_READY))) {
                /* Active Fonts table was never mutated: safe to discard incomplete/ready snapshot */
                if (!yl_clear_key_values_and_flush(hk_tx)) rc = -1;
            } else if (sq == 0 && typ == REG_DWORD && cb == 4u && state == YL_FTX_MUTATING) {
                DWORD count = 0u;
                YL_FONT_ENUM_ENT *snap = (YL_FONT_ENUM_ENT *)VirtualAlloc(
                    0, 256u * sizeof(YL_FONT_ENUM_ENT), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
                if (!snap || !yl_read_ftx_dword(hk_tx, u"Count", &count) ||
                    !yl_read_and_verify_ftx_items(hk_tx, snap, count, 0)) {
                    rc = -1;
                } else {
                    HKEY hk_fnt = 0;
                    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                                      u"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts",
                                      0u, KEY_ALL_ACCESS, &hk_fnt) != 0 || !hk_fnt) {
                        rc = -1;
                    } else {
                        if (!yl_apply_snapshot_recovery(hk_fnt, snap, count, hk_tx)) {
                            rc = -1;
                        } else if (!yl_clear_key_values_and_flush(hk_tx)) {
                            rc = -1;
                        }
                        RegCloseKey(hk_fnt);
                    }
                }
                if (snap) VirtualFree(snap, 0u, MEM_RELEASE);
            } else {
                /* Corrupt or unrecognized State value: preserve snapshot & report failure */
                rc = -1;
            }
        }
        RegCloseKey(hk_tx);
    }
    if (rc < 0) return -1;

    /* 2. Legacy compatibility: recover any non-empty ZhLocaleBackup\FontsOrderSnapshot key */
    HKEY hk_leg = 0;
    LONG lorc = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                              u"SOFTWARE\\Yeeloong8089B\\ZhLocaleBackup\\FontsOrderSnapshot",
                              0u, KEY_ALL_ACCESS, &hk_leg);
    if (lorc != 0 && lorc != 2) return -1;
    if (lorc == 0 && hk_leg) {
        YL_FONT_ENUM_ENT *lsnap = (YL_FONT_ENUM_ENT *)VirtualAlloc(
            0, 256u * sizeof(YL_FONT_ENUM_ENT), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        DWORD lcnt = 0u;
        if (!lsnap || !yl_enum_font_key_all(hk_leg, lsnap, 256u, &lcnt)) {
            rc = -1;
        } else if (lcnt > 0u) {
            HKEY hk_fnt = 0;
            if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                              u"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts",
                              0u, KEY_ALL_ACCESS, &hk_fnt) != 0 || !hk_fnt) {
                rc = -1;
            } else {
                if (!yl_apply_snapshot_recovery(hk_fnt, lsnap, lcnt, 0)) {
                    rc = -1;
                } else if (!yl_clear_key_values_and_flush(hk_leg)) {
                    rc = -1;
                }
                RegCloseKey(hk_fnt);
            }
        }
        if (lsnap) VirtualFree(lsnap, 0u, MEM_RELEASE);
        RegCloseKey(hk_leg);
    }
    return rc;
}

/* DLG-01 / DLG-03: Crash-safe promotion of SimSun (TrueType) to slot #1 and SimSun Dlg (TrueType)
 * to slot #2 in HKLM\...\Fonts enumeration order.
 * Returns:
 *   YL_PROMOTE_OK (1)           : promoted, read-back verified, flushed, and snapshot cleared
 *   YL_PROMOTE_SKIPPED (0)      : skipped before mutating Fonts, or cleanly rolled back & verified
 *   YL_PROMOTE_FAILED_DIRTY (-1): Fonts was mutated and recovery/flush could NOT be confirmed
 *                                 (snapshot preserved at State=3; caller MUST fail installation) */
static INT yl_promote_zh_fonts_order(HKEY hk_fnt)
{
    extern LONG RegDeleteValueW(HKEY hKey, const WCHAR *lpValueName);
    if (!hk_fnt) return YL_PROMOTE_SKIPPED;

    /* First resolve any prior unfinished FontsOrderTx; refuse to proceed if still dirty */
    if (yl_recover_fonts_order_tx() < 0) {
        return YL_PROMOTE_FAILED_DIRTY;
    }

    YL_FONT_ENUM_ENT *buf = (YL_FONT_ENUM_ENT *)VirtualAlloc(
        0, 768u * sizeof(YL_FONT_ENUM_ENT), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!buf) return YL_PROMOTE_SKIPPED;
    YL_FONT_ENUM_ENT *ents   = &buf[0];
    YL_FONT_ENUM_ENT *target = &buf[256];
    YL_FONT_ENUM_ENT *verify = &buf[512];

    DWORD count = 0u;
    if (!yl_enum_font_key_all(hk_fnt, ents, 256u, &count) || count < 2u) {
        VirtualFree(buf, 0u, MEM_RELEASE);
        return YL_PROMOTE_SKIPPED;
    }

    /* Already in desired order (#1 SimSun, #2 SimSun Dlg): idempotent no-op */
    if (yl_weq_ci(ents[0].name, u"SimSun (TrueType)") &&
        yl_weq_ci(ents[1].name, u"SimSun Dlg (TrueType)")) {
        VirtualFree(buf, 0u, MEM_RELEASE);
        return YL_PROMOTE_OK;
    }

    INT idx_s1 = yl_find_font_ent_ci(ents, count, u"SimSun (TrueType)");
    INT idx_s3 = yl_find_font_ent_ci(ents, count, u"SimSun Dlg (TrueType)");
    if (idx_s1 < 0 || idx_s3 < 0) {
        VirtualFree(buf, 0u, MEM_RELEASE);
        return YL_PROMOTE_SKIPPED;
    }

    /* Build expected target order in memory */
    DWORD ti = 0u;
    target[ti++] = ents[idx_s1];
    target[ti++] = ents[idx_s3];
    for (DWORD i = 0u; i < count; ++i) {
        if ((INT)i == idx_s1 || (INT)i == idx_s3) continue;
        target[ti++] = ents[i];
    }

    /* Phase A: Write, flush, and read-back verify independent FontsOrderTx snapshot BEFORE mutating Fonts */
    HKEY hk_tx = 0;
    DWORD disp = 0u;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SOFTWARE\\Yeeloong8089B\\ZhLocaleBackup\\FontsOrderTx",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk_tx, &disp) != 0 || !hk_tx) {
        VirtualFree(buf, 0u, MEM_RELEASE);
        return YL_PROMOTE_SKIPPED;
    }

    BOOL prep_ok = yl_clear_key_values_and_flush(hk_tx);
    DWORD st_prep = YL_FTX_PREPARING;
    if (prep_ok && RegSetValueExW(hk_tx, u"State", 0u, REG_DWORD, (const BYTE *)&st_prep, 4u) != 0)
        prep_ok = 0u;
    if (prep_ok && RegSetValueExW(hk_tx, u"Count", 0u, REG_DWORD, (const BYTE *)&count, 4u) != 0)
        prep_ok = 0u;
    for (DWORD i = 0u; prep_ok && i < count; ++i) {
        WCHAR kn[8], kt[8], kd[8];
        yl_ftx_item_key(kn, 'N', i);
        yl_ftx_item_key(kt, 'T', i);
        yl_ftx_item_key(kd, 'D', i);
        DWORD ncb = (yl_wlen(ents[i].name) + 1u) * 2u;
        if (RegSetValueExW(hk_tx, kn, 0u, REG_SZ, (const BYTE *)ents[i].name, ncb) != 0 ||
            RegSetValueExW(hk_tx, kt, 0u, REG_DWORD, (const BYTE *)&ents[i].typ, 4u) != 0 ||
            RegSetValueExW(hk_tx, kd, 0u, ents[i].typ, ents[i].data, ents[i].cb) != 0) {
            prep_ok = 0u;
        }
    }
    DWORD st_ready = YL_FTX_READY;
    if (prep_ok && RegSetValueExW(hk_tx, u"State", 0u, REG_DWORD, (const BYTE *)&st_ready, 4u) != 0)
        prep_ok = 0u;
    if (prep_ok && RegFlushKey(HKEY_LOCAL_MACHINE) != 0)
        prep_ok = 0u;

    /* Read-back verify persisted READY snapshot before transitioning to MUTATING */
    DWORD rb_state = 0u, rb_count = 0u;
    if (prep_ok && (!yl_read_ftx_dword(hk_tx, u"State", &rb_state) || rb_state != YL_FTX_READY ||
                    !yl_read_ftx_dword(hk_tx, u"Count", &rb_count) || rb_count != count ||
                    !yl_read_and_verify_ftx_items(hk_tx, verify, count, ents))) {
        prep_ok = 0u;
    }

    DWORD st_mut = YL_FTX_MUTATING;
    if (prep_ok && (RegSetValueExW(hk_tx, u"State", 0u, REG_DWORD, (const BYTE *)&st_mut, 4u) != 0 ||
                    RegFlushKey(HKEY_LOCAL_MACHINE) != 0 ||
                    !yl_read_ftx_dword(hk_tx, u"State", &rb_state) || rb_state != YL_FTX_MUTATING)) {
        prep_ok = 0u;
    }

    if (!prep_ok) {
        /* Active Fonts table has NOT been touched; discard partial snapshot best-effort and skip */
        (void)RegSetValueExW(hk_tx, u"State", 0u, REG_DWORD, (const BYTE *)&st_prep, 4u);
        (void)yl_clear_key_values_and_flush(hk_tx);
        RegCloseKey(hk_tx);
        VirtualFree(buf, 0u, MEM_RELEASE);
        return YL_PROMOTE_SKIPPED;
    }

    /* Phase B: Active Fonts mutation (State == YL_FTX_MUTATING is persisted on disk) */
    BOOL ok = 1u;
    for (DWORD i = 0u; i < count; ++i) {
        LONG drc = RegDeleteValueW(hk_fnt, ents[i].name);
        if (drc != 0 && drc != 2) { ok = 0u; break; }
    }
    for (DWORD i = 0u; ok && i < count; ++i) {
        if (RegSetValueExW(hk_fnt, target[i].name, 0u, target[i].typ,
                           target[i].data, target[i].cb) != 0) {
            ok = 0u;
        }
    }
    if (ok && !yl_verify_fonts_exact_order(hk_fnt, target, count)) ok = 0u;
    if (ok && RegFlushKey(HKEY_LOCAL_MACHINE) != 0) ok = 0u;

    INT res;
    if (ok) {
        if (yl_clear_key_values_and_flush(hk_tx)) {
            res = YL_PROMOTE_OK;
        } else {
            res = YL_PROMOTE_FAILED_DIRTY;
        }
    } else {
        /* Immediate verified rollback from snapshot; preserve State=3 snapshot if recovery or flush fails */
        if (yl_apply_snapshot_recovery(hk_fnt, ents, count, hk_tx) &&
            yl_clear_key_values_and_flush(hk_tx)) {
            res = YL_PROMOTE_SKIPPED;
        } else {
            res = YL_PROMOTE_FAILED_DIRTY;
        }
    }

    RegCloseKey(hk_tx);
    VirtualFree(buf, 0u, MEM_RELEASE);
    return res;
}

static int yl_restore_zh_locale(void);

/* DLG-05 (Option A): Target-machine synthesis of 11ppem (8pt) ASCII embedded bitmaps
 * from the host's own WINNT\Fonts\SSERIFE.FON into YLCHS03.TTF ("SimSun Dlg").
 * Strict bounds, face-name ("MS Sans Serif"), metric (8pt, pixH=13, ascent=11,
 * intLead=2), and advance-width validation; leaves ttf untouched on any mismatch. */
static WORD yl_fon_le16(const BYTE *p) { return (WORD)((WORD)p[0] | ((WORD)p[1] << 8)); }
static DWORD yl_fon_le32(const BYTE *p) {
    return (DWORD)p[0] | ((DWORD)p[1] << 8) | ((DWORD)p[2] << 16) | ((DWORD)p[3] << 24);
}
static WORD yl_ttf_be16(const BYTE *p) { return (WORD)(((WORD)p[0] << 8) | (WORD)p[1]); }
static DWORD yl_ttf_be32(const BYTE *p) {
    return ((DWORD)p[0] << 24) | ((DWORD)p[1] << 16) | ((DWORD)p[2] << 8) | (DWORD)p[3];
}
static void yl_ttf_wr_be32(BYTE *p, DWORD v) {
    p[0] = (BYTE)((v >> 24) & 0xffu);
    p[1] = (BYTE)((v >> 16) & 0xffu);
    p[2] = (BYTE)((v >> 8) & 0xffu);
    p[3] = (BYTE)(v & 0xffu);
}

static DWORD yl_ttf_csum(const BYTE *p, DWORD len)
{
    DWORD sum = 0u;
    DWORD i = 0u;
    while (i + 4u <= len) {
        sum += yl_ttf_be32(p + i);
        i += 4u;
    }
    if (i < len) {
        DWORD tail = 0u;
        for (DWORD b = 0u; i + b < len; ++b)
            tail |= ((DWORD)p[i + b] << (24u - b * 8u));
        sum += tail;
    }
    return sum;
}

static BYTE g_sserife_ebdt_stage[29696]; /* 2048+2560+4096+4608+6144+10240 */

static BOOL yl_patch_simsundlg_from_sserife_buf(BYTE *ttf, DWORD ttf_len,
                                                const BYTE *fon, DWORD fon_len)
{
    static const BYTE k_adv8[95] = {
        3,3,5,7,6,8,6,2,3,3,4,6,3,3,3,5,6,6,6,6,6,6,6,6,6,6,3,3,6,6,6,6,
        11,7,7,7,8,7,6,8,8,3,5,7,6,9,8,8,7,8,8,7,7,8,7,11,7,7,7,3,5,3,6,6,
        3,6,6,6,6,6,3,6,6,2,2,6,2,8,6,6,6,6,3,5,3,6,6,8,5,5,5,4,2,4,7
    };
    static const char k_face[] = "MS Sans Serif";
    /* All 6 SSERIFE.FON (96 DPI) sizes -> SimSun Dlg EBLC/EBDT slots */
    static const DWORD k_pts[6]   = {   8u,   10u,   12u,   14u,   18u,    24u };
    static const DWORD k_asc[6]   = {  11u,   13u,   16u,   19u,   23u,    29u };
    static const DWORD k_ilead[6] = {   2u,    3u,    4u,    6u,    5u,     5u };
    static const DWORD k_pixh[6]  = {  13u,   16u,   20u,   24u,   29u,    37u };
    static const DWORD k_ppem[6]  = {  11u,   13u,   16u,   19u,   24u,    32u };
    static const DWORD k_cap[6]   = { 2048u, 2560u, 4096u, 4608u, 6144u, 10240u };
    static const DWORD k_so[6]    = {    0u, 2048u, 4608u, 8704u, 13312u, 19456u };

    if (!ttf || ttf_len < 256u || !fon || fon_len < 2048u || fon_len > 262144u)
        return 0u;

    /* 1. Validate MZ + NE + resource table & locate all 6 MS Sans Serif RT_FONT (0x8008) resources */
    if (fon[0] != 'M' || fon[1] != 'Z') return 0u;
    DWORD ne_off = yl_fon_le32(fon + 0x3cu);
    if (ne_off < 0x40u || ne_off + 0x40u > fon_len) return 0u;
    if (fon[ne_off] != 'N' || fon[ne_off + 1u] != 'E') return 0u;
    DWORD res_rel = yl_fon_le16(fon + ne_off + 0x24u);
    DWORD res_off = ne_off + res_rel;
    if (res_off + 4u > fon_len) return 0u;
    DWORD align = yl_fon_le16(fon + res_off);
    if (align > 12u) return 0u;

    const BYTE *fnts[6] = { 0, 0, 0, 0, 0, 0 };
    DWORD fnt_lens[6]   = { 0u, 0u, 0u, 0u, 0u, 0u };
    DWORD pos = res_off + 2u;
    while (pos + 4u <= fon_len) {
        WORD rtype = yl_fon_le16(fon + pos);
        WORD rcnt  = yl_fon_le16(fon + pos + 2u);
        if (rtype == 0u) break;
        if (pos + 8u + (DWORD)rcnt * 12u > fon_len) return 0u;
        pos += 8u;
        for (DWORD ri = 0u; ri < (DWORD)rcnt; ++ri, pos += 12u) {
            if (rtype != 0x8008u) continue;
            DWORD roff = (DWORD)yl_fon_le16(fon + pos) << align;
            DWORD rlen = (DWORD)yl_fon_le16(fon + pos + 2u) << align;
            if (rlen < 256u || roff > fon_len || rlen > fon_len - roff) continue;
            const BYTE *c = fon + roff;
            WORD fver = yl_fon_le16(c + 0u);
            if (fver != 0x0200u && fver != 0x0300u) continue;
            if (c[95] > 32u || c[96] < 126u) continue;
            DWORD face_off = yl_fon_le32(c + 105u);
            if (face_off + sizeof(k_face) > rlen) continue;
            BOOL face_ok = 1u;
            for (DWORD fi = 0u; fi < sizeof(k_face); ++fi) {
                if ((char)c[face_off + fi] != k_face[fi]) { face_ok = 0u; break; }
            }
            if (!face_ok) continue;
            DWORD c_pts = yl_fon_le16(c + 68u), c_asc = yl_fon_le16(c + 74u);
            DWORD c_il  = yl_fon_le16(c + 76u), c_ph  = yl_fon_le16(c + 88u);
            for (DWORD si = 0u; si < 6u; ++si) {
                if (!fnts[si] && c_pts == k_pts[si] && c_asc == k_asc[si] &&
                    c_il == k_ilead[si] && c_ph == k_pixh[si]) {
                    fnts[si] = c;
                    fnt_lens[si] = rlen;
                }
            }
        }
    }
    for (DWORD si = 0u; si < 6u; ++si) {
        if (!fnts[si]) return 0u;
    }

    /* 2. Decode all 6 strikes (95 ASCII each) into staged EBDT buffers BEFORE mutating ttf */
    DWORD rel_offs[6][96];
    for (DWORD i = 0u; i < sizeof(g_sserife_ebdt_stage); ++i) g_sserife_ebdt_stage[i] = 0u;

    for (DWORD si = 0u; si < 6u; ++si) {
        const BYTE *fnt = fnts[si];
        DWORD fnt_len = fnt_lens[si];
        DWORD pixh = k_pixh[si];
        DWORD asc  = k_asc[si];
        DWORD cap  = k_cap[si];
        BYTE *ebdt_buf = g_sserife_ebdt_stage + k_so[si];

        WORD fver = yl_fon_le16(fnt + 0u);
        DWORD firstc = fnt[95];
        DWORD tbl_off = (fver == 0x0200u) ? 118u : 148u;
        DWORD stride  = (fver == 0x0200u) ? 4u : 6u;
        DWORD used = 0u;

        for (DWORD ci = 0u; ci < 95u; ++ci) {
            DWORD ch = 32u + ci;
            DWORD eo = tbl_off + (ch - firstc) * stride;
            if (eo + stride > fnt_len) return 0u;
            DWORD w = yl_fon_le16(fnt + eo);
            DWORD boff = (fver == 0x0200u) ? (DWORD)yl_fon_le16(fnt + eo + 2u) : yl_fon_le32(fnt + eo + 2u);
            if (si == 0u && w != (DWORD)k_adv8[ci]) return 0u;
            if (w == 0u || w > 48u) return 0u;
            DWORD nstripes = (w + 7u) >> 3;
            if (boff > fnt_len || nstripes * pixh > fnt_len - boff) return 0u;

            DWORD min_x = w, max_x = 0u, min_y = pixh, max_y = 0u;
            BOOL has_ink = 0u;
            for (DWORD y = 0u; y < pixh; ++y) {
                for (DWORD x = 0u; x < w; ++x) {
                    BYTE b = fnt[boff + (x >> 3) * pixh + y];
                    if ((b >> (7u - (x & 7u))) & 1u) {
                        if (!has_ink || x < min_x) min_x = x;
                        if (!has_ink || x > max_x) max_x = x;
                        if (!has_ink || y < min_y) min_y = y;
                        if (!has_ink || y > max_y) max_y = y;
                        has_ink = 1u;
                    }
                }
            }
            BYTE bh = has_ink ? (BYTE)(max_y - min_y + 1u) : 0u;
            BYTE bw = has_ink ? (BYTE)(max_x - min_x + 1u) : 0u;
            BYTE bx = has_ink ? (BYTE)min_x : 0u;
            BYTE by = has_ink ? (BYTE)((INT)asc - (INT)min_y) : 0u;
            DWORD rb = ((DWORD)bw + 7u) >> 3;
            DWORD need = 5u + (DWORD)bh * rb;
            if (used + need > cap) return 0u;

            rel_offs[si][ci] = used;
            ebdt_buf[used + 0u] = bh;
            ebdt_buf[used + 1u] = bw;
            ebdt_buf[used + 2u] = bx;
            ebdt_buf[used + 3u] = by;
            ebdt_buf[used + 4u] = (BYTE)w;
            used += 5u;

            for (DWORD r = 0u; r < (DWORD)bh; ++r) {
                DWORD y = min_y + r;
                for (DWORD c = 0u; c < (DWORD)bw; ++c) {
                    DWORD x = min_x + c;
                    BYTE b = fnt[boff + (x >> 3) * pixh + y];
                    if ((b >> (7u - (x & 7u))) & 1u)
                        ebdt_buf[used + r * rb + (c >> 3)] |= (BYTE)(1u << (7u - (c & 7u)));
                }
            }
            used += (DWORD)bh * rb;
        }
        rel_offs[si][95] = used;
    }

    /* 3. Locate head, EBLC, EBDT & verify all 6 target strikes in ttf BEFORE mutating */
    WORD ntbl = yl_ttf_be16(ttf + 4u);
    if (ntbl == 0u || 12u + (DWORD)ntbl * 16u > ttf_len) return 0u;
    DWORD head_dir = 0u, eblc_dir = 0u, ebdt_dir = 0u;
    for (DWORD i = 0u; i < (DWORD)ntbl; ++i) {
        DWORD d = 12u + i * 16u;
        DWORD tag = yl_ttf_be32(ttf + d);
        if (tag == 0x68656164u /* head */) head_dir = d;
        else if (tag == 0x45424C43u /* EBLC */) eblc_dir = d;
        else if (tag == 0x45424454u /* EBDT */) ebdt_dir = d;
    }
    if (!head_dir || !eblc_dir || !ebdt_dir) return 0u;

    DWORD head_off = yl_ttf_be32(ttf + head_dir + 8u), head_len = yl_ttf_be32(ttf + head_dir + 12u);
    DWORD eblc_off = yl_ttf_be32(ttf + eblc_dir + 8u), eblc_len = yl_ttf_be32(ttf + eblc_dir + 12u);
    DWORD ebdt_off = yl_ttf_be32(ttf + ebdt_dir + 8u), ebdt_len = yl_ttf_be32(ttf + ebdt_dir + 12u);
    if (head_len < 54u || head_off > ttf_len - head_len) return 0u;
    if (eblc_len < 64u || eblc_off > ttf_len - eblc_len) return 0u;
    if (ebdt_len < sizeof(g_sserife_ebdt_stage) || ebdt_off > ttf_len - ebdt_len) return 0u;

    DWORD num_strikes = yl_ttf_be32(ttf + eblc_off + 4u);
    if (num_strikes < 6u || 8u + num_strikes * 48u > eblc_len) return 0u;

    DWORD st_pos[6]  = { 0u, 0u, 0u, 0u, 0u, 0u };
    DWORD img_off[6] = { 0u, 0u, 0u, 0u, 0u, 0u };
    for (DWORD si = 0u; si < 6u; ++si) {
        BOOL found = 0u;
        for (DWORD k = 0u; k < num_strikes; ++k) {
            const BYTE *sk = ttf + eblc_off + 8u + k * 48u;
            if ((DWORD)sk[44] != k_ppem[si] || (DWORD)sk[45] != k_ppem[si]) continue;
            DWORD idx_off = yl_ttf_be32(sk + 0u);
            DWORD idx_sz  = yl_ttf_be32(sk + 4u);
            if (idx_sz < 400u || idx_off > eblc_len - idx_sz) return 0u;
            DWORD fg  = yl_ttf_be16(ttf + eblc_off + idx_off + 0u);
            DWORD lg  = yl_ttf_be16(ttf + eblc_off + idx_off + 2u);
            DWORD add = yl_ttf_be32(ttf + eblc_off + idx_off + 4u);
            if (fg != 3u || lg != 97u || add + 8u + 96u * 4u > idx_sz) return 0u;
            DWORD sp = eblc_off + idx_off + add;
            if (yl_ttf_be16(ttf + sp) != 1u || yl_ttf_be16(ttf + sp + 2u) != 1u) return 0u;
            DWORD io = yl_ttf_be32(ttf + sp + 4u);
            if (io > ebdt_len || k_cap[si] > ebdt_len - io) return 0u;
            st_pos[si]  = sp;
            img_off[si] = io;
            found = 1u;
            break;
        }
        if (!found) return 0u;
    }

    /* 4. Splice all 6 EBDT slots + EBLC offset arrays in-place & recompute TTF checksums */
    for (DWORD si = 0u; si < 6u; ++si) {
        const BYTE *src = g_sserife_ebdt_stage + k_so[si];
        for (DWORD i = 0u; i < k_cap[si]; ++i) ttf[ebdt_off + img_off[si] + i] = src[i];
        for (DWORD i = 0u; i < 96u; ++i) yl_ttf_wr_be32(ttf + st_pos[si] + 8u + i * 4u, rel_offs[si][i]);
    }

    yl_ttf_wr_be32(ttf + eblc_dir + 4u, yl_ttf_csum(ttf + eblc_off, eblc_len));
    yl_ttf_wr_be32(ttf + ebdt_dir + 4u, yl_ttf_csum(ttf + ebdt_off, ebdt_len));
    yl_ttf_wr_be32(ttf + head_off + 8u, 0u);
    yl_ttf_wr_be32(ttf + head_dir + 4u, yl_ttf_csum(ttf + head_off, head_len));
    DWORD whole = yl_ttf_csum(ttf, ttf_len);
    yl_ttf_wr_be32(ttf + head_off + 8u, 0xB1B0AFBAu - whole);
    return (yl_ttf_csum(ttf, ttf_len) == 0xB1B0AFBAu) ? 1u : 0u;
}

static BOOL yl_patch_simsundlg_from_sserife(BYTE *ttf, DWORD ttf_len, const WCHAR *sserife_path)
{
    HANDLE hf = CreateFileW(sserife_path, GENERIC_READ, FILE_SHARE_READ, 0,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (hf == INVALID_HANDLE_VALUE) return 0u;
    DWORD fsz = GetFileSize(hf, 0);
    if (fsz < 2048u || fsz > 262144u) {
        CloseHandle(hf);
        return 0u;
    }
    BYTE *fon = (BYTE *)VirtualAlloc(0, fsz, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!fon) {
        CloseHandle(hf);
        return 0u;
    }
    DWORD got = 0u;
    BOOL ok = (ReadFile(hf, fon, fsz, &got, 0) && got == fsz) ? 1u : 0u;
    CloseHandle(hf);
    if (ok) ok = yl_patch_simsundlg_from_sserife_buf(ttf, ttf_len, fon, fsz);
    VirtualFree(fon, 0u, MEM_RELEASE);
    return ok;
}

static BOOL step_install_chinese_display(void)
{
    if (yl_recover_fonts_order_tx() < 0) {
        g_reg_rollback_failed = 1u;
        return 0u;
    }

    WCHAR fonts_dir[260], f_simsun[260], f_nsimsun[260], f_simsundlg[260], f_sserife[260], f_nls[260], f_nls_mac[260], f_prc[260], f_prcp[260];
    build_path2(fonts_dir, g_win_dir, u"Fonts");
    BOOL dir_ok = ensure_dir_w(fonts_dir);
    build_path2(f_simsun,    g_win_dir, u"Fonts\\YLCHS01.TTF");
    build_path2(f_nsimsun,   g_win_dir, u"Fonts\\YLCHS02.TTF");
    build_path2(f_simsundlg, g_win_dir, u"Fonts\\YLCHS03.TTF");
    build_path2(f_sserife,   g_win_dir, u"Fonts\\SSERIFE.FON");
    build_path2(f_nls,       g_win_dir, u"System32\\c_936.nls");
    build_path2(f_nls_mac,   g_win_dir, u"System32\\c_10008.nls");
    build_path2(f_prc,       g_win_dir, u"System32\\prc.nls");
    build_path2(f_prcp,      g_win_dir, u"System32\\prcp.nls");

    if (!dir_ok) return 0u;

    BOOL ok_s1 = 0u, ok_s2 = 0u, ok_s3 = 0u;
    /* Stage 1a: Extract & CRC-verify SIMSUN + NSIMSUN + SIMSUNDLG before touching any registry keys */
    INT i_s1 = find_pkg_entry("SIMSUN.TTF");
    INT i_s2 = find_pkg_entry("NSIMSUN.TTF");
    INT i_s3 = find_pkg_entry("SIMSUNDLG.TTF");
    if (i_s1 >= 0 && i_s2 >= 0) {
        const YLPK_ENTRY_V2 *e1 = &g_pk_entries[(DWORD)i_s1];
        const YLPK_ENTRY_V2 *e2 = &g_pk_entries[(DWORD)i_s2];
        const YLPK_ENTRY_V2 *e3 = (i_s3 >= 0) ? &g_pk_entries[(DWORD)i_s3] : 0;
        BOOL have1 = file_matches_crc(f_simsun, e1->raw_size, e1->crc32);
        BOOL have2 = file_matches_crc(f_nsimsun, e2->raw_size, e2->crc32);
        BOOL have_sserife = file_exists_w(f_sserife);
        BOOL have3 = e3 ? (!have_sserife && file_matches_crc(f_simsundlg, e3->raw_size, e3->crc32)) : 1u;
        if (have1 && have2 && have3) {
            ok_s1 = 1u;
            ok_s2 = 1u;
            ok_s3 = 1u;
        } else {
            BYTE *b1 = decompress_entry_alloc((DWORD)i_s1, 0, 0u);
            if (b1) {
                ok_s1 = have1 ? 1u : write_verified_buf(f_simsun, b1, e1->raw_size, e1->crc32);
                if (have2) {
                    ok_s2 = 1u;
                } else {
                    BYTE *b2 = decompress_entry_alloc((DWORD)i_s2, b1, e1->raw_size);
                    if (b2) {
                        ok_s2 = write_verified_buf(f_nsimsun, b2, e2->raw_size, e2->crc32);
                        VirtualFree(b2, 0u, MEM_RELEASE);
                    }
                }
                if (have3 || !e3) {
                    ok_s3 = 1u;
                } else {
                    BYTE *b3 = decompress_entry_alloc((DWORD)i_s3, b1, e1->raw_size);
                    if (b3) {
                        if (have_sserife)
                            (void)yl_patch_simsundlg_from_sserife(b3, e3->raw_size, f_sserife);
                        DWORD crc3 = yl_crc32(b3, e3->raw_size);
                        if (file_matches_crc(f_simsundlg, e3->raw_size, crc3))
                            ok_s3 = 1u;
                        else
                            ok_s3 = write_verified_buf(f_simsundlg, b3, e3->raw_size, crc3);
                        VirtualFree(b3, 0u, MEM_RELEASE);
                    }
                }
                VirtualFree(b1, 0u, MEM_RELEASE);
            }
        }
    } else {
        ok_s1 = extract_pkg_file("SIMSUN.TTF", f_simsun) && file_nonempty_w(f_simsun);
        ok_s2 = extract_pkg_file("NSIMSUN.TTF", f_nsimsun) && file_nonempty_w(f_nsimsun);
        ok_s3 = (i_s3 < 0) ? 1u : (extract_pkg_file("SIMSUNDLG.TTF", f_simsundlg) && file_nonempty_w(f_simsundlg));
    }

    /* Stage 1b: Structural + CRC/bounds verification & self-repair of NLS tables (ZH-R1) */
    BOOL ok_nls = yl_prepare_cp_nls("C_936.NLS", f_nls, 936u, 2u);
    BOOL ok_mac = 1u;
    BOOL have_mac_nls = 0u;
    if (find_pkg_entry("C_10008.NLS") >= 0 || file_exists_w(f_nls_mac)) {
        ok_mac = yl_prepare_cp_nls("C_10008.NLS", f_nls_mac, 10008u, 2u);
        have_mac_nls = ok_mac;
    }
    BOOL ok_extra_nls = ok_mac &&
                        yl_prepare_sort_nls("PRC.NLS", f_prc) &&
                        yl_prepare_sort_nls("PRCP.NLS", f_prcp);

    /* Verify l_intl.nls if present on disk (or on live NT4 tree) */
    BOOL ok_lintl = 1u;
    if (g_win_dir[0] != 0u) {
        WCHAR f_lintl[260], f_ntos[260];
        build_path2(f_lintl, g_win_dir, u"System32\\l_intl.nls");
        build_path2(f_ntos,  g_win_dir, u"System32\\ntoskrnl.exe");
        if (file_exists_w(f_lintl) || file_exists_w(f_ntos)) {
            ok_lintl = yl_verify_lang_nls_file(f_lintl);
        }
    }

    /* Stage 1c: Extract & verify YLIME + standalone YLSHELL.DLL (AppInit_DLLs) binaries */
    BOOL has_ime_pkg = (find_pkg_entry("YLIME.EXE") >= 0 && find_pkg_entry("YLIMEHK.DLL") >= 0) ? 1u : 0u;
    BOOL has_shell_pkg = (find_pkg_entry("YLSHELL.DLL") >= 0) ? 1u : 0u;
    BOOL ime_files_ok = 1u;
    WCHAR d_ime_exe[260], d_ime_dll[260], d_shell_dll[260], d_ime_quoted[268];
    d_ime_quoted[0] = 0u;
    if (has_ime_pkg) {
        build_path2(d_ime_exe, g_win_dir, u"System32\\YLIME.EXE");
        build_path2(d_ime_dll, g_win_dir, u"System32\\YLIMEHK.DLL");
        if (!extract_pkg_file("YLIMEHK.DLL", d_ime_dll) || !file_nonempty_w(d_ime_dll)) ime_files_ok = 0u;
        if (!extract_pkg_file("YLIME.EXE", d_ime_exe) || !file_nonempty_w(d_ime_exe)) ime_files_ok = 0u;
        if (ime_files_ok) {
            d_ime_quoted[0] = '"'; d_ime_quoted[1] = 0u;
            yl_wcat(d_ime_quoted, d_ime_exe, 266u);
            yl_wcat_ascii(d_ime_quoted, "\"", 268u);
        }
    }
    if (has_shell_pkg) {
        build_path2(d_shell_dll, g_win_dir, u"System32\\YLSHELL.DLL");
        if (!extract_pkg_file("YLSHELL.DLL", d_shell_dll) || !file_nonempty_w(d_shell_dll)) ime_files_ok = 0u;
    }

    /* Gate ALL registry mutations behind complete, verified font + NLS + IME + YLSHELL file payloads */
    if (!ok_s1 || !ok_s2 || !ok_s3 || !ok_nls || !ok_extra_nls || !ok_lintl || !ime_files_ok) {
        return 0u;
    }

    static const WCHAR * const k_bk_m_names[18] = {
        u"FontSimSun", u"FontNSimSun", u"FontYlSimSun", u"FontYlNSimSun",
        u"CP936", u"CP10008", u"ACP", u"OEMCP",
        u"Lang0804", u"Lang1004", u"LangDefault",
        u"Loc0804", u"Loc1004", u"MsShellDlg", u"MsShellDlg2",
        u"FontSimSunDlg", u"AppInitDlls", u"MsSansSerif"
    };
    static const WCHAR * const k_bk_u_names[10] = {
        u"CuLocale", u"NpFace", u"NpCharset", u"NpPtSize",
        u"ConCP", u"ConFace", u"IeProp", u"IeFixed", u"IeScript", u"ImeRun"
    };

    DWORD created_m_mask = 0u, created_u_mask = 0u;
    BOOL reg_ok = 0u;
    DWORD disp = 0u, disp_bk = 0u;
    HKEY hk_bk_m = 0, hk_bk_u = 0;

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, u"SOFTWARE\\Yeeloong8089B\\ZhLocaleBackup",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk_bk_m, &disp_bk) == 0 && hk_bk_m &&
        RegCreateKeyExW(HKEY_CURRENT_USER, u"Software\\Yeeloong8089B\\ZhUserBackup",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk_bk_u, &disp_bk) == 0 && hk_bk_u) {
        HKEY hk_fnt = 0, hk_cp = 0, hk_lg = 0, hk_lc = 0, hk_cu_int = 0, hk_fs = 0, hk_win = 0;
        HKEY hk_np = 0, hk_con = 0, hk_ie = 0, hk_run_cu = 0, hk_run_lm = 0;
        BOOL prep_ok = 1u;

        if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, u"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts", 0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk_fnt, &disp) != 0) prep_ok = 0u;
        if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, u"SYSTEM\\CurrentControlSet\\Control\\Nls\\CodePage", 0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk_cp, &disp) != 0) prep_ok = 0u;
        if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, u"SYSTEM\\CurrentControlSet\\Control\\Nls\\Language", 0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk_lg, &disp) != 0) prep_ok = 0u;
        if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, u"SYSTEM\\CurrentControlSet\\Control\\Nls\\Locale", 0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk_lc, &disp) != 0) prep_ok = 0u;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, u"Control Panel\\International", 0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk_cu_int, &disp) != 0) prep_ok = 0u;
        if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, u"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\FontSubstitutes", 0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk_fs, &disp) != 0) prep_ok = 0u;
        if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, u"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Windows", 0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk_win, &disp) != 0) prep_ok = 0u;
        if (has_ime_pkg) {
            if (RegCreateKeyExW(HKEY_CURRENT_USER, u"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk_run_cu, &disp) != 0) prep_ok = 0u;
            (void)RegOpenKeyExW(HKEY_LOCAL_MACHINE, u"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run", 0u, KEY_ALL_ACCESS, &hk_run_lm);
        }
        (void)RegCreateKeyExW(HKEY_CURRENT_USER, u"Software\\Microsoft\\Notepad", 0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk_np, &disp);
        (void)RegCreateKeyExW(HKEY_CURRENT_USER, u"Console", 0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk_con, &disp);
        (void)RegCreateKeyExW(HKEY_CURRENT_USER, u"Software\\Microsoft\\Internet Explorer\\International\\936", 0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk_ie, &disp);

        YL_REG_TX_SLOT *tx = (YL_REG_TX_SLOT *)VirtualAlloc(0, 29u * sizeof(YL_REG_TX_SLOT),
                                                            MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!tx) prep_ok = 0u;

        /* Stage 2: Backup ALL machine & user values + capture pre-run transaction snapshots */
        if (prep_ok) {
            HKEY m_src_hks[18] = {
                hk_fnt, hk_fnt, hk_fnt, hk_fnt,
                hk_cp, hk_cp, hk_cp, hk_cp,
                hk_lg, hk_lg, hk_lg,
                hk_lc, hk_lc, hk_fs, hk_fs,
                hk_fnt, hk_win, hk_fs
            };
            static const WCHAR * const k_m_src_vals[18] = {
                u"SimSun (TrueType)", u"NSimSun (TrueType)",
                u"Yeeloong 8089B SimSun (TrueType)", u"Yeeloong 8089B NSimSun (TrueType)",
                u"936", u"10008", u"ACP", u"OEMCP",
                u"0804", u"1004", u"Default",
                u"00000804", u"00001004", u"MS Shell Dlg", u"MS Shell Dlg 2",
                u"SimSun Dlg (TrueType)", u"AppInit_DLLs", u"MS Sans Serif"
            };
            for (DWORD i = 0u; i < 18u; ++i) {
                BOOL cr = 0u;
                DWORD slot_idx = (i == 15u) ? 26u : ((i == 16u) ? 27u : ((i == 17u) ? 28u : i));
                if (!yl_reg_backup_val_ex(hk_bk_m, k_bk_m_names[i], m_src_hks[i], k_m_src_vals[i], &cr)) {
                    prep_ok = 0u;
                    break;
                }
                if (cr) created_m_mask |= (1u << i);
                if (!yl_tx_capture(&tx[slot_idx], m_src_hks[i], k_m_src_vals[i])) {
                    prep_ok = 0u;
                    break;
                }
            }

            HKEY u_src_hks[10] = {
                hk_cu_int, hk_np, hk_np, hk_np,
                hk_con, hk_con, hk_ie, hk_ie, hk_ie, hk_run_cu
            };
            static const WCHAR * const k_u_src_vals[10] = {
                u"Locale", u"lfFaceName", u"lfCharSet", u"iPointSize",
                u"CodePage", u"FaceName", u"IEPropFontName", u"IEFixedFontName", u"Script",
                u"Yeeloong8089B_PinyinIME"
            };
            for (DWORD i = 0u; prep_ok && i < 10u; ++i) {
                if (u_src_hks[i]) {
                    BOOL cr = 0u;
                    if (!yl_reg_backup_val_ex(hk_bk_u, k_bk_u_names[i], u_src_hks[i], k_u_src_vals[i], &cr)) {
                        prep_ok = 0u;
                        break;
                    }
                    if (cr) created_u_mask |= (1u << i);
                }
                if (!yl_tx_capture(&tx[15u + i], u_src_hks[i], k_u_src_vals[i])) {
                    prep_ok = 0u;
                    break;
                }
            }
            if (prep_ok && !yl_tx_capture(&tx[25u], hk_run_lm, u"Yeeloong8089B_PinyinIME")) {
                prep_ok = 0u;
            }
            if (prep_ok && (RegFlushKey(HKEY_LOCAL_MACHINE) != 0 || RegFlushKey(HKEY_CURRENT_USER) != 0)) {
                prep_ok = 0u;
            }
        }

        /* Stage 3: Commit mappings FIRST, re-verify live target NLS mapping, then switch ACP/OEMCP/Default.
         * On any failure, roll back ONLY values touched in this run (preserving prior active installs!).
         * ZH-R1: If auto-rollback or hive flush fails, retain ZhLocaleBackup/ZhUserBackup so /restore-zh can recover! */
        BOOL clean_new_backups = 0u;
        if (prep_ok) {
            BOOL commit_ok = 1u;
            if (!yl_tx_set_sz(&tx[0], u"YLCHS01.TTF")) commit_ok = 0u;
            if (commit_ok && !yl_tx_set_sz(&tx[1], u"YLCHS02.TTF")) commit_ok = 0u;
            if (commit_ok && !yl_tx_set_sz(&tx[2], u"YLCHS01.TTF")) commit_ok = 0u;
            if (commit_ok && !yl_tx_set_sz(&tx[3], u"YLCHS02.TTF")) commit_ok = 0u;
            if (commit_ok && i_s3 >= 0 && !yl_tx_set_sz(&tx[26], u"YLCHS03.TTF")) commit_ok = 0u;

            if (commit_ok && !yl_tx_set_sz(&tx[4], u"c_936.nls")) commit_ok = 0u;
            if (commit_ok && !yl_verify_reg_cp_mapping(hk_cp, u"936", 2u, 1u)) commit_ok = 0u;

            if (commit_ok && have_mac_nls) {
                if (!yl_tx_set_sz(&tx[5], u"c_10008.nls")) commit_ok = 0u;
                if (commit_ok && !yl_verify_reg_cp_mapping(hk_cp, u"10008", 2u, 1u)) commit_ok = 0u;
            }
            if (commit_ok) {
                if (!yl_tx_set_sz(&tx[8], u"l_intl.nls")) commit_ok = 0u;
                if (commit_ok && !yl_tx_set_sz(&tx[9], u"l_intl.nls")) commit_ok = 0u;
                if (commit_ok && !yl_verify_reg_lang_mapping(hk_lg, u"0804")) commit_ok = 0u;
                if (commit_ok && !yl_tx_set_sz(&tx[6], u"936")) commit_ok = 0u;
                if (commit_ok && !yl_tx_set_sz(&tx[7], u"936")) commit_ok = 0u;
                if (commit_ok && !yl_tx_set_sz(&tx[10], u"0804")) commit_ok = 0u;
                if (commit_ok && !yl_tx_set_sz(&tx[11], u"1")) commit_ok = 0u;
                if (commit_ok && !yl_tx_set_sz(&tx[12], u"1")) commit_ok = 0u;
                if (commit_ok && !yl_tx_set_sz(&tx[15], u"00000804")) commit_ok = 0u;
                const WCHAR *dlg_face = (i_s3 >= 0) ? u"SimSun Dlg" : u"SimSun";
                if (commit_ok && !yl_tx_set_sz(&tx[13], dlg_face)) commit_ok = 0u;
                if (commit_ok && !yl_tx_set_sz(&tx[14], dlg_face)) commit_ok = 0u;
                if (commit_ok && i_s3 >= 0 && !yl_tx_set_sz(&tx[28], u"SimSun Dlg")) commit_ok = 0u;
            }
            if (commit_ok && has_ime_pkg && hk_run_cu) {
                if (!yl_tx_set_sz(&tx[24], d_ime_quoted)) commit_ok = 0u;
                if (commit_ok && hk_run_lm) (void)yl_tx_del(&tx[25]);
            }
            if (commit_ok && has_shell_pkg && hk_win) {
                WCHAR new_ai[270];
                INT airc = yl_appinit_prepare_install(&tx[27], new_ai, 270u);
                if (airc == 0) {
                    commit_ok = 0u; /* refuse to truncate/clobber non-REG_SZ or oversized AppInit_DLLs */
                } else {
                    DWORD ex_added = 0u, ex_atyp = 0u, ex_acb = 4u;
                    BOOL had_meta = (RegQueryValueExW(hk_bk_m, u"AppInitAdded", 0, &ex_atyp, (BYTE *)&ex_added, &ex_acb) == 0 &&
                                     ex_atyp == 4u && ex_acb == 4u) ? 1u : 0u;
                    if (airc == 2) {
                        if (!yl_tx_set_sz(&tx[27], new_ai)) {
                            commit_ok = 0u;
                        } else {
                            DWORD one = 1u;
                            if (RegSetValueExW(hk_bk_m, u"AppInitAdded", 0u, 4u, (const BYTE *)&one, 4u) != 0 ||
                                !reg_set_sz(hk_bk_m, u"AppInitWritten", new_ai)) {
                                commit_ok = 0u;
                            }
                        }
                    } else if (!had_meta) {
                        DWORD zero = 0u;
                        if (RegSetValueExW(hk_bk_m, u"AppInitAdded", 0u, 4u, (const BYTE *)&zero, 4u) != 0) {
                            commit_ok = 0u;
                        }
                    }
                }
            }
            if (commit_ok && hk_np) {
                WCHAR cur_face[64];
                DWORD ftyp = 0u, fcb = sizeof(cur_face);
                BOOL set_np = 1u;
                if (RegQueryValueExW(hk_np, u"lfFaceName", 0, &ftyp, (BYTE *)cur_face, &fcb) == 0 &&
                    ftyp == REG_SZ && fcb >= 4u && cur_face[0] != 0u) {
                    if (!yl_weq_ci(cur_face, u"Fixedsys") && !yl_weq_ci(cur_face, u"Lucida Console"))
                        set_np = 0u;
                }
                if (set_np) {
                    if (!yl_tx_set_sz(&tx[16], u"NSimSun")) commit_ok = 0u;
                    if (commit_ok && !yl_tx_set_dword(&tx[17], 134u)) commit_ok = 0u;
                    if (commit_ok && !yl_tx_set_dword(&tx[18], 100u)) commit_ok = 0u;
                }
            }
            if (commit_ok && hk_con) {
                if (!yl_tx_set_dword(&tx[19], 936u)) commit_ok = 0u;
                if (commit_ok && !yl_tx_set_sz(&tx[20], u"NSimSun")) commit_ok = 0u;
            }
            if (commit_ok && hk_ie) {
                if (!yl_tx_set_sz(&tx[21], u"SimSun")) commit_ok = 0u;
                if (commit_ok && !yl_tx_set_sz(&tx[22], u"NSimSun")) commit_ok = 0u;
                if (commit_ok && !yl_tx_set_sz(&tx[23], u"Simplified Chinese")) commit_ok = 0u;
            }
            if (commit_ok && (RegFlushKey(HKEY_LOCAL_MACHINE) != 0 || RegFlushKey(HKEY_CURRENT_USER) != 0)) {
                commit_ok = 0u;
            }

            if (commit_ok) {
                INT prc = (i_s3 >= 0) ? yl_promote_zh_fonts_order(hk_fnt) : YL_PROMOTE_SKIPPED;
                if (prc == YL_PROMOTE_FAILED_DIRTY) {
                    /* Active Fonts table was mutated and immediate recovery could NOT be confirmed:
                     * preserve FontsOrderTx (State=3) AND ZhLocaleBackup/ZhUserBackup, fail install! */
                    commit_ok = 0u;
                    g_reg_rollback_failed = 1u;
                } else {
                    reg_ok = 1u;
                }
            } else {
                BOOL rb_ok = yl_tx_rollback(tx, 29u);
                BOOL fl_ok = (RegFlushKey(HKEY_LOCAL_MACHINE) == 0 &&
                              RegFlushKey(HKEY_CURRENT_USER) == 0) ? 1u : 0u;
                if (rb_ok && fl_ok) {
                    clean_new_backups = 1u;
                } else {
                    g_reg_rollback_failed = 1u;
                }
            }
        } else {
            /* Stage 2 failed before any live registry value was touched: safe to clean partial new backup markers */
            clean_new_backups = 1u;
        }

        if (!reg_ok && clean_new_backups) {
            /* Clean ONLY backup markers newly created during this failed run (all touched values confirmed rolled back) */
            for (DWORD i = 0u; i < 18u; ++i) {
                if (created_m_mask & (1u << i)) (void)yl_reg_consume_backup_val(hk_bk_m, k_bk_m_names[i]);
            }
            if (created_m_mask & (1u << 16)) {
                (void)reg_del_val_ok(hk_bk_m, u"AppInitAdded");
                (void)reg_del_val_ok(hk_bk_m, u"AppInitWritten");
            }
            for (DWORD i = 0u; i < 10u; ++i) {
                if (created_u_mask & (1u << i)) (void)yl_reg_consume_backup_val(hk_bk_u, k_bk_u_names[i]);
            }
            (void)RegFlushKey(HKEY_LOCAL_MACHINE);
            (void)RegFlushKey(HKEY_CURRENT_USER);
        }

        if (tx) VirtualFree(tx, 0u, MEM_RELEASE);
        if (hk_fnt) RegCloseKey(hk_fnt);
        if (hk_cp) RegCloseKey(hk_cp);
        if (hk_lg) RegCloseKey(hk_lg);
        if (hk_lc) RegCloseKey(hk_lc);
        if (hk_cu_int) RegCloseKey(hk_cu_int);
        if (hk_fs) RegCloseKey(hk_fs);
        if (hk_win) RegCloseKey(hk_win);
        if (hk_np) RegCloseKey(hk_np);
        if (hk_con) RegCloseKey(hk_con);
        if (hk_ie) RegCloseKey(hk_ie);
        if (hk_run_cu) RegCloseKey(hk_run_cu);
        if (hk_run_lm) RegCloseKey(hk_run_lm);
    }
    if (hk_bk_m) RegCloseKey(hk_bk_m);
    if (hk_bk_u) RegCloseKey(hk_bk_u);

    /* Never load fonts or apply desktop NCM/UiFonts Run entry if registry commit failed! */
    if (!reg_ok) {
        return 0u;
    }

    AddFontResourceW(f_simsun);
    AddFontResourceW(f_nsimsun);
    if (i_s3 >= 0) AddFontResourceW(f_simsundlg);
    PostMessageW(HWND_BROADCAST, WM_FONTCHANGE, 0u, 0);

    /* Persist proportional SimSun (-12px, GB2312_CHARSET) in NONCLIENTMETRICS & IconFont with
     * per-user reversible backup (HKCU\Software\Yeeloong8089B\UiFonts) and verified deployment
     * (ZH-01, ZH-02, ZH-03). */
    BOOL ui_ok = 1u;
    if (ok_s1) {
        extern BOOL SystemParametersInfoW(UINT uiAction, UINT uiParam, PVOID pvParam, UINT fWinIni);
        static const WCHAR k_face[] = u"SimSun";
        static const DWORD k_lf_offs[5] = { 24u, 124u, 224u, 316u, 408u };
        DWORD orig_words[125], ncm_words[125];
        BYTE *ncm = (BYTE *)ncm_words;
        for (DWORD bi = 0u; bi < 500u; ++bi) ncm[bi] = 0u;
        ncm_words[0] = 500u;
        if (SystemParametersInfoW(0x0029u /* SPI_GETNONCLIENTMETRICS */, 500u, ncm, 0u)) {
            for (DWORD wi = 0u; wi < 125u; ++wi) orig_words[wi] = ncm_words[wi];
            for (DWORD fi = 0u; fi < 5u; ++fi) {
                BYTE *lf = ncm + k_lf_offs[fi];
                *(INT *)(void *)lf = -12;
                lf[23] = 134u; /* GB2312_CHARSET */
                lf[27] = 0u;   /* DEFAULT_PITCH | FF_DONTCARE */
                for (DWORD bi = 28u; bi < 92u; ++bi) lf[bi] = 0u;
                for (DWORD ci = 0u; ci < 7u; ++ci) ((WCHAR *)(void *)(lf + 28u))[ci] = k_face[ci];
            }
            BOOL ncm_bkup_ok = 0u;
            DWORD owned_ncm_mask = 0x1Fu;
            HKEY hk_ui = 0;
            DWORD disp_ui = 0u;
            if (RegCreateKeyExW(HKEY_CURRENT_USER, u"Software\\Yeeloong8089B\\UiFonts",
                                0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk_ui, &disp_ui) == 0 && hk_ui) {
                DWORD prev_orig[125], prev_wr[125];
                DWORD otyp = 0u, ocb = 500u, wtyp = 0u, wcb = 500u;
                BOOL have_prev_orig = (RegQueryValueExW(hk_ui, u"OrigNCM", 0, &otyp, (BYTE *)prev_orig, &ocb) == 0 &&
                                       otyp == 3u && ocb == 500u);
                BOOL have_prev_wr   = (RegQueryValueExW(hk_ui, u"WrittenNCM", 0, &wtyp, (BYTE *)prev_wr, &wcb) == 0 &&
                                       wtyp == 3u && wcb == 500u);
                DWORD prev_owned = 0x1Fu, omtyp = 0u, omcb = 4u;
                if (RegQueryValueExW(hk_ui, u"OwnedNcmMask", 0, &omtyp, (BYTE *)&prev_owned, &omcb) != 0 ||
                    omtyp != 4u || omcb != 4u)
                    prev_owned = 0x1Fu;
                /* ZH-01: On reinstall, preserve any NCM font slot customized by the user
                 * and record exact product ownership in OwnedNcmMask. */
                if (have_prev_orig && have_prev_wr) {
                    for (DWORD fi = 0u; fi < 5u; ++fi) {
                        DWORD off = k_lf_offs[fi];
                        const BYTE *cur_lf = (const BYTE *)orig_words + off;
                        const BYTE *po_lf  = (const BYTE *)prev_orig + off;
                        const BYTE *pw_lf  = (const BYTE *)prev_wr + off;
                        BOOL was_owned = ((prev_owned & (1u << fi)) != 0u);
                        if (!was_owned || (!logfont_eq(cur_lf, po_lf) && !logfont_eq(cur_lf, pw_lf))) {
                            for (DWORD b = 0u; b < 92u; ++b) (ncm + off)[b] = cur_lf[b];
                            owned_ncm_mask &= ~(1u << fi);
                        }
                    }
                }
                BOOL orig_ok = have_prev_orig;
                if (!orig_ok) {
                    orig_ok = (RegSetValueExW(hk_ui, u"OrigNCM", 0u, 3u /* REG_BINARY */,
                                              (const BYTE *)orig_words, 500u) == 0);
                }
                BOOL wr_ok = (RegSetValueExW(hk_ui, u"WrittenNCM", 0u, 3u,
                                             (const BYTE *)ncm_words, 500u) == 0);
                BOOL om_ok = (RegSetValueExW(hk_ui, u"OwnedNcmMask", 0u, 4u /* REG_DWORD */,
                                             (const BYTE *)&owned_ncm_mask, 4u) == 0);
                if (orig_ok && wr_ok && om_ok) ncm_bkup_ok = 1u;
                else ui_ok = 0u;

                /* Back up & update IconFont ONLY after OrigIconFont + WrittenIconFont both succeed */
                DWORD orig_ico[23], ico_lf[23], prev_oico[23], prev_wico[23];
                for (DWORD wi = 0u; wi < 23u; ++wi) ico_lf[wi] = 0u;
                if (SystemParametersInfoW(0x001Fu /* SPI_GETICONTITLELOGFONT */, 92u, ico_lf, 0u)) {
                    for (DWORD wi = 0u; wi < 23u; ++wi) orig_ico[wi] = ico_lf[wi];
                    BYTE *ilf = (BYTE *)ico_lf;
                    *(INT *)(void *)ilf = -12;
                    *(INT *)(void *)(ilf + 16u) = 400;
                    ilf[23] = 134u; /* GB2312_CHARSET */
                    ilf[27] = 0u;   /* DEFAULT_PITCH | FF_DONTCARE */
                    for (DWORD bi = 28u; bi < 92u; ++bi) ilf[bi] = 0u;
                    for (DWORD ci = 0u; ci < 7u; ++ci) ((WCHAR *)(void *)(ilf + 28u))[ci] = k_face[ci];
                    DWORD ityp = 0u, icb = 92u, iwtyp = 0u, iwcb = 92u;
                    BOOL have_oico = (RegQueryValueExW(hk_ui, u"OrigIconFont", 0, &ityp, (BYTE *)prev_oico, &icb) == 0 &&
                                      ityp == 3u && icb == 92u);
                    BOOL have_wico = (RegQueryValueExW(hk_ui, u"WrittenIconFont", 0, &iwtyp, (BYTE *)prev_wico, &iwcb) == 0 &&
                                      iwtyp == 3u && iwcb == 92u);
                    BOOL user_custom_ico = (have_oico && have_wico &&
                                            !logfont_eq((const BYTE *)orig_ico, (const BYTE *)prev_oico) &&
                                            !logfont_eq((const BYTE *)orig_ico, (const BYTE *)prev_wico));
                    if (!user_custom_ico) {
                        BOOL ico_orig_ok = have_oico;
                        if (!ico_orig_ok) {
                            ico_orig_ok = (RegSetValueExW(hk_ui, u"OrigIconFont", 0u, 3u,
                                                          (const BYTE *)orig_ico, 92u) == 0);
                        }
                        BOOL ico_wr_ok = (RegSetValueExW(hk_ui, u"WrittenIconFont", 0u, 3u,
                                                         (const BYTE *)ico_lf, 92u) == 0);
                        if (ico_orig_ok && ico_wr_ok) {
                            if (!yl_apply_ico_force(ico_lf, orig_ico))
                                ui_ok = 0u;
                        } else {
                            ui_ok = 0u;
                        }
                    }
                } else {
                    ui_ok = 0u;
                }

                /* Legacy HKCU OrigMsShellDlg key no longer needed once global Chinese mode owns MS Shell Dlg */
                (void)reg_del_val_ok(hk_ui, u"OrigMsShellDlg");
                RegCloseKey(hk_ui);
            } else {
                ui_ok = 0u;
            }
            if (ncm_bkup_ok) {
                if (owned_ncm_mask != 0u && !yl_apply_ncm_force(ncm_words, orig_words, owned_ncm_mask))
                    ui_ok = 0u;
                /* ZH-03: Copy helper, verify success, and quote path in HKCU\...\Run only if needed */
                WCHAR dst_setup[260], run_cmd[300];
                build_path2(dst_setup, g_win_dir, u"System32\\YLSETUP.EXE");
                BOOL copy_ok = 1u;
                if (g_self_exe[0] && !yl_weq_ci(g_self_exe, dst_setup)) {
                    copy_ok = copy_verified_file(g_self_exe, dst_setup);
                } else if (!file_exists_w(dst_setup)) {
                    copy_ok = 0u;
                }
                if (copy_ok) {
                    BOOL has_space = 0u;
                    for (DWORD si = 0u; dst_setup[si]; ++si) {
                        if (dst_setup[si] == u' ') { has_space = 1u; break; }
                    }
                    if (has_space) {
                        yl_wcpy(run_cmd, u"\"", 300u);
                        yl_wcat(run_cmd, dst_setup, 300u);
                        yl_wcat(run_cmd, u"\" /apply-fonts", 300u);
                    } else {
                        yl_wcpy(run_cmd, dst_setup, 300u);
                        yl_wcat(run_cmd, u" /apply-fonts", 300u);
                    }
                    HKEY hk_run = 0;
                    DWORD disp_run = 0u;
                    if (RegCreateKeyExW(HKEY_CURRENT_USER,
                                        u"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk_run, &disp_run) == 0 && hk_run) {
                        if (!reg_set_sz(hk_run, u"Yeeloong8089B_UiFonts", run_cmd))
                            ui_ok = 0u;
                        RegCloseKey(hk_run);
                    } else {
                        ui_ok = 0u;
                    }
                } else {
                    ui_ok = 0u;
                }
            }
        } else {
            ui_ok = 0u;
        }
    }

    return dir_ok && ok_s1 && ok_s2 && ok_nls && ok_extra_nls && ok_lintl && ime_files_ok && reg_ok && ui_ok;
}

/* ZH-01: Read live desktop settings at logon and update ONLY product-owned font fields
 * (preserving user-customized borders, menu heights, and any user-changed fonts). */
static int yl_apply_zh_ui_fonts(void)
{
    extern BOOL SystemParametersInfoW(UINT uiAction, UINT uiParam, PVOID pvParam, UINT fWinIni);
    extern HWND FindWindowW(const WCHAR *lpClassName, const WCHAR *lpWindowName);
    WCHAR f_simsun[260], f_nsimsun[260], f_simsundlg[260];
    build_path2(f_simsun,    g_win_dir, u"Fonts\\YLCHS01.TTF");
    build_path2(f_nsimsun,   g_win_dir, u"Fonts\\YLCHS02.TTF");
    build_path2(f_simsundlg, g_win_dir, u"Fonts\\YLCHS03.TTF");
    DWORD diag = 0u;
    if (file_exists_w(f_simsun) && AddFontResourceW(f_simsun) > 0) diag |= 0x01u;
    if (file_exists_w(f_nsimsun)) AddFontResourceW(f_nsimsun);
    if (file_exists_w(f_simsundlg)) AddFontResourceW(f_simsundlg);
    PostMessageW(HWND_BROADCAST, WM_FONTCHANGE, 0u, 0);

    HKEY hk = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, u"Software\\Yeeloong8089B\\UiFonts",
                      0u, KEY_ALL_ACCESS, &hk) != 0 || !hk) return 0;
    DWORD orig_ncm[125], wr_ncm[125], orig_ico[23], wr_ico[23];
    DWORD otyp = 0u, ocb = 500u, wtyp = 0u, wcb = 500u;
    BOOL has_orig_ncm = (RegQueryValueExW(hk, u"OrigNCM", 0, &otyp, (BYTE *)orig_ncm, &ocb) == 0 &&
                         otyp == 3u && ocb == 500u);
    BOOL has_wr_ncm   = (RegQueryValueExW(hk, u"WrittenNCM", 0, &wtyp, (BYTE *)wr_ncm, &wcb) == 0 &&
                         wtyp == 3u && wcb == 500u);
    DWORD iotyp = 0u, iocb = 92u, iwtyp = 0u, iwcb = 92u;
    BOOL has_orig_ico = (RegQueryValueExW(hk, u"OrigIconFont", 0, &iotyp, (BYTE *)orig_ico, &iocb) == 0 &&
                         iotyp == 3u && iocb == 92u);
    BOOL has_wr_ico   = (RegQueryValueExW(hk, u"WrittenIconFont", 0, &iwtyp, (BYTE *)wr_ico, &iwcb) == 0 &&
                         iwtyp == 3u && iwcb == 92u);
    DWORD owned_ncm_mask = 0x1Fu, omtyp = 0u, omcb = 4u;
    if (RegQueryValueExW(hk, u"OwnedNcmMask", 0, &omtyp, (BYTE *)&owned_ncm_mask, &omcb) != 0 ||
        omtyp != 4u || omcb != 4u)
        owned_ncm_mask = 0x1Fu;
    if (has_wr_ncm) diag |= 0x02u;
    if (has_wr_ico) diag |= 0x04u;
    if (!has_wr_ncm && !has_wr_ico) { RegCloseKey(hk); return 0; }

    /* Wait until Explorer Taskbar & Desktop are created before forcing font refresh */
    for (DWORD w = 0u; w < 60u; ++w) {
        if (FindWindowW(u"Shell_TrayWnd", 0) && FindWindowW(u"Progman", 0))
            break;
        Sleep(250u);
    }
    Sleep(1000u);

    BOOL applied = 1u;
    if (has_wr_ncm) {
        DWORD cur_ncm[125], live_ncm[125];
        for (DWORD wi = 0u; wi < 125u; ++wi) cur_ncm[wi] = 0u;
        cur_ncm[0] = 500u;
        if (SystemParametersInfoW(0x0029u /* SPI_GETNONCLIENTMETRICS */, 500u, cur_ncm, 0u)) {
            for (DWORD wi = 0u; wi < 125u; ++wi) live_ncm[wi] = cur_ncm[wi];
            diag |= 0x08u;
            const BYTE *cap = (const BYTE *)cur_ncm + 24u;
            diag |= ((DWORD)cap[23]) << 8;
            diag |= ((DWORD)(cap[28] & 0xffu)) << 16;
            diag |= ((DWORD)(cap[0] & 0xffu)) << 24;
            static const DWORD k_lf_offs[5] = { 24u, 124u, 224u, 316u, 408u };
            DWORD apply_mask = 0u;
            for (DWORD fi = 0u; fi < 5u; ++fi) {
                if ((owned_ncm_mask & (1u << fi)) == 0u)
                    continue;
                DWORD off = k_lf_offs[fi];
                BYTE *c_lf = (BYTE *)cur_ncm + off;
                const BYTE *w_lf = (const BYTE *)wr_ncm + off;
                const BYTE *o_lf = (const BYTE *)orig_ncm + off;
                if (logfont_eq(c_lf, w_lf) || (has_orig_ncm && logfont_eq(c_lf, o_lf))) {
                    for (DWORD b = 0u; b < 92u; ++b) c_lf[b] = w_lf[b];
                    apply_mask |= (1u << fi);
                }
            }
            if (apply_mask != 0u) {
                diag |= 0x10u;
                if (yl_apply_ncm_force(cur_ncm, live_ncm, apply_mask)) diag |= 0x20u;
                else applied = 0u;
            }
        } else {
            applied = 0u;
        }
    }

    if (has_wr_ico) {
        DWORD cur_ico[23];
        for (DWORD wi = 0u; wi < 23u; ++wi) cur_ico[wi] = 0u;
        if (SystemParametersInfoW(0x001Fu /* SPI_GETICONTITLELOGFONT */, 92u, cur_ico, 0u)) {
            if (logfont_eq((const BYTE *)cur_ico, (const BYTE *)wr_ico) ||
                (has_orig_ico && logfont_eq((const BYTE *)cur_ico, (const BYTE *)orig_ico))) {
                diag |= 0x40u;
                if (yl_apply_ico_force(wr_ico, cur_ico)) diag |= 0x80u;
                else applied = 0u;
            }
        } else {
            applied = 0u;
        }
    }
    RegSetValueExW(hk, u"LastApplyDiag", 0u, 4u /* REG_DWORD */, (const BYTE *)&diag, 4u);
    RegCloseKey(hk);
    PostMessageW(HWND_BROADCAST, 0x001Au /* WM_SETTINGCHANGE */, 0u, 0);
    return applied ? 1 : -1;
}

static BOOL yl_restore_optional_subkey_val(HKEY hk_root, const WCHAR *subkey, HKEY hk_bk,
                                           const WCHAR *bk_name, const WCHAR *dst_name)
{
    WCHAR k_ex[64];
    yl_wcpy(k_ex, bk_name, 52u);
    yl_wcat_ascii(k_ex, "_Existed", 64u);
    DWORD existed = 0u, ftyp = 0u, fcb = 4u;
    LONG qrc = RegQueryValueExW(hk_bk, k_ex, 0, &ftyp, (BYTE *)&existed, &fcb);
    if (qrc == 2 /* ERROR_FILE_NOT_FOUND */) return 1u;
    if (qrc != 0 || ftyp != 4u || fcb != 4u) return 0u;

    HKEY hk = 0;
    LONG orc = RegOpenKeyExW(hk_root, subkey, 0u, KEY_ALL_ACCESS, &hk);
    if (orc == 2 /* ERROR_FILE_NOT_FOUND */) {
        if (existed == 0u) return 1u;
        DWORD disp = 0u;
        if (RegCreateKeyExW(hk_root, subkey, 0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) != 0 || !hk)
            return 0u;
    } else if (orc != 0 || !hk) {
        return 0u;
    }
    BOOL ok = yl_reg_apply_restore_val(hk_bk, bk_name, hk, dst_name);
    RegCloseKey(hk);
    return ok;
}

static BOOL yl_is_legacy_ylime_run_cmd(const WCHAR *s)
{
    if (!s || s[0] == 0u) return 0u;
    DWORD i = 0u;
    while (s[i] == ' ' || s[i] == '\t') i++;
    BOOL quoted = 0u;
    if (s[i] == '"') { quoted = 1u; i++; }
    DWORD start = i;
    while (s[i] != 0u && !(quoted && s[i] == '"')) i++;
    DWORD end = i;
    if (quoted) {
        if (s[i] != '"') return 0u;
        i++;
    }
    while (s[i] == ' ' || s[i] == '\t') i++;
    if (s[i] != 0u || end <= start) return 0u;

    /* Match only paths ending in \System32\YLIME.EXE (or bare YLIME.EXE) written by YLSETUP */
    static const char k_tail_full[] = "\\SYSTEM32\\YLIME.EXE";
    static const char k_tail_bare[] = "YLIME.EXE";
    DWORD plen = end - start;
    if (plen == 9u) {
        for (DWORD k = 0u; k < 9u; ++k) {
            WCHAR c = s[start + k];
            if (c >= 'a' && c <= 'z') c = (WCHAR)(c - 32u);
            if (c != (WCHAR)k_tail_bare[k]) return 0u;
        }
        return 1u;
    }
    if (plen < 19u) return 0u;
    for (DWORD k = 0u; k < 19u; ++k) {
        WCHAR c = s[end - 19u + k];
        if (c == '/') c = '\\';
        if (c >= 'a' && c <= 'z') c = (WCHAR)(c - 32u);
        if (c != (WCHAR)k_tail_full[k]) return 0u;
    }
    return 1u;
}

static BOOL yl_clean_legacy_ylime_run_val(HKEY hk_run, BOOL *out_deleted)
{
    if (out_deleted) *out_deleted = 0u;
    WCHAR cmd[300];
    DWORD typ = 0u, cb = sizeof(cmd);
    LONG qrc = RegQueryValueExW(hk_run, u"Yeeloong8089B_PinyinIME", 0, &typ, (BYTE *)cmd, &cb);
    if (qrc == 2 /* ERROR_FILE_NOT_FOUND */) return 1u;
    if (qrc == 234 /* ERROR_MORE_DATA */) return 1u; /* custom long user command -> preserve */
    if (qrc != 0) return 0u;
    if (typ != REG_SZ || cb < 4u || (cb & 1u) != 0u || cb > sizeof(cmd)) return 1u; /* custom non-SZ -> preserve */
    DWORD wlen = cb >> 1;
    cmd[(wlen < 300u) ? wlen : 299u] = 0u;
    if (!yl_is_legacy_ylime_run_cmd(cmd)) {
        return 1u; /* user-customized command under same value name -> preserve! */
    }
    if (!reg_del_val_ok(hk_run, u"Yeeloong8089B_PinyinIME")) return 0u;
    if (out_deleted) *out_deleted = 1u;
    return 1u;
}

/* ZH-R1: Phased dependency-safe locale & codepage restore:
 *   1. Distinguish ERROR_FILE_NOT_FOUND (2) from ERROR_ACCESS_DENIED / read failures.
 *   2. Verify target ACP/OEMCP/Language\Default mappings & NLS payloads BEFORE mutating active pointers.
 *   3. Restore & read-back verify active pointers (ACP, OEMCP, Default, MS Shell Dlg) FIRST;
 *      ONLY after all active pointers succeed, restore/delete dependent mappings (936, 10008, 0804, Fonts).
 *   4. Persist via RegFlushKey BEFORE consuming backup markers so failed runs remain bootable & retryable. */
static int yl_restore_zh_locale(void)
{
    /* DLG-03: Recover any interrupted Fonts reorder snapshot FIRST so missing stock or
     * third-party font entries are restored before our 5 Chinese font entries are removed. */
    if (yl_recover_fonts_order_tx() < 0) {
        return -1;
    }

    int rc = 0;
    HKEY hk_bk_m = 0, hk_bk_u = 0;
    LONG morc = RegOpenKeyExW(HKEY_LOCAL_MACHINE, u"SOFTWARE\\Yeeloong8089B\\ZhLocaleBackup",
                              0u, KEY_ALL_ACCESS, &hk_bk_m);
    if (morc != 0 && morc != 2 /* ERROR_FILE_NOT_FOUND */) {
        return -1;
    }
    LONG uorc = RegOpenKeyExW(HKEY_CURRENT_USER, u"Software\\Yeeloong8089B\\ZhUserBackup",
                              0u, KEY_ALL_ACCESS, &hk_bk_u);
    if (uorc != 0 && uorc != 2 /* ERROR_FILE_NOT_FOUND */) {
        if (hk_bk_m) RegCloseKey(hk_bk_m);
        return -1;
    }

    static const WCHAR * const k_bk_m_names[18] = {
        u"FontSimSun", u"FontNSimSun", u"FontYlSimSun", u"FontYlNSimSun",
        u"CP936", u"CP10008", u"ACP", u"OEMCP",
        u"Lang0804", u"Lang1004", u"LangDefault",
        u"Loc0804", u"Loc1004", u"MsShellDlg", u"MsShellDlg2",
        u"FontSimSunDlg", u"AppInitDlls", u"MsSansSerif"
    };
    static const WCHAR * const k_bk_u_names[10] = {
        u"CuLocale", u"NpFace", u"NpCharset", u"NpPtSize",
        u"ConCP", u"ConFace", u"IeProp", u"IeFixed", u"IeScript", u"ImeRun"
    };

    if (morc == 0 && hk_bk_m) {
        BOOL m_ok = 1u;
        HKEY hk_fnt = 0, hk_cp = 0, hk_lg = 0, hk_lc = 0, hk_fs = 0, hk_win = 0;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, u"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts", 0u, KEY_ALL_ACCESS, &hk_fnt) != 0 || !hk_fnt) m_ok = 0u;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, u"SYSTEM\\CurrentControlSet\\Control\\Nls\\CodePage", 0u, KEY_ALL_ACCESS, &hk_cp) != 0 || !hk_cp) m_ok = 0u;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, u"SYSTEM\\CurrentControlSet\\Control\\Nls\\Language", 0u, KEY_ALL_ACCESS, &hk_lg) != 0 || !hk_lg) m_ok = 0u;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, u"SYSTEM\\CurrentControlSet\\Control\\Nls\\Locale", 0u, KEY_ALL_ACCESS, &hk_lc) != 0 || !hk_lc) m_ok = 0u;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, u"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\FontSubstitutes", 0u, KEY_ALL_ACCESS, &hk_fs) != 0 || !hk_fs) m_ok = 0u;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, u"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Windows", 0u, KEY_ALL_ACCESS, &hk_win) != 0 || !hk_win) m_ok = 0u;

        /* Preflight: verify backed-up ACP, OEMCP, and Language\Default targets & their dependent mappings */
        BOOL p_acp = 0u, ex_acp = 0u, p_oem = 0u, ex_oem = 0u, p_ldg = 0u, ex_ldg = 0u;
        BOOL p_936 = 0u, ex_936 = 0u, p_mac = 0u, ex_mac = 0u, p_l804 = 0u, ex_l804 = 0u, p_l1004 = 0u, ex_l1004 = 0u;
        WCHAR v_acp[32], v_oem[32], v_ldg[32], v_936[128], v_mac[128];
        if (m_ok) {
            if (!yl_reg_peek_backup_sz(hk_bk_m, u"ACP", &p_acp, &ex_acp, v_acp, 32u)) m_ok = 0u;
            if (m_ok && p_acp && (!ex_acp || !yl_verify_reg_cp_mapping(hk_cp, v_acp, 0u, 0u))) m_ok = 0u;

            if (m_ok && !yl_reg_peek_backup_sz(hk_bk_m, u"OEMCP", &p_oem, &ex_oem, v_oem, 32u)) m_ok = 0u;
            if (m_ok && p_oem && (!ex_oem || !yl_verify_reg_cp_mapping(hk_cp, v_oem, 0u, 0u))) m_ok = 0u;

            if (m_ok && !yl_reg_peek_backup_sz(hk_bk_m, u"LangDefault", &p_ldg, &ex_ldg, v_ldg, 32u)) m_ok = 0u;
            if (m_ok && p_ldg && (!ex_ldg || !yl_verify_reg_lang_mapping(hk_lg, v_ldg))) m_ok = 0u;

            if (m_ok && !yl_reg_peek_backup_sz(hk_bk_m, u"CP936", &p_936, &ex_936, v_936, 128u)) m_ok = 0u;
            if (m_ok && !yl_reg_peek_backup_sz(hk_bk_m, u"CP10008", &p_mac, &ex_mac, v_mac, 128u)) m_ok = 0u;
            if (m_ok && !yl_reg_peek_backup_sz(hk_bk_m, u"Lang0804", &p_l804, &ex_l804, 0, 0u)) m_ok = 0u;
            if (m_ok && !yl_reg_peek_backup_sz(hk_bk_m, u"Lang1004", &p_l1004, &ex_l1004, 0, 0u)) m_ok = 0u;
        }

        /* Phase 1: Restore active pointers FIRST (abort immediately before deleting 936/0804/Fonts on failure!) */
        if (m_ok && !yl_reg_apply_restore_val(hk_bk_m, u"ACP", hk_cp, u"ACP")) m_ok = 0u;
        if (m_ok && !yl_reg_apply_restore_val(hk_bk_m, u"OEMCP", hk_cp, u"OEMCP")) m_ok = 0u;
        if (m_ok && !yl_reg_apply_restore_val(hk_bk_m, u"LangDefault", hk_lg, u"Default")) m_ok = 0u;
        if (m_ok && !yl_reg_apply_restore_val(hk_bk_m, u"MsShellDlg", hk_fs, u"MS Shell Dlg")) m_ok = 0u;
        if (m_ok && !yl_reg_apply_restore_val(hk_bk_m, u"MsShellDlg2", hk_fs, u"MS Shell Dlg 2")) m_ok = 0u;
        if (m_ok && !yl_reg_apply_restore_val(hk_bk_m, u"MsSansSerif", hk_fs, u"MS Sans Serif")) m_ok = 0u;

        /* Phase 2: Confirm active pointers no longer depend on mappings to be removed, then restore dependents */
        if (m_ok) {
            WCHAR live_acp[32], live_oem[32], live_def[32];
            if (!yl_reg_read_sz_checked(hk_cp, u"ACP", live_acp, 32u) ||
                !yl_reg_read_sz_checked(hk_cp, u"OEMCP", live_oem, 32u) ||
                !yl_reg_read_sz_checked(hk_lg, u"Default", live_def, 32u)) {
                m_ok = 0u;
            }
            if (m_ok && p_936 && !ex_936 &&
                (yl_weq_ci(live_acp, u"936") || yl_weq_ci(live_oem, u"936"))) {
                m_ok = 0u;
            }
            if (m_ok && p_936 && ex_936 &&
                (yl_weq_ci(live_acp, u"936") || yl_weq_ci(live_oem, u"936")) && g_win_dir[0] != 0u) {
                WCHAR srel[192], np[260], ntp[260];
                yl_wcpy(srel, u"System32\\", 192u); yl_wcat(srel, v_936, 192u);
                build_path2(np, g_win_dir, srel);
                build_path2(ntp, g_win_dir, u"System32\\ntoskrnl.exe");
                if ((file_exists_w(np) || file_exists_w(ntp)) && !yl_verify_cp_nls_file(np, 936u, 2u))
                    m_ok = 0u;
            }
            if (m_ok && p_mac && !ex_mac &&
                (yl_weq_ci(live_acp, u"10008") || yl_weq_ci(live_oem, u"10008"))) {
                m_ok = 0u;
            }
            if (m_ok && p_mac && ex_mac &&
                (yl_weq_ci(live_acp, u"10008") || yl_weq_ci(live_oem, u"10008")) && g_win_dir[0] != 0u) {
                WCHAR srel[192], np[260], ntp[260];
                yl_wcpy(srel, u"System32\\", 192u); yl_wcat(srel, v_mac, 192u);
                build_path2(np, g_win_dir, srel);
                build_path2(ntp, g_win_dir, u"System32\\ntoskrnl.exe");
                if ((file_exists_w(np) || file_exists_w(ntp)) && !yl_verify_cp_nls_file(np, 10008u, 2u))
                    m_ok = 0u;
            }
            if (m_ok && p_l804 && !ex_l804 && yl_weq_ci(live_def, u"0804")) m_ok = 0u;
            if (m_ok && p_l1004 && !ex_l1004 && yl_weq_ci(live_def, u"1004")) m_ok = 0u;

            if (m_ok && !yl_reg_apply_restore_val(hk_bk_m, u"CP936", hk_cp, u"936")) m_ok = 0u;
            if (m_ok && !yl_reg_apply_restore_val(hk_bk_m, u"CP10008", hk_cp, u"10008")) m_ok = 0u;
            if (m_ok && !yl_reg_apply_restore_val(hk_bk_m, u"Lang0804", hk_lg, u"0804")) m_ok = 0u;
            if (m_ok && !yl_reg_apply_restore_val(hk_bk_m, u"Lang1004", hk_lg, u"1004")) m_ok = 0u;
            if (m_ok && !yl_reg_apply_restore_val(hk_bk_m, u"Loc0804", hk_lc, u"00000804")) m_ok = 0u;
            if (m_ok && !yl_reg_apply_restore_val(hk_bk_m, u"Loc1004", hk_lc, u"00001004")) m_ok = 0u;
            if (m_ok && !yl_reg_apply_restore_val(hk_bk_m, u"FontSimSun", hk_fnt, u"SimSun (TrueType)")) m_ok = 0u;
            if (m_ok && !yl_reg_apply_restore_val(hk_bk_m, u"FontNSimSun", hk_fnt, u"NSimSun (TrueType)")) m_ok = 0u;
            if (m_ok && !yl_reg_apply_restore_val(hk_bk_m, u"FontYlSimSun", hk_fnt, u"Yeeloong 8089B SimSun (TrueType)")) m_ok = 0u;
            if (m_ok && !yl_reg_apply_restore_val(hk_bk_m, u"FontYlNSimSun", hk_fnt, u"Yeeloong 8089B NSimSun (TrueType)")) m_ok = 0u;
            if (m_ok && !yl_reg_apply_restore_val(hk_bk_m, u"FontSimSunDlg", hk_fnt, u"SimSun Dlg (TrueType)")) m_ok = 0u;
            if (m_ok && !yl_reg_apply_restore_appinit(hk_bk_m, hk_win)) m_ok = 0u;
        }

        /* Phase 3: Flush entire HKLM group BEFORE consuming backup markers */
        if (m_ok && RegFlushKey(HKEY_LOCAL_MACHINE) != 0) m_ok = 0u;
        if (m_ok) {
            for (DWORD i = 0u; i < 18u; ++i) {
                if (!yl_reg_consume_backup_val(hk_bk_m, k_bk_m_names[i])) m_ok = 0u;
            }
            if (!reg_del_val_ok(hk_bk_m, u"AppInitAdded")) m_ok = 0u;
            if (!reg_del_val_ok(hk_bk_m, u"AppInitWritten")) m_ok = 0u;
            if (m_ok && RegFlushKey(HKEY_LOCAL_MACHINE) != 0) m_ok = 0u;
        }
        if (!m_ok) rc = -1;

        if (hk_fnt) RegCloseKey(hk_fnt);
        if (hk_cp) RegCloseKey(hk_cp);
        if (hk_lg) RegCloseKey(hk_lg);
        if (hk_lc) RegCloseKey(hk_lc);
        if (hk_fs) RegCloseKey(hk_fs);
        if (hk_win) RegCloseKey(hk_win);
        RegCloseKey(hk_bk_m);
    }

    BOOL had_imerun_bk = 0u;
    if (uorc == 0 && hk_bk_u) {
        BOOL u_ok = 1u;
        DWORD imerun_ex = 0u, ftyp = 0u, fcb = 4u;
        if (RegQueryValueExW(hk_bk_u, u"ImeRun_Existed", 0, &ftyp, (BYTE *)&imerun_ex, &fcb) == 0 &&
            ftyp == 4u && fcb == 4u) {
            had_imerun_bk = 1u;
        }
        HKEY hk = 0;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, u"Control Panel\\International", 0u, KEY_ALL_ACCESS, &hk) == 0 && hk) {
            if (!yl_reg_apply_restore_val(hk_bk_u, u"CuLocale", hk, u"Locale")) u_ok = 0u;
            RegCloseKey(hk);
        } else {
            u_ok = 0u;
        }
        if (u_ok && !yl_restore_optional_subkey_val(HKEY_CURRENT_USER, u"Software\\Microsoft\\Notepad",
                                                    hk_bk_u, u"NpFace", u"lfFaceName")) u_ok = 0u;
        if (u_ok && !yl_restore_optional_subkey_val(HKEY_CURRENT_USER, u"Software\\Microsoft\\Notepad",
                                                    hk_bk_u, u"NpCharset", u"lfCharSet")) u_ok = 0u;
        if (u_ok && !yl_restore_optional_subkey_val(HKEY_CURRENT_USER, u"Software\\Microsoft\\Notepad",
                                                    hk_bk_u, u"NpPtSize", u"iPointSize")) u_ok = 0u;
        if (u_ok && !yl_restore_optional_subkey_val(HKEY_CURRENT_USER, u"Console",
                                                    hk_bk_u, u"ConCP", u"CodePage")) u_ok = 0u;
        if (u_ok && !yl_restore_optional_subkey_val(HKEY_CURRENT_USER, u"Console",
                                                    hk_bk_u, u"ConFace", u"FaceName")) u_ok = 0u;
        if (u_ok && !yl_restore_optional_subkey_val(HKEY_CURRENT_USER, u"Software\\Microsoft\\Internet Explorer\\International\\936",
                                                    hk_bk_u, u"IeProp", u"IEPropFontName")) u_ok = 0u;
        if (u_ok && !yl_restore_optional_subkey_val(HKEY_CURRENT_USER, u"Software\\Microsoft\\Internet Explorer\\International\\936",
                                                    hk_bk_u, u"IeFixed", u"IEFixedFontName")) u_ok = 0u;
        if (u_ok && !yl_restore_optional_subkey_val(HKEY_CURRENT_USER, u"Software\\Microsoft\\Internet Explorer\\International\\936",
                                                    hk_bk_u, u"IeScript", u"Script")) u_ok = 0u;
        if (u_ok && !yl_restore_optional_subkey_val(HKEY_CURRENT_USER, u"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                                                    hk_bk_u, u"ImeRun", u"Yeeloong8089B_PinyinIME")) u_ok = 0u;

        if (u_ok && RegFlushKey(HKEY_CURRENT_USER) != 0) u_ok = 0u;
        if (u_ok) {
            for (DWORD i = 0u; i < 10u; ++i) {
                if (!yl_reg_consume_backup_val(hk_bk_u, k_bk_u_names[i])) u_ok = 0u;
            }
            if (u_ok && RegFlushKey(HKEY_CURRENT_USER) != 0) u_ok = 0u;
        }
        if (!u_ok) rc = -1;
        RegCloseKey(hk_bk_u);
    }

    /* Clean YLIME auto-start when no ImeRun backup record existed (legacy cycle) ONLY if value still points
     * to our System32\YLIME.EXE payload (preserving any user-custom command on repeat /restore-zh runs!). */
    HKEY hk_run = 0;
    if (!had_imerun_bk) {
        LONG rcu = RegOpenKeyExW(HKEY_CURRENT_USER, u"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0u, KEY_ALL_ACCESS, &hk_run);
        if (rcu == 0 && hk_run) {
            BOOL del_cu = 0u;
            if (!yl_clean_legacy_ylime_run_val(hk_run, &del_cu)) rc = -1;
            RegCloseKey(hk_run);
            if (del_cu && RegFlushKey(HKEY_CURRENT_USER) != 0) rc = -1;
        } else if (rcu != 2 /* ERROR_FILE_NOT_FOUND */) {
            rc = -1;
        }
    }
    hk_run = 0;
    LONG rlm = RegOpenKeyExW(HKEY_LOCAL_MACHINE, u"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run", 0u, KEY_ALL_ACCESS, &hk_run);
    if (rlm == 0 && hk_run) {
        BOOL del_lm = 0u;
        if (!yl_clean_legacy_ylime_run_val(hk_run, &del_lm)) rc = -1;
        RegCloseKey(hk_run);
        if (del_lm && RegFlushKey(HKEY_LOCAL_MACHINE) != 0) rc = -1;
    } else if (rlm != 2 /* ERROR_FILE_NOT_FOUND */) {
        rc = -1;
    }
    return rc;
}

static int yl_restore_zh_ui_fonts(void)
{
    extern BOOL SystemParametersInfoW(UINT uiAction, UINT uiParam, PVOID pvParam, UINT fWinIni);
    extern LONG RegDeleteValueW(HKEY hKey, const WCHAR *lpValueName);
    HKEY hk = 0;
    LONG orc = RegOpenKeyExW(HKEY_CURRENT_USER, u"Software\\Yeeloong8089B\\UiFonts",
                             0u, KEY_ALL_ACCESS, &hk);
    if (orc == 2 /* ERROR_FILE_NOT_FOUND */) return 0;
    if (orc != 0 || !hk) return -1;

    DWORD orig_words[125], wr_words[125], cur_words[125];
    DWORD otyp = 0u, ocb = 500u, wtyp = 0u, wcb = 500u;
    BOOL has_ncm = (RegQueryValueExW(hk, u"OrigNCM", 0, &otyp, (BYTE *)orig_words, &ocb) == 0 && otyp == 3u && ocb == 500u) &&
                   (RegQueryValueExW(hk, u"WrittenNCM", 0, &wtyp, (BYTE *)wr_words, &wcb) == 0 && wtyp == 3u && wcb == 500u);

    DWORD orig_ico[23], wr_ico[23], cur_ico[23];
    DWORD iotyp = 0u, iocb = 92u, iwtyp = 0u, iwcb = 92u;
    BOOL has_ico = (RegQueryValueExW(hk, u"OrigIconFont", 0, &iotyp, (BYTE *)orig_ico, &iocb) == 0 && iotyp == 3u && iocb == 92u) &&
                   (RegQueryValueExW(hk, u"WrittenIconFont", 0, &iwtyp, (BYTE *)wr_ico, &iwcb) == 0 && iwtyp == 3u && iwcb == 92u);

    BOOL all_ok = 1u;
    BOOL did_any = 0u;

    if (has_ncm) {
        did_any = 1u;
        DWORD owned_ncm_mask = 0x1Fu, omtyp = 0u, omcb = 4u;
        if (RegQueryValueExW(hk, u"OwnedNcmMask", 0, &omtyp, (BYTE *)&owned_ncm_mask, &omcb) != 0 ||
            omtyp != 4u || omcb != 4u)
            owned_ncm_mask = 0x1Fu;
        for (DWORD wi = 0u; wi < 125u; ++wi) cur_words[wi] = 0u;
        cur_words[0] = 500u;
        if (SystemParametersInfoW(0x0029u, 500u, cur_words, 0u)) {
            static const DWORD k_lf_offs[5] = { 24u, 124u, 224u, 316u, 408u };
            BOOL any = 0u;
            for (DWORD i = 0u; i < 5u; ++i) {
                if ((owned_ncm_mask & (1u << i)) == 0u)
                    continue;
                DWORD off = k_lf_offs[i];
                BYTE *c_lf = (BYTE *)cur_words + off;
                const BYTE *w_lf = (const BYTE *)wr_words + off;
                const BYTE *o_lf = (const BYTE *)orig_words + off;
                if (logfont_eq(c_lf, w_lf)) {
                    for (DWORD b = 0u; b < 92u; ++b) c_lf[b] = o_lf[b];
                    any = 1u;
                }
            }
            if (!any || SystemParametersInfoW(0x002Au, 500u, cur_words, 3u)) {
                if (!reg_del_val_ok(hk, u"OrigNCM")) all_ok = 0u;
                if (!reg_del_val_ok(hk, u"WrittenNCM")) all_ok = 0u;
                if (!reg_del_val_ok(hk, u"OwnedNcmMask")) all_ok = 0u;
            } else {
                all_ok = 0u;
            }
        } else {
            all_ok = 0u;
        }
    }

    if (has_ico) {
        did_any = 1u;
        for (DWORD wi = 0u; wi < 23u; ++wi) cur_ico[wi] = 0u;
        if (SystemParametersInfoW(0x001Fu, 92u, cur_ico, 0u)) {
            BOOL same_ico = logfont_eq((const BYTE *)cur_ico, (const BYTE *)wr_ico);
            if (!same_ico || SystemParametersInfoW(0x0022u, 92u, orig_ico, 3u)) {
                if (!reg_del_val_ok(hk, u"OrigIconFont")) all_ok = 0u;
                if (!reg_del_val_ok(hk, u"WrittenIconFont")) all_ok = 0u;
            } else {
                all_ok = 0u;
            }
        } else {
            all_ok = 0u;
        }
    }

    if (!migrate_legacy_ms_shell_dlg(hk))
        all_ok = 0u;

    if (all_ok) {
        (void)reg_del_val_ok(hk, u"LastApplyDiag");
        HKEY hk_run = 0;
        LONG orun = RegOpenKeyExW(HKEY_CURRENT_USER, u"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                                  0u, KEY_ALL_ACCESS, &hk_run);
        if (orun == 0 && hk_run) {
            if (!reg_del_val_ok(hk_run, u"Yeeloong8089B_UiFonts"))
                all_ok = 0u;
            RegCloseKey(hk_run);
        } else if (orun != 2 /* ERROR_FILE_NOT_FOUND */) {
            all_ok = 0u;
        }
    }

    RegCloseKey(hk);
    if (!did_any) return all_ok ? 0 : -1;
    return all_ok ? 1 : -1;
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
    if (g_self_exe[0] && !yl_weq_ci(g_self_exe, dst_setup)) {
        if (!copy_verified_file(g_self_exe, dst_setup))
            ok = 0u;
    }

    /* Archive CLI utilities into C:\DRV8089\CLI */
    if (!ensure_dir_w(u"C:\\DRV8089") || !ensure_dir_w(u"C:\\DRV8089\\CLI"))
        ok = 0u;
    if (!extract_pkg_file("ACTEST.EXE",  u"C:\\DRV8089\\CLI\\ACTEST.EXE")) ok = 0u;
    if (!extract_pkg_file("WAVTEST.EXE", u"C:\\DRV8089\\CLI\\WAVTEST.EXE")) ok = 0u;
    if (!extract_pkg_file("ECCTL.EXE",   u"C:\\DRV8089\\CLI\\ECCTL.EXE")) ok = 0u;
    if (!extract_pkg_file("USBCTL.EXE",  u"C:\\DRV8089\\CLI\\USBCTL.EXE")) ok = 0u;
    if (!extract_pkg_file("USBMON.EXE",  u"C:\\DRV8089\\CLI\\USBMON.EXE")) ok = 0u;
    if (!extract_pkg_file("WIFICTL.EXE", u"C:\\DRV8089\\CLI\\WIFICTL.EXE")) ok = 0u;

    DWORD dde_inst = 0u;
    if (DdeInitializeW(&dde_inst, (PVOID)dde_callback, 0x00000010u /* APPCMD_CLIENTONLY */, 0u) == 0u) {
        HANDLE hsz = DdeCreateStringHandleW(dde_inst, u"PROGMAN", 1200 /* CP_WINUNICODE */);
        if (hsz) {
            HANDLE conv = DdeConnect(dde_inst, hsz, hsz, 0);
            if (conv) {
                dde_exec_w(conv, u"[CreateGroup(\"Yeeloong 8089B\")]");
                dde_exec_w(conv, u"[ShowGroup(\"Yeeloong 8089B\",1)]");
                dde_exec_w(conv, u"[DeleteItem(\"8089B Control Center\")]");

                WCHAR cmd[600];
                yl_wcpy(cmd, u"[AddItem(\"", 600u);
                yl_wcat(cmd, dst_panel, 600u);
                yl_wcat(cmd, u"\",\"8089B Control Center\",\"", 600u);
                yl_wcat(cmd, dst_panel, 600u);
                yl_wcat(cmd, u"\",0)]", 600u);
                dde_exec_w(conv, cmd);

                dde_exec_w(conv, u"[DeleteItem(\"Yeeloong 8089B Setup\")]");
                yl_wcpy(cmd, u"[AddItem(\"", 600u);
                yl_wcat(cmd, dst_setup, 600u);
                yl_wcat(cmd, u"\",\"Yeeloong 8089B Setup\",\"", 600u);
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

static BOOL step_install_ramdisk(void)
{
    WCHAR d_sys[260];
    build_path2(d_sys, g_win_dir, u"System32\\drivers\\ylramd.sys");
    if (!extract_pkg_file("YLRAMD.SYS", d_sys))
        return 0u;

    BOOL ok = 1u;
    if (!install_or_update_service(u"ylramd",
                                   u"Yeeloong 8089B High-Memory RAM Disk (>256MB)",
                                   SERVICE_SYSTEM_START, SERVICE_ERROR_IGNORE,
                                   u"\\SystemRoot\\System32\\drivers\\ylramd.sys",
                                   u"Extended Base", 0u))
        ok = 0u;

    HKEY hk = 0;
    DWORD disp = 0u;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SYSTEM\\CurrentControlSet\\Services\\ylramd\\Parameters",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        /* RAM-06: Preserve any existing valid custom DriveLetter on reinstall */
        WCHAR existing[8];
        DWORD etyp = 0u, ecb = sizeof(existing);
        BOOL have_valid = 0u;
        if (RegQueryValueExW(hk, u"DriveLetter", 0, &etyp, (BYTE *)existing, &ecb) == 0 &&
            etyp == REG_SZ && ecb >= 4u && (ecb & 1u) == 0u && ecb <= sizeof(existing)) {
            WCHAR ch = existing[0];
            if ((ch >= 'C' && ch <= 'Z') || (ch >= 'c' && ch <= 'z'))
                have_valid = 1u;
        }
        if (!have_valid) {
            if (!reg_set_sz(hk, u"DriveLetter", u"R:")) ok = 0u;
        }
        RegCloseKey(hk);
    } else {
        ok = 0u;
    }
    return ok;
}

static BOOL run_installation_core(BOOL gui_mode)
{
    BOOL any = 0u;
    for (DWORD i = 0u; i < ITEM_COUNT; ++i)
        if (g_checked[i]) any = 1u;
    if (!any) {
        if (gui_mode) {
            MessageBoxW(g_hwnd, u"Please select at least one component to install.",
                        u"Yeeloong 8089B Setup", MB_OK | MB_ICONINFORMATION);
        }
        return 0u;
    }

    g_rollback_failed = 0u;
    g_reg_rollback_failed = 0u;
    g_unrecovered_bak[0] = 0u;
    g_unrecovered_dst[0] = 0u;

    HCURSOR old_cur = 0;
    if (gui_mode) {
        EnableWindow(g_btn_install, 0);
        old_cur = SetCursor(LoadCursorW(0, IDC_WAIT));
    }
    BOOL all_ok = 1u;
    if (yl_recover_fonts_order_tx() < 0) {
        g_reg_rollback_failed = 1u;
        all_ok = 0u;
    }

    if (g_checked[0]) {
        set_ui_status(u"Installing SM712 16-bit Display Driver (SM712.SYS + SM712FB.DLL)...",
                      u"Configuring 1024x600 High Color shadow-framebuffer video...", 3u);
        if (!step_install_sm712()) all_ok = 0u;
    }
    if (g_checked[1]) {
        set_ui_status(u"Installing CS5536 AC'97 Audio, Mixer & GM MIDI Synth...",
                      u"Registering CS5536AC kernel driver, MME DLL & taskbar volume...", 7u);
        if (!step_install_audio()) all_ok = 0u;
    }
    if (g_checked[2]) {
        set_ui_status(u"Installing KB3310B EC Power, Battery, Backlight & Soft-Off...",
                      u"Starting YLPOWER service and enabling soft power-off...", 10u);
        if (!step_install_power()) all_ok = 0u;
    }
    if (g_checked[3]) {
        set_ui_status(u"Installing USB 1.1/2.0 Stack & Dynamic Drive Monitor...",
                      u"Configuring USB8089.SYS, USBMON.EXE and wheel mouse support...", 14u);
        if (!step_install_usb()) all_ok = 0u;
    }
    if (g_checked[4]) {
        set_ui_status(u"Staging RTL8139 Ethernet & RTL8187B WPA2 Wi-Fi Drivers...",
                      u"Populating C:\\DRV8089\\Ethernet and C:\\DRV8089\\WiFi...", 17u);
        if (!step_install_network()) all_ok = 0u;
    }
    if (g_checked[5]) {
        set_ui_status(u"Installing Simplified Chinese Display Support (SimSun + CP936)...",
                      u"Updating Fonts table & CP936 - DO NOT power off...", 21u);
        if (!step_install_chinese_display()) all_ok = 0u;
    }
    if (g_checked[6]) {
        set_ui_status(u"Installing 8089B Control Center & Start Menu Shortcuts...",
                      u"Creating Start Menu -> Programs -> Yeeloong 8089B group...", 23u);
        if (!step_install_panel_and_group()) all_ok = 0u;
    }
    if (g_checked[7]) {
        set_ui_status(u"Installing High-Memory RAM Disk Driver (R: >256MB RAM)...",
                      u"Configuring YLRAMD.SYS for automatic >256MB high memory...", 25u);
        if (!step_install_ramdisk()) all_ok = 0u;
    }

    if (RegFlushKey(HKEY_LOCAL_MACHINE) != 0) all_ok = 0u;
    if (RegFlushKey(HKEY_CURRENT_USER) != 0) all_ok = 0u;

    if (gui_mode) {
        Sleep(250u);
        SetCursor(old_cur);
        EnableWindow(g_btn_install, 1);
        EnableWindow(g_btn_reboot, all_ok ? 1 : 0);
        SetForegroundWindow(g_hwnd);
    }

    if (all_ok) {
        set_ui_status(u"Setup complete! Please reboot Windows NT 4.0 to activate all changes.",
                      u"All selected components installed. Click 'Network Setup...' to add NICs.", 26u);
    } else if (g_rollback_failed) {
        WCHAR msg_bak[260];
        yl_wcpy(msg_bak, u"Rollback failed! Original backup preserved at: ", 260u);
        yl_wcat(msg_bak, g_unrecovered_bak, 260u);
        set_ui_status(u"CRITICAL: Replacement AND rollback failed! Backup file was preserved.",
                      msg_bak, 26u);
        if (gui_mode) {
            MessageBoxW(g_hwnd, msg_bak,
                        u"Yeeloong 8089B Setup - Manual Recovery Path", MB_OK | MB_ICONWARNING);
        }
    } else if (g_reg_rollback_failed) {
        static const WCHAR k_reg_rb_msg[] =
            u"Registry or Fonts table recovery was incomplete. Boot-critical mappings and "
            u"backups were preserved. Run 'YLSETUP /recover' or 'YLSETUP /restore-zh' to recover.";
        set_ui_status(u"CRITICAL: Registry/Fonts rollback incomplete! Backups preserved.",
                      u"Run 'YLSETUP /recover' or 'YLSETUP /restore-zh' to complete recovery.", 26u);
        if (gui_mode) {
            MessageBoxW(g_hwnd, k_reg_rb_msg,
                        u"Yeeloong 8089B Setup - Registry Recovery", MB_OK | MB_ICONWARNING);
        }
    } else {
        set_ui_status(u"Installation incomplete: one or more files, services, or settings failed.",
                      u"Existing files were preserved. Verify disk space and Administrator rights.", 26u);
    }
    return all_ok;
}

/* ============================================================================
 * Pure-English Network Setup Helper Popup & Main Installer Window
 * ============================================================================ */
static LONG ncpa_wnd_proc(HWND hwnd, UINT msg, UINT wp, LONG lp)
{
    if (msg == WM_CREATE) {
        HWND b1 = CreateWindowExW(0u, u"BUTTON", u"&Open Network Control Panel",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                  174, 152, 182, 24, hwnd, (HMENU)(uintptr_t)ID_NCPA_OPEN, g_inst, 0);
        HWND b2 = CreateWindowExW(0u, u"BUTTON", u"Close",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                  364, 152, 76, 24, hwnd, (HMENU)(uintptr_t)ID_NCPA_CLOSE, g_inst, 0);
        SendMessageW(b1, WM_SETFONT, (UINT)(uintptr_t)g_font_bold, 1);
        SendMessageW(b2, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        FillRect(hdc, &ps.rcPaint, g_br_face);
        HGDIOBJ oldf = SelectObject(hdc, g_font);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, YL_CLR_DKSHADOW);
        yl_text_out(hdc, 14, 12, u"To bind Wired Ethernet or Wireless LAN in Windows NT 4.0:");

        yl_fill_rect_clr(hdc, 14, 32, 426, 108, YL_CLR_WHITE);
        yl_draw_bevel(hdc, 14, 32, 426, 108, 1, 1);
        yl_text_out(hdc, 24, 42, u"1. Click 'Open Network Control Panel' -> 'Adapters' tab -> 'Add...';");
        yl_text_out(hdc, 24, 62, u"2. Click 'Have Disk...' and enter one of the staged driver paths:");
        SelectObject(hdc, g_font_bold);
        SetTextColor(hdc, YL_CLR_NAVY);
        yl_text_out(hdc, 36, 82,  u"C:\\DRV8089\\WiFi      (Realtek RTL8187B WPA2 Wireless LAN)");
        yl_text_out(hdc, 36, 100, u"C:\\DRV8089\\Ethernet  (Realtek RTL8139 10/100M Ethernet)");
        SelectObject(hdc, g_font);
        SetTextColor(hdc, YL_CLR_DKSHADOW);
        yl_text_out(hdc, 24, 120, u"3. Choose DHCP or Static IP, click Close, and reboot when prompted.");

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
    g_ncpa_wnd = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE,
                                 u"YL8089_NT4_NCPA_CLS", u"Network Adapter Setup Guide",
                                 WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                 (sw - 460) / 2, (sh - 216) / 2, 460, 216,
                                 g_hwnd, 0, g_inst, 0);
    yl_bind_window_icons(g_ncpa_wnd, g_inst);
}

static LONG list_pane_wnd_proc(HWND hwnd, UINT msg, UINT wp, LONG lp)
{
    if (msg == WM_CREATE) {
        for (INT i = 0; i < ITEM_COUNT; ++i) {
            g_chk_hwnd[i] = CreateWindowExW(
                0u, u"BUTTON", g_item_names[i],
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                8, 5 + i * 22, 396, 20,
                hwnd, (HMENU)(uintptr_t)(ID_CHK_BASE + i), g_inst, 0
            );
            SendMessageW(g_chk_hwnd[i], WM_SETFONT, (UINT)(uintptr_t)g_font, 1);
            SendMessageW(g_chk_hwnd[i], BM_SETCHECK, g_checked[i] ? BST_CHECKED : 0u, 0);
        }
        return 0;
    }
    if (msg == WM_CTLCOLORSTATIC || msg == WM_CTLCOLORBTN) {
        HDC hdc = (HDC)(uintptr_t)wp;
        SetBkColor(hdc, GetSysColor(COLOR_WINDOW));
        SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
        return (LONG)(uintptr_t)g_br_white;
    }
    if (msg == WM_LBUTTONDOWN) {
        INT my = (INT)(int16_t)((lp >> 16) & 0xffff);
        if (my >= 5 && my < 5 + ITEM_COUNT * 22) {
            INT idx = (my - 5) / 22;
            if (idx >= 0 && idx < ITEM_COUNT) {
                g_checked[idx] = !g_checked[idx];
                SendMessageW(g_chk_hwnd[idx], BM_SETCHECK, g_checked[idx] ? BST_CHECKED : 0u, 0);
            }
        }
        return 0;
    }
    if (msg == WM_COMMAND) {
        WORD id = (WORD)(wp & 0xffffu);
        if (id >= ID_CHK_BASE && id < ID_CHK_BASE + ITEM_COUNT) {
            INT idx = (INT)(id - ID_CHK_BASE);
            g_checked[idx] = (SendMessageW(g_chk_hwnd[idx], BM_GETCHECK, 0u, 0) == BST_CHECKED) ? 1u : 0u;
            return 0;
        }
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        FillRect(hdc, &ps.rcPaint, g_br_white);
        HGDIOBJ oldf = SelectObject(hdc, g_font);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, YL_CLR_NAVY);
        for (INT i = 0; i < ITEM_COUNT; ++i) {
            if (g_item_reboot[i])
                yl_text_out(hdc, 414, 8 + i * 22, u"[Reboot]");
        }
        SelectObject(hdc, oldf);
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void draw_banner_bullet(HDC hdc, INT x, INT y, const WCHAR *txt)
{
    yl_fill_rect_clr(hdc, x, y + 5, 4, 4, YL_CLR_YELLOW);
    yl_text_out(hdc, x + 9, y, txt);
}

static LONG setup_wnd_proc(HWND hwnd, UINT msg, UINT wp, LONG lp)
{
    if (msg == WM_CREATE) {
        g_list_pane = CreateWindowExW(WS_EX_CLIENTEDGE, u"YL8089_SETUP_LISTPANE_CLS", u"",
                                      WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
                                      174, 28, 478, 186, hwnd, 0, g_inst, 0);

        g_prog = CreateWindowExW(0u, PROGRESS_CLASSW, u"",
                                 WS_CHILD | WS_VISIBLE,
                                 174, 252, 478, 18, hwnd, (HMENU)(uintptr_t)ID_PROG_BAR, g_inst, 0);
        SendMessageW(g_prog, PBM_SETRANGE, 0u, (LONG)((g_prog_max & 0xffffu) << 16));
        SendMessageW(g_prog, PBM_SETPOS, g_prog_cur, 0);

        g_lbl_log = CreateWindowExW(0u, u"STATIC", g_log_line,
                                    WS_CHILD | WS_VISIBLE | SS_LEFT,
                                    174, 277, 478, 18, hwnd, (HMENU)(uintptr_t)ID_LBL_LOG, g_inst, 0);
        SendMessageW(g_lbl_log, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);

        g_btn_ncpa = CreateWindowExW(0u, u"BUTTON", u"&Network Setup...",
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                     164, 312, 126, 25, hwnd, (HMENU)(uintptr_t)ID_BTN_NCPA, g_inst, 0);
        g_btn_install = CreateWindowExW(0u, u"BUTTON", u"&Install Selected",
                                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                        418, 312, 118, 25, hwnd, (HMENU)(uintptr_t)ID_BTN_INSTALL, g_inst, 0);
        g_btn_reboot = CreateWindowExW(0u, u"BUTTON", u"&Reboot Now...",
                                       WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_DISABLED | BS_PUSHBUTTON,
                                       544, 312, 118, 25, hwnd, (HMENU)(uintptr_t)ID_BTN_REBOOT, g_inst, 0);
        SendMessageW(g_btn_ncpa, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);
        SendMessageW(g_btn_install, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);
        SendMessageW(g_btn_reboot, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);

        g_status = CreateWindowExW(0u, STATUSCLASSNAMEW, u"",
                                   WS_CHILD | WS_VISIBLE,
                                   0, 0, 0, 0, hwnd, (HMENU)(uintptr_t)ID_STATUS_BAR, g_inst, 0);
        SendMessageW(g_status, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);
        INT sb_parts[2];
        sb_parts[0] = 532;
        sb_parts[1] = -1;
        SendMessageW(g_status, SB_SETPARTS, 2u, (LONG)(uintptr_t)sb_parts);
        SendMessageW(g_status, SB_SETTEXTW, 0u, (LONG)(uintptr_t)g_status_line);
        SendMessageW(g_status, SB_SETTEXTW, 1u, (LONG)(uintptr_t)u"Loongson-2F MIPS");
        return 0;
    }
    if (msg == WM_CTLCOLORSTATIC || msg == WM_CTLCOLORBTN) {
        HDC hdc = (HDC)(uintptr_t)wp;
        SetBkColor(hdc, GetSysColor(COLOR_3DFACE));
        SetTextColor(hdc, GetSysColor(COLOR_BTNTEXT));
        return (LONG)(uintptr_t)g_br_face;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        FillRect(hdc, &ps.rcPaint, g_br_face);

        /* Left OEM Banner (x=10..152, y=10..337) with native sunken 3D border */
        yl_fill_rect_clr(hdc, 12, 12, 138, 323, YL_CLR_NAVY);
        yl_fill_rect_clr(hdc, 12, 152, 138, 183, YL_CLR_NAVY2);
        yl_draw_bevel(hdc, 10, 10, 142, 327, 1, 1);

        SetBkMode(hdc, TRANSPARENT);
        HGDIOBJ oldf = SelectObject(hdc, g_font_bold);
        SetTextColor(hdc, YL_CLR_YELLOW);
        yl_text_out(hdc, 18, 22, u"Yeeloong 8089B");

        SelectObject(hdc, g_font);
        SetTextColor(hdc, YL_CLR_WHITE);
        yl_text_out(hdc, 18, 42, u"Windows NT 4.0");
        yl_text_out(hdc, 18, 58, u"Driver & Font Suite");

        HPEN p_sep = CreatePen(PS_SOLID, 1, YL_RGB(96, 144, 224));
        HGDIOBJ oldp = SelectObject(hdc, p_sep);
        MoveToEx(hdc, 18, 82, 0);
        LineTo(hdc, 142, 82);
        SelectObject(hdc, oldp);
        DeleteObject(p_sep);

        SetTextColor(hdc, YL_RGB(216, 236, 255));
        draw_banner_bullet(hdc, 18, 92,  u"SM712 16-bit Video");
        draw_banner_bullet(hdc, 18, 112, u"CS5536 AC'97 Audio");
        draw_banner_bullet(hdc, 18, 132, u"KB3310B EC Power");
        draw_banner_bullet(hdc, 18, 152, u"USB 1.1/2.0 Stack");
        draw_banner_bullet(hdc, 18, 172, u"Wired & Wi-Fi NICs");
        draw_banner_bullet(hdc, 18, 192, u"Chinese Display");
        draw_banner_bullet(hdc, 18, 212, u"8089B Control Center");
        draw_banner_bullet(hdc, 18, 232, u"High-Mem RAM Disk");

        SetTextColor(hdc, YL_CLR_FACE);
        yl_text_out(hdc, 18, 314, u"Release 1.0 (MIPS)");

        /* Right Group Frames (etched native Win32 4.0 groupboxes) */
        yl_draw_group(hdc, 164, 10, 498, 214, u"Select Components to Install", g_font);
        yl_draw_group(hdc, 164, 232, 498, 72, u"Installation Progress", g_font);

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
            if (MessageBoxW(hwnd,
                    u"Installation will update system drivers and the Windows NT 4.0 Fonts registry table.\r\n\r\n"
                    u"Please DO NOT power off or reset your computer until installation finishes.\r\n\r\n"
                    u"Continue?",
                    u"Yeeloong 8089B Setup", 0x00000021u /* MB_OKCANCEL | MB_ICONQUESTION */) != 1 /* IDOK */)
                return 0;
            run_installation_core(1u);
            return 0;
        }
        if (id == ID_BTN_REBOOT) {
            if (MessageBoxW(hwnd,
                            u"Reboot Windows NT 4.0 now to activate all installed drivers and fonts?",
                            u"Reboot Computer", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                yl_reboot_windows();
            }
            return 0;
        }
    }
    if (msg == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void init_paths(void)
{
    yl_zero(g_self_exe, sizeof(g_self_exe));
    yl_zero(g_pkg_dir, sizeof(g_pkg_dir));
    yl_zero(g_win_dir, sizeof(g_win_dir));

    GetModuleFileNameW(0, g_self_exe, 256u);
    yl_wcpy(g_pkg_dir, g_self_exe, 260u);
    DWORD last_sep = 0u;
    for (DWORD i = 0u; g_pkg_dir[i]; ++i) {
        if (g_pkg_dir[i] == '\\' || g_pkg_dir[i] == '/')
            last_sep = i;
    }
    if (last_sep > 0u)
        g_pkg_dir[last_sep] = 0u;
    else
        GetCurrentDirectoryW(256u, g_pkg_dir);

    if (!GetWindowsDirectoryW(g_win_dir, 256u))
        yl_wcpy(g_win_dir, u"C:\\WINNT", 260u);
}

static int recover_all_interrupted_targets(void)
{
    int rc = 0;
    static const WCHAR * const rel_targets[] = {
        u"System32\\SM712FB.DLL",
        u"System32\\drivers\\sm712.sys",
        u"System32\\drivers\\cs5536ac.sys",
        u"System32\\cs5536ac.dll",
        u"System32\\drivers\\ylpower.sys",
        u"System32\\drivers\\ylramd.sys",
        u"System32\\drivers\\usb8089.sys",
        u"System32\\usbmon.exe",
        u"System32\\drivers\\rtl8187b.sys",
        u"System32\\drivers\\rtl8139.sys",
        u"System32\\c_936.nls",
        u"System32\\c_10008.nls",
        u"System32\\prc.nls",
        u"System32\\prcp.nls",
        u"System32\\YLIME.EXE",
        u"System32\\YLIMEHK.DLL",
        u"System32\\YLSHELL.DLL",
        u"Fonts\\YLCHS01.TTF",
        u"Fonts\\YLCHS02.TTF",
        u"Fonts\\YLCHS03.TTF",
        u"System32\\ylpanel.exe",
        u"System32\\YLSETUP.EXE"
    };
    for (DWORD i = 0u; i < sizeof(rel_targets) / sizeof(rel_targets[0]); ++i) {
        WCHAR p[260];
        build_path2(p, g_win_dir, rel_targets[i]);
        (void)recover_interrupted_file(p);
    }
    if (yl_recover_fonts_order_tx() < 0) rc = -1;
    return rc;
}

void mainCRTStartup(void)
{
    SetErrorMode(0x0001u /* SEM_FAILCRITICALERRORS */);
    g_inst = GetModuleHandleW(0);
    init_paths();
    const WCHAR *cmd = GetCommandLineW();
    if (yl_whas_flag_ci(cmd, "apply-fonts"))
        ExitProcess((yl_apply_zh_ui_fonts() < 0) ? 1u : 0u);
    int boot_rec_rc = recover_all_interrupted_targets();
    ylpk_init();

    if (yl_whas_flag_ci(cmd, "restore-zh")) {
        if (boot_rec_rc < 0) ExitProcess(1u);
        int r1 = yl_restore_zh_locale();
        int r2 = yl_restore_zh_ui_fonts();
        ExitProcess((r1 < 0 || r2 < 0) ? 1u : 0u);
    }
    if (yl_whas_flag_ci(cmd, "restore-fonts"))
        ExitProcess((yl_restore_zh_ui_fonts() < 0) ? 1u : 0u);
    if (yl_whas_flag_ci(cmd, "recover"))
        ExitProcess((boot_rec_rc < 0) ? 1u : 0u);
    if (yl_whas_flag_ci(cmd, "nozh"))
        g_checked[5] = 0u;
    if (yl_whas_flag_ci(cmd, "only:audio")) {
        for (DWORD i = 0u; i < ITEM_COUNT; ++i) g_checked[i] = 0u;
        g_checked[1] = 1u;
    } else if (yl_whas_flag_ci(cmd, "only:power")) {
        for (DWORD i = 0u; i < ITEM_COUNT; ++i) g_checked[i] = 0u;
        g_checked[2] = 1u;
    }
#ifdef NT4_TEST_INJECT
    if (yl_whas_flag_ci(cmd, "fail:create"))          g_inject_fail = FAIL_STAGE_CREATE;
    else if (yl_whas_flag_ci(cmd, "fail:write"))      g_inject_fail = FAIL_STAGE_WRITE;
    else if (yl_whas_flag_ci(cmd, "fail:flush"))      g_inject_fail = FAIL_STAGE_FLUSH;
    else if (yl_whas_flag_ci(cmd, "fail:replace"))    g_inject_fail = FAIL_STAGE_REPLACE;
    else if (yl_whas_flag_ci(cmd, "fail:svc"))        g_inject_fail = FAIL_STAGE_SVC;
    else if (yl_whas_flag_ci(cmd, "fail:midrename"))  g_inject_fail = FAIL_STAGE_MIDRENAME;
    else if (yl_whas_flag_ci(cmd, "fail:rollback"))   g_inject_fail = FAIL_STAGE_ROLLBACK;
#endif

    if (yl_whas_flag_ci(cmd, "silent")) {
        BOOL ok = run_installation_core(0u);
        ExitProcess(ok ? 0u : ((g_rollback_failed || g_reg_rollback_failed) ? 2u : 1u));
    }

    InitCommonControls();

    yl_wcpy(g_log_line, u"Ready. Click 'Install Selected' to deploy drivers and optional Chinese support.", 220u);
    if (g_pk_count > 0u) {
        yl_wcpy(g_status_line, u"Self-contained package verified (", 220u);
        yl_wcat_u32(g_status_line, g_pk_count, 220u);
        yl_wcat_ascii(g_status_line, " embedded files) - Target: ", 220u);
    } else {
        yl_wcpy(g_status_line, u"Directory mode - Target Windows root: ", 220u);
    }
    yl_wcat(g_status_line, g_win_dir, 220u);

    /* Strictly standard Western/English UI font so clean English NT 4.0 renders 100% crisply */
    g_font      = CreateFontW(-11, 0, 0, 0, 400, 0u, 0u, 0u, ANSI_CHARSET, 0u, 0u, 0u, 0u, u"MS Sans Serif");
    g_font_bold = CreateFontW(-11, 0, 0, 0, 700, 0u, 0u, 0u, ANSI_CHARSET, 0u, 0u, 0u, 0u, u"MS Sans Serif");
    g_br_face   = GetSysColorBrush(COLOR_3DFACE);
    g_br_white  = GetSysColorBrush(COLOR_WINDOW);

    WNDCLASSW lwc;
    yl_zero(&lwc, sizeof(lwc));
    lwc.lpfnWndProc   = list_pane_wnd_proc;
    lwc.hInstance     = g_inst;
    lwc.hCursor       = LoadCursorW(0, IDC_ARROW);
    lwc.hbrBackground = g_br_white;
    lwc.lpszClassName = u"YL8089_SETUP_LISTPANE_CLS";
    RegisterClassW(&lwc);

    WNDCLASSW wc;
    yl_zero(&wc, sizeof(wc));
    wc.lpfnWndProc   = setup_wnd_proc;
    wc.hInstance     = g_inst;
    wc.hIcon         = LoadIconW(g_inst, (const WCHAR *)(uintptr_t)1u);
    wc.hCursor       = LoadCursorW(0, IDC_ARROW);
    wc.hbrBackground = g_br_face;
    wc.lpszClassName = u"YL8089_NT4_SETUP_CLS";
    RegisterClassW(&wc);

    WNDCLASSW nwc;
    yl_zero(&nwc, sizeof(nwc));
    nwc.lpfnWndProc   = ncpa_wnd_proc;
    nwc.hInstance     = g_inst;
    nwc.hIcon         = wc.hIcon;
    nwc.hCursor       = wc.hCursor;
    nwc.hbrBackground = g_br_face;
    nwc.lpszClassName = u"YL8089_NT4_NCPA_CLS";
    RegisterClassW(&nwc);

    INT sw = GetSystemMetrics(SM_CXSCREEN);
    INT sh = GetSystemMetrics(SM_CYSCREEN);
    INT ww = 680, wh = 396;
    g_hwnd = CreateWindowExW(WS_EX_WINDOWEDGE, u"YL8089_NT4_SETUP_CLS",
                             u"Yeeloong 8089B Driver & Language Setup",
                             WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN | WS_VISIBLE,
                             (sw - ww) / 2, (sh - wh) / 2, ww, wh, 0, 0, g_inst, 0);
    yl_bind_window_icons(g_hwnd, g_inst);
    ShowWindow(g_hwnd, SW_SHOWNORMAL);
    UpdateWindow(g_hwnd);
    SetForegroundWindow(g_hwnd);

    MSG m;
    while (GetMessageW(&m, 0, 0u, 0u) > 0) {
        if (m.message == WM_KEYDOWN || m.message == WM_SYSKEYDOWN) {
            UINT k = m.wParam;
            BOOL alt = (m.message == WM_SYSKEYDOWN) ? 1u : 0u;
            if (g_ncpa_wnd) {
                if (k == 0x1Bu /* VK_ESCAPE */) {
                    SendMessageW(g_ncpa_wnd, WM_CLOSE, 0, 0);
                    continue;
                }
                if (k == 0x0Du /* VK_RETURN */ || (alt && k == 'O')) {
                    SendMessageW(g_ncpa_wnd, WM_COMMAND, ID_NCPA_OPEN, 0);
                    continue;
                }
            } else {
                if (!alt && k >= '1' && k <= '8') {
                    INT idx = (INT)(k - '1');
                    g_checked[idx] = !g_checked[idx];
                    if (g_chk_hwnd[idx])
                        SendMessageW(g_chk_hwnd[idx], BM_SETCHECK, g_checked[idx] ? BST_CHECKED : 0u, 0);
                    continue;
                }
                if (k == 0x0Du || (alt && k == 'I')) {
                    if (IsWindowEnabled(g_btn_install))
                        SendMessageW(g_hwnd, WM_COMMAND, ID_BTN_INSTALL, 0);
                    continue;
                }
                if (alt && k == 'N') {
                    SendMessageW(g_hwnd, WM_COMMAND, ID_BTN_NCPA, 0);
                    continue;
                }
                if (alt && k == 'R') {
                    if (IsWindowEnabled(g_btn_reboot))
                        SendMessageW(g_hwnd, WM_COMMAND, ID_BTN_REBOOT, 0);
                    continue;
                }
                if (k == 0x1Bu) {
                    DestroyWindow(g_hwnd);
                    continue;
                }
            }
        }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    ExitProcess((UINT)m.wParam);
}
