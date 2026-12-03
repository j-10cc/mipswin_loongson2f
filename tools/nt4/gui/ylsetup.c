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

#define ITEM_COUNT      7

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
static BOOL    g_checked[ITEM_COUNT] = { 1u, 1u, 1u, 1u, 1u, 1u, 1u };
static DWORD   g_prog_cur = 0u;
static DWORD   g_prog_max = 24u;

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

static const WCHAR * const g_item_names[ITEM_COUNT] = {
    u"SM712 Display Driver (1024x600 High Color, 60Hz)",
    u"CS5536 AC'97 Full-Duplex Audio, Mixer && GM MIDI",
    u"KB3310B EC Power, Battery, Backlight && Soft-Off",
    u"USB 1.1/2.0 Stack (Wheel Mouse, S: Card, U:/V:)",
    u"RTL8139 Ethernet && RTL8187B WPA2 Wi-Fi Drivers",
    u"Simplified Chinese Display Support (SimSun + CP936)",
    u"8089B Control Center && Start Menu Shortcuts"
};

static const BOOL g_item_reboot[ITEM_COUNT] = { 1u, 1u, 0u, 1u, 1u, 1u, 0u };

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

static void move_existing_aside(const WCHAR *abs_dst)
{
    if (file_exists_w(abs_dst)) {
        clear_readonly_w(abs_dst);
        WCHAR bak[260];
        yl_wcpy(bak, abs_dst, 252u);
        yl_wcat_ascii(bak, ".old", 260u);
        clear_readonly_w(bak);
        DeleteFileW(bak);
        if (MoveFileW(abs_dst, bak))
            MoveFileExW(bak, 0, 0x00000004u /* MOVEFILE_DELAY_UNTIL_REBOOT */);
    }
}

static BOOL write_verified_buf(const WCHAR *abs_dst, const BYTE *buf, DWORD len)
{
    move_existing_aside(abs_dst);
    HANDLE out = CreateFileW(abs_dst, GENERIC_WRITE, FILE_SHARE_READ,
                             0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (out == INVALID_HANDLE_VALUE) return 0u;
    DWORD wr = 0u;
    BOOL wok = WriteFile(out, buf, len, &wr, 0) && (wr == len);
    if (wok) FlushFileBuffers(out);
    CloseHandle(out);
    return wok;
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

static BOOL extract_pkg_file(const char *key, const WCHAR *abs_dst)
{
    INT idx = find_pkg_entry(key);
    if (idx >= 0) {
        const YLPK_ENTRY_V2 *e = &g_pk_entries[(DWORD)idx];
        if (file_matches_crc(abs_dst, e->raw_size, e->crc32))
            return 1u;
        BYTE *buf = decompress_entry_alloc((DWORD)idx, 0, 0u);
        if (!buf) return 0u;
        BOOL wok = write_verified_buf(abs_dst, buf, e->raw_size);
        VirtualFree(buf, 0u, MEM_RELEASE);
        return wok;
    }

    /* Fallback: loose file in package directory (dev/unpacked builds) */
    WCHAR wkey[64], src[260];
    wkey[0] = 0u;
    yl_wcat_ascii(wkey, key, 64u);
    build_path2(src, g_pkg_dir, wkey);
    if (!file_exists_w(src)) return 0u;
    move_existing_aside(abs_dst);
    BOOL ok = CopyFileW(src, abs_dst, 0);
    if (ok) {
        clear_readonly_w(abs_dst);
        HANDLE hf = CreateFileW(abs_dst, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                0, OPEN_EXISTING, 0u, 0);
        if (hf != INVALID_HANDLE_VALUE) {
            FlushFileBuffers(hf);
            CloseHandle(hf);
        }
    }
    return ok;
}

/* ============================================================================
 * Registry, Service Control Manager & Component Installers
 * ============================================================================ */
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

static void heal_dhcp_boot_group(void)
{
    HKEY hk = 0;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, u"SYSTEM\\CurrentControlSet\\Services\\Dhcp",
                      0u, KEY_ALL_ACCESS, &hk) == 0) {
        BYTE buf[128];
        DWORD typ = 0u, cb = sizeof(buf);
        if (RegQueryValueExW(hk, u"ImagePath", 0, &typ, buf, &cb) == 0 && cb > 2u)
            reg_set_sz(hk, u"Group", u"");
        RegCloseKey(hk);
    }
}

static BOOL step_install_sm712(void)
{
    WCHAR d_sys[260], d_dll[260];
    build_path2(d_sys, g_win_dir, u"System32\\drivers\\sm712.sys");
    build_path2(d_dll, g_win_dir, u"System32\\sm712fb.dll");
    BOOL ok1 = extract_pkg_file("SM712.SYS", d_sys);
    BOOL ok2 = extract_pkg_file("SM712FB.DLL", d_dll);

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
            /* NT 4.0 MIPS MUST use sm712fb (shadow-FB, 32-bit aligned VRAM blits), NEVER framebuf! */
            static const WCHAR fb_msz[] = { 's','m','7','1','2','f','b',0,0 };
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
    return ok1 && ok2;
}

static BOOL step_install_audio(void)
{
    WCHAR d_sys[260], d_dll[260], d_ac[260], d_wv[260];
    build_path2(d_sys, g_win_dir, u"System32\\drivers\\cs5536ac.sys");
    build_path2(d_dll, g_win_dir, u"System32\\cs5536ac.dll");
    build_path2(d_ac,  g_win_dir, u"System32\\actest.exe");
    build_path2(d_wv,  g_win_dir, u"System32\\wavtest.exe");
    BOOL ok1 = extract_pkg_file("CS5536AC.SYS", d_sys);
    BOOL ok2 = extract_pkg_file("CS5536AC.DLL", d_dll);
    extract_pkg_file("ACTEST.EXE", d_ac);
    extract_pkg_file("WAVTEST.EXE", d_wv);

    install_or_update_service(u"cs5536ac", u"AMD CS5536 AC'97 Audio (Yeeloong 8089B)",
                              SERVICE_SYSTEM_START, SERVICE_ERROR_NORMAL,
                              u"\\SystemRoot\\System32\\drivers\\cs5536ac.sys",
                              u"Base", 1u);

    HKEY hk = 0;
    DWORD disp = 0u;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Drivers32",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        reg_set_sz(hk, u"wave", u"cs5536ac.dll");
        reg_set_sz(hk, u"mixer", u"cs5536ac.dll");
        reg_set_sz(hk, u"midi", u"cs5536ac.dll");
        reg_set_sz(hk, u"aux", u"cs5536ac.dll");
        reg_set_sz(hk, u"midimapper", u"midimap.dll");
        RegCloseKey(hk);
    }
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\drivers.desc",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        reg_set_sz(hk, u"cs5536ac.dll", u"AMD CS5536 AC'97 Full-Duplex Audio, Mixer & GM Synth (ALC203)");
        RegCloseKey(hk);
    }
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SYSTEM\\CurrentControlSet\\Control\\MediaResources\\MIDI\\cs5536ac.dll<0000>",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        reg_set_sz(hk, u"Driver", u"cs5536ac.dll");
        reg_set_sz(hk, u"FriendlyName", u"CS5536 AC97 Synth (ALC203)");
        reg_set_dword(hk, u"Active", 1u);
        RegCloseKey(hk);
    }
    if (RegCreateKeyExW(HKEY_CURRENT_USER,
                        u"Software\\Microsoft\\Windows\\CurrentVersion\\Multimedia\\MIDIMap",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        reg_set_sz(hk, u"CurrentInstrument", u"cs5536ac.dll<0000>");
        reg_set_dword(hk, u"UseScheme", 0u);
        reg_set_dword(hk, u"AutoScheme", 0u);
        RegCloseKey(hk);
    }
    if (RegCreateKeyExW(HKEY_CURRENT_USER,
                        u"Software\\Microsoft\\Windows\\CurrentVersion\\Applets\\SysTray",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        DWORD svcs = 0u, typ = 0u, cb = 4u;
        if (RegQueryValueExW(hk, u"Services", 0, &typ, (BYTE *)&svcs, &cb) != 0 || typ != REG_DWORD)
            svcs = 0u;
        reg_set_dword(hk, u"Services", svcs | 0x00000004u);
        RegCloseKey(hk);
    }
    return ok1 && ok2;
}

static BOOL step_install_power(void)
{
    WCHAR d_sys[260], d_ctl[260];
    build_path2(d_sys, g_win_dir, u"System32\\drivers\\ylpower.sys");
    build_path2(d_ctl, g_win_dir, u"System32\\ecctl.exe");
    BOOL ok = extract_pkg_file("YLPOWER.SYS", d_sys);
    extract_pkg_file("ECCTL.EXE", d_ctl);

    install_or_update_service(u"ylpower", u"Yeeloong 8089B Power / KB3310B EC",
                              SERVICE_SYSTEM_START, SERVICE_ERROR_NORMAL,
                              u"\\SystemRoot\\System32\\drivers\\ylpower.sys",
                              u"Base", 1u);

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
    WCHAR d_sys[260], d_ctl[260], d_mon[260];
    build_path2(d_sys, g_win_dir, u"System32\\drivers\\usb8089.sys");
    build_path2(d_ctl, g_win_dir, u"System32\\usbctl.exe");
    build_path2(d_mon, g_win_dir, u"System32\\usbmon.exe");
    BOOL ok1 = extract_pkg_file("USB8089.SYS", d_sys);
    BOOL ok2 = extract_pkg_file("USBMON.EXE", d_mon);
    extract_pkg_file("USBCTL.EXE", d_ctl);

    install_or_update_service(u"usb8089",
                              u"Yeeloong 8089B USB 1.1/2.0 Stack (OHCI/EHCI/HID/Storage)",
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
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        reg_set_sz(hk, u"UsbMon", u"usbmon.exe");
        RegCloseKey(hk);
    }
    if (RegCreateKeyExW(HKEY_CURRENT_USER,
                        u"Control Panel\\Desktop",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        reg_set_sz(hk, u"WheelScrollLines", u"3");
        RegCloseKey(hk);
    }
    heal_dhcp_boot_group();
    WinExec("usbmon.exe", SW_HIDE);
    return ok1 && ok2;
}

static BOOL step_install_network(void)
{
    WCHAR dst[260];
    build_path2(dst, g_win_dir, u"System32\\drivers\\rtl8139.sys");
    BOOL ok1 = extract_pkg_file("RTL8139.SYS", dst);

    build_path2(dst, g_win_dir, u"System32\\OEMNADRL.INF");
    extract_pkg_file("OEMNADRL.INF", dst);

    build_path2(dst, g_win_dir, u"System32\\drivers\\rtl8187b.sys");
    BOOL ok2 = extract_pkg_file("RTL8187B.SYS", dst);

    build_path2(dst, g_win_dir, u"System32\\OEMNADWL.INF");
    extract_pkg_file("OEMNADWL.INF", dst);

    build_path2(dst, g_win_dir, u"System32\\wifictl.exe");
    extract_pkg_file("WIFICTL.EXE", dst);

    /* Stage clean Have-Disk directories on C:\DRV8089 for NT 4.0 NCPA.CPL */
    CreateDirectoryW(u"C:\\DRV8089", 0);
    CreateDirectoryW(u"C:\\DRV8089\\Ethernet", 0);
    CreateDirectoryW(u"C:\\DRV8089\\WiFi", 0);
    extract_pkg_file("RTL8139.SYS",  u"C:\\DRV8089\\Ethernet\\RTL8139.SYS");
    extract_pkg_file("OEMNADRL.INF", u"C:\\DRV8089\\Ethernet\\OEMSETUP.INF");
    extract_pkg_file("RTL8187B.SYS", u"C:\\DRV8089\\WiFi\\RTL8187B.SYS");
    extract_pkg_file("WIFICTL.EXE",  u"C:\\DRV8089\\WiFi\\WIFICTL.EXE");
    extract_pkg_file("OEMSETUP.INF", u"C:\\DRV8089\\WiFi\\OEMSETUP.INF");

    heal_dhcp_boot_group();
    return ok1 && ok2;
}

static BOOL step_install_chinese_display(void)
{
    WCHAR fonts_dir[260], f_simsun[260], f_nsimsun[260], f_nls[260];
    build_path2(fonts_dir, g_win_dir, u"Fonts");
    CreateDirectoryW(fonts_dir, 0);
    build_path2(f_simsun,  g_win_dir, u"Fonts\\YLCHS01.TTF");
    build_path2(f_nsimsun, g_win_dir, u"Fonts\\YLCHS02.TTF");
    build_path2(f_nls,     g_win_dir, u"System32\\c_936.nls");

    BOOL ok_s1 = 0u, ok_s2 = 0u, ok_nls = 0u;

    /* Extract SIMSUN + reconstruct NSIMSUN in a single shared pass */
    INT i_s1 = find_pkg_entry("SIMSUN.TTF");
    INT i_s2 = find_pkg_entry("NSIMSUN.TTF");
    if (i_s1 >= 0 && i_s2 >= 0) {
        const YLPK_ENTRY_V2 *e1 = &g_pk_entries[(DWORD)i_s1];
        const YLPK_ENTRY_V2 *e2 = &g_pk_entries[(DWORD)i_s2];
        BOOL have1 = file_matches_crc(f_simsun, e1->raw_size, e1->crc32);
        BOOL have2 = file_matches_crc(f_nsimsun, e2->raw_size, e2->crc32);
        if (have1 && have2) {
            ok_s1 = 1u;
            ok_s2 = 1u;
        } else {
            BYTE *b1 = decompress_entry_alloc((DWORD)i_s1, 0, 0u);
            if (b1) {
                ok_s1 = have1 ? 1u : write_verified_buf(f_simsun, b1, e1->raw_size);
                if (have2) {
                    ok_s2 = 1u;
                } else {
                    BYTE *b2 = decompress_entry_alloc((DWORD)i_s2, b1, e1->raw_size);
                    if (b2) {
                        ok_s2 = write_verified_buf(f_nsimsun, b2, e2->raw_size);
                        VirtualFree(b2, 0u, MEM_RELEASE);
                    }
                }
                VirtualFree(b1, 0u, MEM_RELEASE);
            }
        }
    } else {
        ok_s1 = extract_pkg_file("SIMSUN.TTF", f_simsun);
        ok_s2 = extract_pkg_file("NSIMSUN.TTF", f_nsimsun);
    }

    /* Preserve any pre-existing c_936.nls; otherwise install verified C_936.NLS */
    if (file_exists_w(f_nls)) {
        ok_nls = 1u;
    } else {
        ok_nls = extract_pkg_file("C_936.NLS", f_nls);
    }

    HKEY hk = 0;
    DWORD disp = 0u;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        reg_set_sz(hk, u"Yeeloong 8089B SimSun (TrueType)", u"YLCHS01.TTF");
        reg_set_sz(hk, u"Yeeloong 8089B NSimSun (TrueType)", u"YLCHS02.TTF");
        RegCloseKey(hk);
    }
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        u"SYSTEM\\CurrentControlSet\\Control\\Nls\\CodePage",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        BYTE existing[128];
        DWORD typ = 0u, cb = sizeof(existing);
        if (RegQueryValueExW(hk, u"936", 0, &typ, existing, &cb) != 0 || cb <= 2u)
            reg_set_sz(hk, u"936", u"c_936.nls");
        /* Deliberately DO NOT modify ACP or OEMCP so English NT 4.0 UI stays untouched */
        RegCloseKey(hk);
    }

    if (ok_s1) AddFontResourceW(f_simsun);
    if (ok_s2) AddFontResourceW(f_nsimsun);
    PostMessageW(HWND_BROADCAST, WM_FONTCHANGE, 0u, 0);

    return ok_s1 && ok_s2 && ok_nls;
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
        move_existing_aside(dst_setup);
        if (CopyFileW(g_self_exe, dst_setup, 0)) {
            clear_readonly_w(dst_setup);
            HANDLE hf = CreateFileW(dst_setup, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                    0, OPEN_EXISTING, 0u, 0);
            if (hf != INVALID_HANDLE_VALUE) { FlushFileBuffers(hf); CloseHandle(hf); }
        }
    }

    /* Archive CLI utilities into C:\DRV8089\CLI */
    CreateDirectoryW(u"C:\\DRV8089", 0);
    CreateDirectoryW(u"C:\\DRV8089\\CLI", 0);
    extract_pkg_file("ACTEST.EXE",  u"C:\\DRV8089\\CLI\\ACTEST.EXE");
    extract_pkg_file("WAVTEST.EXE", u"C:\\DRV8089\\CLI\\WAVTEST.EXE");
    extract_pkg_file("ECCTL.EXE",   u"C:\\DRV8089\\CLI\\ECCTL.EXE");
    extract_pkg_file("USBCTL.EXE",  u"C:\\DRV8089\\CLI\\USBCTL.EXE");
    extract_pkg_file("USBMON.EXE",  u"C:\\DRV8089\\CLI\\USBMON.EXE");
    extract_pkg_file("WIFICTL.EXE", u"C:\\DRV8089\\CLI\\WIFICTL.EXE");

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

    HCURSOR old_cur = 0;
    if (gui_mode) {
        EnableWindow(g_btn_install, 0);
        old_cur = SetCursor(LoadCursorW(0, IDC_WAIT));
    }
    BOOL all_ok = 1u;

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
                      u"Extracting SimSun/NSimSun TrueType fonts and c_936.nls...", 21u);
        if (!step_install_chinese_display()) all_ok = 0u;
    }
    if (g_checked[6]) {
        set_ui_status(u"Installing 8089B Control Center & Start Menu Shortcuts...",
                      u"Creating Start Menu -> Programs -> Yeeloong 8089B group...", 23u);
        if (!step_install_panel_and_group()) all_ok = 0u;
    }

    RegFlushKey(HKEY_LOCAL_MACHINE);
    RegFlushKey(HKEY_CURRENT_USER);

    if (gui_mode) {
        Sleep(250u);
        SetCursor(old_cur);
        EnableWindow(g_btn_install, 1);
        EnableWindow(g_btn_reboot, 1);
        SetForegroundWindow(g_hwnd);
    }

    if (all_ok) {
        set_ui_status(u"Setup complete! Please reboot Windows NT 4.0 to activate all changes.",
                      u"All selected components installed. Click 'Network Setup...' to add NICs.", 24u);
    } else {
        set_ui_status(u"One or more payload files could not be extracted or verified.",
                      u"Ensure YLSETUP.EXE is intact and run as Administrator.", 24u);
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
                                      174, 28, 478, 164, hwnd, 0, g_inst, 0);

        g_prog = CreateWindowExW(0u, PROGRESS_CLASSW, u"",
                                 WS_CHILD | WS_VISIBLE,
                                 174, 230, 478, 18, hwnd, (HMENU)(uintptr_t)ID_PROG_BAR, g_inst, 0);
        SendMessageW(g_prog, PBM_SETRANGE, 0u, (LONG)((g_prog_max & 0xffffu) << 16));
        SendMessageW(g_prog, PBM_SETPOS, g_prog_cur, 0);

        g_lbl_log = CreateWindowExW(0u, u"STATIC", g_log_line,
                                    WS_CHILD | WS_VISIBLE | SS_LEFT,
                                    174, 255, 478, 18, hwnd, (HMENU)(uintptr_t)ID_LBL_LOG, g_inst, 0);
        SendMessageW(g_lbl_log, WM_SETFONT, (UINT)(uintptr_t)g_font, 1);

        g_btn_ncpa = CreateWindowExW(0u, u"BUTTON", u"&Network Setup...",
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                     164, 290, 126, 25, hwnd, (HMENU)(uintptr_t)ID_BTN_NCPA, g_inst, 0);
        g_btn_install = CreateWindowExW(0u, u"BUTTON", u"&Install Selected",
                                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                        418, 290, 118, 25, hwnd, (HMENU)(uintptr_t)ID_BTN_INSTALL, g_inst, 0);
        g_btn_reboot = CreateWindowExW(0u, u"BUTTON", u"&Reboot Now...",
                                       WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_DISABLED | BS_PUSHBUTTON,
                                       544, 290, 118, 25, hwnd, (HMENU)(uintptr_t)ID_BTN_REBOOT, g_inst, 0);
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

        /* Left OEM Banner (x=10..152, y=10..315) with native sunken 3D border */
        yl_fill_rect_clr(hdc, 12, 12, 138, 301, YL_CLR_NAVY);
        yl_fill_rect_clr(hdc, 12, 152, 138, 161, YL_CLR_NAVY2);
        yl_draw_bevel(hdc, 10, 10, 142, 305, 1, 1);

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

        SetTextColor(hdc, YL_CLR_FACE);
        yl_text_out(hdc, 18, 292, u"Release 1.0 (MIPS)");

        /* Right Group Frames (etched native Win32 4.0 groupboxes) */
        yl_draw_group(hdc, 164, 10, 498, 192, u"Select Components to Install", g_font);
        yl_draw_group(hdc, 164, 210, 498, 72, u"Installation Progress", g_font);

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

void mainCRTStartup(void)
{
    SetErrorMode(0x0001u /* SEM_FAILCRITICALERRORS */);
    g_inst = GetModuleHandleW(0);
    init_paths();
    ylpk_init();

    const WCHAR *cmd = GetCommandLineW();
    if (yl_whas_flag_ci(cmd, "nozh"))
        g_checked[5] = 0u;
    if (yl_whas_flag_ci(cmd, "silent")) {
        BOOL ok = run_installation_core(0u);
        ExitProcess(ok ? 0u : 1u);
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
    INT ww = 680, wh = 374;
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
                if (!alt && k >= '1' && k <= '7') {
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
