/* YLPANEL Backend Engine — NT 4.0 MIPS Hardware IOCTLs, WPA2 PBKDF2, FAT32/16 & MME WaveOut
 * Matches exact NT 4.0 kernel struct layouts in tools/nt4/usb8089/, tools/nt4/wifi/,
 * tools/nt4/nt4_cs5536ac.c, and nt-toolchain/ylpower.c.
 */
#ifndef YLPANEL_BACKEND_H
#define YLPANEL_BACKEND_H

#include "yl_win32_gui.h"

/* ============================================================================
 * 1. Kernel Driver IOCTL Codes & Exact NT 4.0 Shared Structures
 * ============================================================================ */
/* YLPOWER0 */
#define IOCTL_YLPWR_EC_READ          0x80002100u
#define IOCTL_YLPWR_EC_WRITE         0x80002104u
#define IOCTL_YLPWR_GET_INFO         0x80002108u
#define IOCTL_YLPWR_SET_BRIGHT       0x8000210Cu
#define IOCTL_YLPWR_POWEROFF         0x80002110u
#define IOCTL_YLPWR_REBOOT           0x80002114u
#define IOCTL_YLPWR_GET_CACHE        0x80002118u

/* CS5536AC0 */
#define IOCTL_CS5536_PLAY_TONE       0x80002008u
#define IOCTL_CS5536_GET_STATUS      0x8000200Cu

/* RTL8187B */
#define IOCTL_WIFI_GET_STATUS        0x80002500u
#define IOCTL_WIFI_SCAN              0x80002504u
#define IOCTL_WIFI_CONNECT           0x80002508u
#define IOCTL_WIFI_DISCONNECT        0x8000250Cu
#define IOCTL_WIFI_RF_CTRL           0x80002510u
#define IOCTL_WIFI_PROFILE           0x80002514u

#define WIFI_STATE_DISCONNECTED      0u
#define WIFI_STATE_SCANNING          1u
#define WIFI_STATE_AUTHENTICATING    2u
#define WIFI_STATE_ASSOCIATING       3u
#define WIFI_STATE_4WAY_HS           4u
#define WIFI_STATE_CONNECTED         5u

#define WIFI_SEC_OPEN                0u
#define WIFI_SEC_WEP                 1u
#define WIFI_SEC_WPA2_PSK            2u
#define WIFI_SEC_AUTO                0xffu
#define WIFI_CIPHER_TKIP             2u
#define WIFI_MAX_BSS                 24u

typedef struct {
    ULONG version, usb_present, is_sim, ec_present, rf_on;
    ULONG state, sec_mode, group_cipher, cur_channel;
    LONG  rssi_dbm;
    ULONG eapol_step, last_reason, saved_valid;
    UCHAR mac[6];
    UCHAR bssid[6];
    char  ssid[36];
    ULONG tx_pkts, rx_pkts, tx_err, rx_err, rx_beacons, rx_decrypt_err;
} WIFI_STATUS_OUT;

typedef struct {
    ULONG  valid, channel, sec_mode, group_cipher;
    LONG   rssi_dbm;
    USHORT capab;
    UCHAR  has_erp, pad0;
    UCHAR  bssid[6];
    UCHAR  pad1[2];
    char   ssid[36];
} WIFI_BSS_INFO;

typedef struct {
    char  ssid[36];
    UCHAR bssid_hint[6];
    UCHAR sec_mode;
    UCHAR wep_key_idx;
    ULONG key_len;
    UCHAR key[32];
} WIFI_CONNECT_REQ;

/* USB8089 (NT 4.0 exact IOCTLs & struct layouts — 0x80002428 is WAIT_VOL_CHANGE!) */
#define IOCTL_USB8089_GET_STATUS      0x80002400u
#define IOCTL_USB8089_GET_DEVICES     0x80002404u
#define IOCTL_USB8089_SET_MODE        0x80002408u
#define IOCTL_USB8089_RESCAN          0x8000240Cu
#define IOCTL_USB8089_EJECT_SLOT      0x80002410u
#define IOCTL_USB8089_RAW_READ        0x80002414u
#define IOCTL_USB8089_RAW_WRITE       0x80002418u
#define IOCTL_USB8089_GET_SLOTS       0x8000241Cu
#define IOCTL_USB8089_GET_HID_INFO    0x80002420u
#define IOCTL_USB8089_DIAG_CTRL       0x80002424u
#define IOCTL_USB8089_WAIT_VOL_CHANGE 0x80002428u
#define IOCTL_USB8089_FLUSH_SLOT      0x8000242Cu
#define IOCTL_USB8089_VOL_LOCK        0x80002430u
#define IOCTL_USB8089_VOL_UNLOCK      0x80002434u

#define USB8089_MAX_HCS      6u
#define USB8089_MAX_DEVS     16u
#define USB8089_MAX_SLOTS    3u
#define USB8089_MAX_HID_INFO 8u

typedef struct {
    ULONG type, pci_slot, vendor_dev, bar0, irq_level, irq_count, num_ports, operational;
    ULONG port_status[6];
} USB8089_HC_INFO;

typedef struct {
    ULONG version, force_ohci, hc_count, dev_count, poll_ticks;
    ULONG hid_kbd_events, hid_mou_events, msc_read_sectors, msc_write_sectors;
    ULONG kbd_connected, mou_connected, reap_ticks;
    USB8089_HC_INFO hcs[USB8089_MAX_HCS];
} USB8089_STATUS_OUT;

typedef struct {
    ULONG active, hc_index, hc_type, port, parent_addr, usb_addr, speed;
    ULONG vid_pid, class_info, driver_role, slot_assigned;
    char  product[36];
} USB8089_DEV_INFO;

typedef struct {
    ULONG slot_index, dev_present, media_present, write_protected, removable;
    ULONG total_sectors, part_start_lba, part_sectors, part_type, vid_pid;
    ULONG media_id;
    char  vendor_prod[28];
} USB8089_SLOT_INFO;

typedef struct {
    ULONG  in_use, usb_addr;
    UCHAR  ifc_num, ep_in, is_mouse, report_id, boot_fallback;
    UCHAR  btn_bit_off, btn_bit_cnt, x_bit_sz;
    USHORT x_bit_off, y_bit_off;
    UCHAR  y_bit_sz, wheel_bit_sz;
    USHORT wheel_bit_off, rdesc_len;
    ULONG  pkt_count, last_len;
    UCHAR  last_pkt[8];
} USB8089_HID_DIAG;

typedef struct {
    ULONG magic, version, nt_base, hal_base, usb_base, usb_size, sm712_vram_kseg1;
    ULONG ip7_ticks, ip6_irqs, ip2_irqs, last_irq_vec, storm_events, storm_last_bit;
    ULONG high_irql_streak, max_irql_streak;
    ULONG last_epc, last_ra, last_sp, last_sr, last_irql;
    ULONG hal_breadcrumb, usb_stage, usb_detail, usb_last_err;
    ULONG freeze_latched, freeze_epc, freeze_ra, freeze_sp, freeze_sr, freeze_cause, freeze_badvaddr, freeze_irql;
    ULONG bugcheck_code, bugcheck_p1, bugcheck_p2, bugcheck_p3;
    ULONG manual_trigger;
    ULONG cs5536_valid[2];
    UCHAR cs5536_cfg[2][64];
} USB_M0_DIAG_SHARED;

typedef struct {
    ULONG slot_index;
    ULONG use_raw_disk;
    ULONG start_lba;
    ULONG sector_count;
    ULONG media_id;
} USB8089_RAW_IO_HDR;

typedef struct {
    ULONG slot_index;
    ULONG timeout_ms;
} USB8089_VOL_LOCK_REQ;

typedef struct {
    ULONG slot_index;
    ULONG media_id;
} USB8089_FLUSH_REQ;

/* COMDLG32 & WINMM imports */
extern BOOL GetOpenFileNameW(OPENFILENAMEW *ofn);

typedef struct {
    WORD  wMid, wPid;
    DWORD vDriverVersion;
    WCHAR szPname[32];
    DWORD dwFormats;
    WORD  wChannels, wReserved1;
    DWORD dwSupport;
} WAVEOUTCAPSW;

typedef struct {
    WORD  wFormatTag;
    WORD  nChannels;
    DWORD nSamplesPerSec;
    DWORD nAvgBytesPerSec;
    WORD  nBlockAlign;
    WORD  wBitsPerSample;
    WORD  cbSize;
} WAVEFORMATEX;

typedef struct wavehdr_tag {
    char               *lpData;
    DWORD               dwBufferLength;
    DWORD               dwBytesRecorded;
    DWORD               dwUser;
    DWORD               dwFlags;
    DWORD               dwLoops;
    struct wavehdr_tag *lpNext;
    DWORD               reserved;
} WAVEHDR;

typedef struct {
    UINT  wType;
    DWORD u_cb;
    DWORD u_pad;
} YL_MMTIME;

#define TIME_BYTES      0x0004u
#define WHDR_DONE       0x00000001u
#define WHDR_PREPARED   0x00000002u

extern UINT waveOutGetNumDevs(void);
extern UINT waveOutGetDevCapsW(UINT id, WAVEOUTCAPSW *caps, UINT cb);
extern UINT waveOutOpen(HANDLE *phwo, UINT id, const WAVEFORMATEX *pwfx, DWORD cb, DWORD inst, DWORD fdw);
extern UINT waveOutPrepareHeader(HANDLE hwo, WAVEHDR *pwh, UINT cb);
extern UINT waveOutUnprepareHeader(HANDLE hwo, WAVEHDR *pwh, UINT cb);
extern UINT waveOutWrite(HANDLE hwo, WAVEHDR *pwh, UINT cb);
extern UINT waveOutPause(HANDLE hwo);
extern UINT waveOutRestart(HANDLE hwo);
extern UINT waveOutReset(HANDLE hwo);
extern UINT waveOutClose(HANDLE hwo);
extern UINT waveOutGetPosition(HANDLE hwo, YL_MMTIME *pmmt, UINT cb);

/* ============================================================================
 * 2. ASCII/Hex Helpers & WPA2-PSK PBKDF2-HMAC-SHA1
 * ============================================================================ */
static DWORD c_strlen(const char *s)
{
    DWORD n = 0u;
    if (!s) return 0u;
    while (s[n]) n++;
    return n;
}

static char c_toup(char c)
{
    return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
}

static int c_streq_i(const char *a, const char *b)
{
    while (*a && *b) {
        if (c_toup(*a) != c_toup(*b)) return 0;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

static DWORD parse_hex_w(const WCHAR *s)
{
    if (!s) return 0u;
    while (*s == ' ' || *s == '\t') s++;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    DWORD v = 0u;
    while (*s) {
        WCHAR c = *s++;
        DWORD d;
        if (c >= '0' && c <= '9')      d = (DWORD)(c - '0');
        else if (c >= 'a' && c <= 'f') d = 10u + (DWORD)(c - 'a');
        else if (c >= 'A' && c <= 'F') d = 10u + (DWORD)(c - 'A');
        else break;
        v = (v << 4) | d;
    }
    return v;
}

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static BOOL parse_hex_bytes_a(const char *s, DWORD hex_chars, BYTE *out)
{
    if (c_strlen(s) != hex_chars || (hex_chars & 1u) != 0u) return 0u;
    for (DWORD i = 0u; i < hex_chars; i += 2u) {
        int hi = hex_nibble(s[i]), lo = hex_nibble(s[i + 1u]);
        if (hi < 0 || lo < 0) return 0u;
        out[i >> 1] = (BYTE)((hi << 4) | lo);
    }
    return 1u;
}

typedef struct {
    DWORD st[5];
    DWORD count;
    BYTE  buf[64];
} YL_SHA1_CTX;

static inline DWORD yl_rol32(DWORD v, DWORD n) { return (v << n) | (v >> (32u - n)); }

static void yl_sha1_block(YL_SHA1_CTX *c, const BYTE b[64])
{
    DWORD W[80];
    for (DWORD i = 0u; i < 16u; ++i)
        W[i] = ((DWORD)b[i*4] << 24) | ((DWORD)b[i*4+1] << 16) | ((DWORD)b[i*4+2] << 8) | (DWORD)b[i*4+3];
    for (DWORD i = 16u; i < 80u; ++i)
        W[i] = yl_rol32(W[i-3] ^ W[i-8] ^ W[i-14] ^ W[i-16], 1u);

    DWORD a = c->st[0], b0 = c->st[1], c0 = c->st[2], d = c->st[3], e = c->st[4];
    for (DWORD i = 0u; i < 80u; ++i) {
        DWORD f, k;
        if (i < 20u)      { f = (b0 & c0) | ((~b0) & d);         k = 0x5a827999u; }
        else if (i < 40u) { f = b0 ^ c0 ^ d;                     k = 0x6ed9eba1u; }
        else if (i < 60u) { f = (b0 & c0) | (b0 & d) | (c0 & d); k = 0x8f1bbcdcu; }
        else              { f = b0 ^ c0 ^ d;                     k = 0xca62c1d6u; }
        DWORD t = yl_rol32(a, 5u) + f + e + k + W[i];
        e = d; d = c0; c0 = yl_rol32(b0, 30u); b0 = a; a = t;
    }
    c->st[0] += a; c->st[1] += b0; c->st[2] += c0; c->st[3] += d; c->st[4] += e;
}

static void yl_sha1_init(YL_SHA1_CTX *c)
{
    c->st[0] = 0x67452301u; c->st[1] = 0xefcdab89u; c->st[2] = 0x98badcfeu;
    c->st[3] = 0x10325476u; c->st[4] = 0xc3d2e1f0u; c->count = 0u;
}

static void yl_sha1_update(YL_SHA1_CTX *c, const void *data, DWORD len)
{
    const BYTE *p = (const BYTE *)data;
    DWORD idx = c->count & 63u;
    c->count += len;
    while (len--) {
        c->buf[idx++] = *p++;
        if (idx == 64u) { yl_sha1_block(c, c->buf); idx = 0u; }
    }
}

static void yl_sha1_final(YL_SHA1_CTX *c, BYTE out[20])
{
    DWORD bits_lo = c->count << 3;
    DWORD bits_hi = c->count >> 29;
    BYTE pad = 0x80u, zero = 0u;
    yl_sha1_update(c, &pad, 1u);
    while ((c->count & 63u) != 56u) yl_sha1_update(c, &zero, 1u);
    BYTE lenb[8];
    lenb[0] = (BYTE)((bits_hi >> 24) & 0xffu);
    lenb[1] = (BYTE)((bits_hi >> 16) & 0xffu);
    lenb[2] = (BYTE)((bits_hi >> 8) & 0xffu);
    lenb[3] = (BYTE)(bits_hi & 0xffu);
    lenb[4] = (BYTE)((bits_lo >> 24) & 0xffu);
    lenb[5] = (BYTE)((bits_lo >> 16) & 0xffu);
    lenb[6] = (BYTE)((bits_lo >> 8) & 0xffu);
    lenb[7] = (BYTE)(bits_lo & 0xffu);
    yl_sha1_update(c, lenb, 8u);
    for (DWORD i = 0u; i < 5u; ++i) {
        out[i*4+0] = (BYTE)((c->st[i] >> 24) & 0xffu);
        out[i*4+1] = (BYTE)((c->st[i] >> 16) & 0xffu);
        out[i*4+2] = (BYTE)((c->st[i] >> 8) & 0xffu);
        out[i*4+3] = (BYTE)(c->st[i] & 0xffu);
    }
}

static void yl_pbkdf2_wpa2_pmk(const char *pass, DWORD pass_len,
                               const char *ssid, DWORD ssid_len, BYTE pmk[32])
{
    BYTE kpad[64], ipad[64], opad[64];
    yl_zero(kpad, 64u);
    if (pass_len > 64u) {
        YL_SHA1_CTX t; yl_sha1_init(&t); yl_sha1_update(&t, pass, pass_len); yl_sha1_final(&t, kpad);
    } else {
        yl_copy(kpad, pass, pass_len);
    }
    for (DWORD i = 0u; i < 64u; ++i) { ipad[i] = kpad[i] ^ 0x36u; opad[i] = kpad[i] ^ 0x5cu; }

    YL_SHA1_CTX base_in, base_out;
    yl_sha1_init(&base_in);  yl_sha1_update(&base_in,  ipad, 64u);
    yl_sha1_init(&base_out); yl_sha1_update(&base_out, opad, 64u);

    BYTE full[40];
    for (DWORD blk = 1u; blk <= 2u; ++blk) {
        BYTE be_i[4];
        be_i[0] = 0u; be_i[1] = 0u; be_i[2] = 0u; be_i[3] = (BYTE)blk;
        BYTE u[20], acc[20], inner[20];
        YL_SHA1_CTX ci, co;

        yl_copy(&ci, &base_in, sizeof(ci));
        yl_sha1_update(&ci, ssid, ssid_len);
        yl_sha1_update(&ci, be_i, 4u);
        yl_sha1_final(&ci, inner);
        yl_copy(&co, &base_out, sizeof(co));
        yl_sha1_update(&co, inner, 20u);
        yl_sha1_final(&co, u);
        yl_copy(acc, u, 20u);

        for (DWORD iter = 1u; iter < 4096u; ++iter) {
            yl_copy(&ci, &base_in, sizeof(ci));
            yl_sha1_update(&ci, u, 20u);
            yl_sha1_final(&ci, inner);
            yl_copy(&co, &base_out, sizeof(co));
            yl_sha1_update(&co, inner, 20u);
            yl_sha1_final(&co, u);
            for (DWORD k = 0u; k < 20u; ++k) acc[k] ^= u[k];
        }
        yl_copy(full + (blk - 1u) * 20u, acc, 20u);
    }
    yl_copy(pmk, full, 32u);
}

/* ============================================================================
 * 3. NT 4.0 FAT32 / FAT16 Direct Sector Engine
 * ============================================================================ */
#define YL_FLUSH_OK       0
#define YL_FLUSH_SKIPPED  1
#define YL_FLUSH_ERR     (-1)

typedef struct {
    DWORD slot, media_id, is_fat32, sec_per_clus, rsvd_secs, num_fats;
    DWORD fat_secs, root_ent_cnt, root_dir_secs, first_data_sec, root_clus, total_clus;
} YL_FAT_VOL;

typedef struct {
    DWORD found;
    BYTE  attr;
    DWORD first_clus;
    DWORD file_size;
    DWORD dir_lba;
    DWORD dir_off;
    BYTE  raw_83[11];
    char  name[128];
    WCHAR wname[260];
} YL_FAT_DIRENT;

#define YL_MAX_DIR_ITEMS 128u

static BYTE  g_fat_io_buf[sizeof(USB8089_RAW_IO_HDR) + 32768u];
static BYTE  g_fat_clus_buf[32768u];
static BYTE  g_fat_sec_buf[512u];
static DWORD g_fat_cached_lba  = 0xffffffffu;
static DWORD g_fat_active_mid  = 0u;

static WORD  yl_rd16(const BYTE *p) { return (WORD)(p[0] | ((WORD)p[1] << 8)); }
static DWORD yl_rd32(const BYTE *p) { return (DWORD)p[0] | ((DWORD)p[1] << 8) | ((DWORD)p[2] << 16) | ((DWORD)p[3] << 24); }
static void  yl_wr16(BYTE *p, WORD v) { p[0] = (BYTE)v; p[1] = (BYTE)(v >> 8); }
static void  yl_wr32(BYTE *p, DWORD v) { p[0] = (BYTE)v; p[1] = (BYTE)(v >> 8); p[2] = (BYTE)(v >> 16); p[3] = (BYTE)(v >> 24); }

static BOOL yl_raw_read_secs(HANDLE h_usb, DWORD slot, DWORD lba, DWORD count, void *out)
{
    USB8089_RAW_IO_HDR hdr;
    hdr.slot_index   = slot;
    hdr.use_raw_disk = 0u;
    hdr.start_lba    = lba;
    hdr.sector_count = count;
    hdr.media_id     = g_fat_active_mid;
    DWORD ret = 0u;
    return DeviceIoControl(h_usb, IOCTL_USB8089_RAW_READ, &hdr, sizeof(hdr),
                           out, count * 512u, &ret, 0) && ret == count * 512u;
}

static BOOL yl_raw_write_secs(HANDLE h_usb, DWORD slot, DWORD lba, DWORD count, const void *in_data)
{
    if (g_fat_active_mid == 0u)
        return 0u;
    g_fat_cached_lba = 0xffffffffu;
    USB8089_RAW_IO_HDR *hdr = (USB8089_RAW_IO_HDR *)g_fat_io_buf;
    hdr->slot_index   = slot;
    hdr->use_raw_disk = 0u;
    hdr->start_lba    = lba;
    hdr->sector_count = count;
    hdr->media_id     = g_fat_active_mid;
    yl_copy(g_fat_io_buf + sizeof(USB8089_RAW_IO_HDR), in_data, count * 512u);
    DWORD ret = 0u;
    BOOL ok = DeviceIoControl(h_usb, IOCTL_USB8089_RAW_WRITE,
                              g_fat_io_buf, sizeof(USB8089_RAW_IO_HDR) + count * 512u,
                              0, 0u, &ret, 0);
    g_fat_cached_lba = 0xffffffffu;
    return ok;
}

static BOOL yl_fat_mount_vol_bound(HANDLE h_usb, DWORD slot, DWORD bound_mid, YL_FAT_VOL *v)
{
    BYTE bpb[512];
    g_fat_cached_lba = 0xffffffffu;
    g_fat_active_mid = bound_mid;
    if (!yl_raw_read_secs(h_usb, slot, 0u, 1u, bpb)) return 0u;
    if (bpb[510] != 0x55u || bpb[511] != 0xAAu || yl_rd16(&bpb[11]) != 512u) return 0u;

    yl_zero(v, sizeof(*v));
    v->slot         = slot;
    v->media_id     = bound_mid;
    v->sec_per_clus = bpb[13];
    v->rsvd_secs    = yl_rd16(&bpb[14]);
    v->num_fats     = bpb[16];
    v->root_ent_cnt = yl_rd16(&bpb[17]);
    DWORD tot16     = yl_rd16(&bpb[19]);
    DWORD tot32     = yl_rd32(&bpb[32]);
    DWORD tot_sec   = tot16 ? tot16 : tot32;
    DWORD fsz16     = yl_rd16(&bpb[22]);
    DWORD fsz32     = yl_rd32(&bpb[36]);
    v->fat_secs     = fsz16 ? fsz16 : fsz32;
    if (!v->sec_per_clus || v->sec_per_clus > 64u || !v->num_fats || !v->fat_secs || !tot_sec)
        return 0u;

    v->root_dir_secs  = ((v->root_ent_cnt * 32u) + 511u) / 512u;
    DWORD meta_secs   = v->rsvd_secs + (v->num_fats * v->fat_secs) + v->root_dir_secs;
    if (tot_sec <= meta_secs) return 0u;
    v->first_data_sec = meta_secs;
    v->total_clus     = (tot_sec - v->first_data_sec) / v->sec_per_clus;
    v->is_fat32       = (fsz16 == 0u && fsz32 != 0u) ? 1u : 0u;
    v->root_clus      = v->is_fat32 ? yl_rd32(&bpb[44]) : 0u;
    g_fat_cached_lba  = 0xffffffffu;
    return 1u;
}

static BOOL yl_slot_is_fat32(HANDLE h_usb, const USB8089_SLOT_INFO *sl)
{
    (void)h_usb;
    if (!sl || !sl->dev_present || !sl->media_present) return 0u;
    return (sl->part_type == 0x0Bu || sl->part_type == 0x0Cu) ? 1u : 0u;
}

static int yl_flush_slot_volume(HANDLE h_usb, DWORD sl)
{
    static const char * const vols[3] = { "\\\\.\\S:", "\\\\.\\U:", "\\\\.\\V:" };
    if (sl >= 3u) return YL_FLUSH_ERR;
    USB8089_SLOT_INFO slots[USB8089_MAX_SLOTS];
    DWORD ret = 0u;
    yl_zero(slots, sizeof(slots));
    if (!DeviceIoControl(h_usb, IOCTL_USB8089_GET_SLOTS, 0, 0u, slots, sizeof(slots), &ret, 0) ||
        ret < sizeof(slots))
        return YL_FLUSH_ERR;
    if (!slots[sl].dev_present || !slots[sl].media_present || slots[sl].write_protected)
        return YL_FLUSH_SKIPPED;

    if (!yl_slot_is_fat32(h_usb, &slots[sl])) {
        HANDLE hv = CreateFileA(vols[sl], GENERIC_READ | GENERIC_WRITE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0u, 0);
        if (hv == INVALID_HANDLE_VALUE)
            return YL_FLUSH_ERR;
        BOOL fok = FlushFileBuffers(hv);
        CloseHandle(hv);
        if (!fok)
            return YL_FLUSH_ERR;
    }

    USB8089_FLUSH_REQ freq = { sl, slots[sl].media_id };
    if (!DeviceIoControl(h_usb, IOCTL_USB8089_FLUSH_SLOT, &freq, sizeof(freq), 0, 0u, &ret, 0))
        return YL_FLUSH_ERR;
    return YL_FLUSH_OK;
}

static DWORD yl_fat_clus_lba(const YL_FAT_VOL *v, DWORD clus)
{
    return v->first_data_sec + (clus - 2u) * v->sec_per_clus;
}

static BOOL yl_fat_next_clus(HANDLE h_usb, const YL_FAT_VOL *v, DWORD clus, DWORD *next_out)
{
    if (clus < 2u || clus >= v->total_clus + 2u) return 0u;
    DWORD fat_off = v->is_fat32 ? (clus * 4u) : (clus * 2u);
    DWORD lba     = v->rsvd_secs + (fat_off / 512u);
    DWORD ent_off = fat_off & 511u;
    if (g_fat_cached_lba != lba) {
        if (!yl_raw_read_secs(h_usb, v->slot, lba, 1u, g_fat_sec_buf)) return 0u;
        g_fat_cached_lba = lba;
    }
    if (v->is_fat32) {
        DWORD v32 = yl_rd32(&g_fat_sec_buf[ent_off]) & 0x0fffffffu;
        if (v32 == 0x0ffffff7u) return 0u;
        *next_out = v32;
        return 1u;
    }
    DWORD v16 = yl_rd16(&g_fat_sec_buf[ent_off]);
    if (v16 == 0xfff7u) return 0u;
    *next_out = (v16 >= 0xfff8u) ? 0x0fffffffu : v16;
    return 1u;
}

static BOOL yl_fat_set_clus(HANDLE h_usb, const YL_FAT_VOL *v, DWORD clus, DWORD val, BOOL *unrec_out)
{
    if (unrec_out) *unrec_out = 0u;
    if (clus < 2u || clus >= v->total_clus + 2u) return 0u;
    DWORD fat_off = v->is_fat32 ? (clus * 4u) : (clus * 2u);
    DWORD sec_idx = fat_off / 512u;
    DWORD ent_off = fat_off & 511u;
    BYTE orig_sec[512], new_sec[512];
    if (!yl_raw_read_secs(h_usb, v->slot, v->rsvd_secs + sec_idx, 1u, orig_sec))
        return 0u;
    DWORD orig_val = v->is_fat32 ? (yl_rd32(&orig_sec[ent_off]) & 0x0fffffffu) : (DWORD)yl_rd16(&orig_sec[ent_off]);
    yl_copy(new_sec, orig_sec, 512u);
    if (v->is_fat32) {
        DWORD hi = yl_rd32(&new_sec[ent_off]) & 0xf0000000u;
        yl_wr32(&new_sec[ent_off], hi | (val & 0x0fffffffu));
    } else {
        yl_wr16(&new_sec[ent_off], (WORD)(val & 0xffffu));
    }

    for (DWORD f = 0u; f < v->num_fats; ++f) {
        DWORD mirror_lba = v->rsvd_secs + f * v->fat_secs + sec_idx;
        if (!yl_raw_write_secs(h_usb, v->slot, mirror_lba, 1u, new_sec)) {
            for (DWORD m = 0u; m <= f && m < v->num_fats; ++m) {
                DWORD mlba = v->rsvd_secs + m * v->fat_secs + sec_idx;
                BYTE cur_m[512];
                BOOL need_fix = 1u;
                if (yl_raw_read_secs(h_usb, v->slot, mlba, 1u, cur_m)) {
                    DWORD got = v->is_fat32 ? (yl_rd32(&cur_m[ent_off]) & 0x0fffffffu) : (DWORD)yl_rd16(&cur_m[ent_off]);
                    if (got == orig_val) need_fix = 0u;
                }
                if (need_fix) (void)yl_raw_write_secs(h_usb, v->slot, mlba, 1u, orig_sec);
            }
            if (unrec_out) *unrec_out = 1u;
            g_fat_cached_lba = 0xffffffffu;
            return 0u;
        }
    }
    g_fat_cached_lba = 0xffffffffu;
    return 1u;
}

static DWORD yl_fat_alloc_clus(HANDLE h_usb, const YL_FAT_VOL *v, DWORD hint_after, BOOL *unrec_out)
{
    if (unrec_out) *unrec_out = 0u;
    DWORD max_c = v->total_clus + 2u;
    DWORD start = (hint_after >= 2u && hint_after + 1u < max_c) ? (hint_after + 1u) : 2u;
    for (DWORD pass = 0u; pass < 2u; ++pass) {
        DWORD c_beg = (pass == 0u) ? start : 2u;
        DWORD c_end = (pass == 0u) ? max_c : start;
        for (DWORD c = c_beg; c < c_end; ++c) {
            DWORD cur_val = 1u;
            if (!yl_fat_next_clus(h_usb, v, c, &cur_val)) return 0u;
            if (cur_val == 0u) {
                BOOL unrec = 0u;
                if (yl_fat_set_clus(h_usb, v, c, 0x0fffffffu, &unrec)) return c;
                if (unrec_out) *unrec_out = unrec;
                return 0u;
            }
        }
    }
    return 0u;
}

static BOOL yl_fat_free_chain(HANDLE h_usb, const YL_FAT_VOL *v, DWORD start_clus)
{
    if (start_clus < 2u || start_clus >= 0x0ffffff8u) return 1u;
    DWORD c = start_clus, guard = 0u;
    BOOL all_ok = 1u;
    while (c >= 2u && c < 0x0ffffff8u) {
        if (guard++ > v->total_clus) { all_ok = 0u; break; }
        DWORD nxt = 0x0fffffffu;
        BOOL rd_ok = yl_fat_next_clus(h_usb, v, c, &nxt);
        BOOL unrec = 0u;
        if (!yl_fat_set_clus(h_usb, v, c, 0u, &unrec) || unrec) all_ok = 0u;
        if (!rd_ok) { all_ok = 0u; break; }
        if (nxt == 0u || nxt >= 0x0ffffff8u) break;
        c = nxt;
    }
    return all_ok;
}

static BYTE yl_fat_lfn_chk(const BYTE s11[11])
{
    BYTE sum = 0u;
    for (DWORD i = 0u; i < 11u; ++i)
        sum = (BYTE)(((sum & 1u) ? 0x80u : 0x00u) + (sum >> 1) + s11[i]);
    return sum;
}

static void yl_fmt_short_name(const BYTE *de, char *out)
{
    DWORD p = 0u;
    for (DWORD i = 0u; i < 8u && de[i] != ' '; ++i) {
        char c = (char)de[i];
        if (i == 0u && (BYTE)c == 0x05u) c = (char)0xE5;
        out[p++] = c;
    }
    if (de[8] != ' ') {
        out[p++] = '.';
        for (DWORD i = 8u; i < 11u && de[i] != ' '; ++i)
            out[p++] = (char)de[i];
    }
    out[p] = 0;
}

static BOOL yl_weq_ci_backend(const WCHAR *a, const WCHAR *b)
{
    if (!a || !b) return 0u;
    while (*a && *b) {
        WCHAR ca = *a++, cb = *b++;
        if (ca >= 'a' && ca <= 'z') ca = (WCHAR)(ca - 32u);
        if (cb >= 'a' && cb <= 'z') cb = (WCHAR)(cb - 32u);
        if (ca != cb) return 0u;
    }
    return (*a == 0u && *b == 0u) ? 1u : 0u;
}

static void yl_decode_short_to_w(const char *sname, WCHAR *wout, DWORD wcap)
{
    if (!wout || wcap == 0u) return;
    wout[0] = 0u;
    int has_hi = 0;
    for (DWORD i = 0u; sname[i]; ++i) {
        if ((BYTE)sname[i] >= 0x80u) { has_hi = 1; break; }
    }
    if (has_hi) {
        /* ZH-R5: decode OEM/CP936 short name bytes instead of zero-extending to Latin-1 */
        int n = MultiByteToWideChar(1u /* CP_OEMCP */, 0u, sname, -1, wout, (int)wcap);
        if (n <= 0) n = MultiByteToWideChar(936u, 0u, sname, -1, wout, (int)wcap);
        if (n > 0) { wout[wcap - 1u] = 0u; return; }
    }
    DWORD wi = 0u;
    while (sname[wi] && wi + 1u < wcap) { wout[wi] = (WCHAR)(BYTE)sname[wi]; wi++; }
    wout[wi] = 0u;
}

static int yl_fat_scan_dir_ex(HANDLE h_usb, const YL_FAT_VOL *v, DWORD dir_clus,
                              const char *match_name, const WCHAR *match_wname, const BYTE *match_raw83,
                              YL_FAT_DIRENT *list_out, DWORD max_items, DWORD *cnt_out,
                              YL_FAT_DIRENT *single_out)
{
    WCHAR lfn_w[264];
    char  lfn[264];
    yl_zero(lfn_w, sizeof(lfn_w));
    yl_zero(lfn, sizeof(lfn));
    BOOL  lfn_valid = 0u;
    DWORD lfn_expect_ord = 0u;
    BYTE  lfn_chk = 0u;
    DWORD cur_c = dir_clus, root16_idx = 0u, guard = 0u, count = 0u;
    if (cnt_out) *cnt_out = 0u;

    for (;;) {
        DWORD lba = 0u, secs = 0u;
        if (!v->is_fat32 && dir_clus == 0u) {
            if (root16_idx >= v->root_dir_secs) break;
            lba = v->rsvd_secs + v->num_fats * v->fat_secs + root16_idx++;
            secs = 1u;
        } else {
            if (cur_c < 2u || cur_c >= 0x0ffffff8u) break;
            if (guard++ > v->total_clus) return -1;
            lba = yl_fat_clus_lba(v, cur_c);
            secs = v->sec_per_clus;
        }
        if (!yl_raw_read_secs(h_usb, v->slot, lba, secs, g_fat_clus_buf))
            return -1;

        for (DWORD off = 0u; off < secs * 512u; off += 32u) {
            const BYTE *de = &g_fat_clus_buf[off];
            if (de[0] == 0x00u) { if (cnt_out) *cnt_out = count; return 0; }
            if (de[0] == 0xE5u) { lfn_valid = 0u; continue; }
            if (de[11] == 0x0Fu) {
                DWORD ord = de[0] & 0x1fu;
                if (de[26] != 0u || de[27] != 0u || ord < 1u || ord > 20u) { lfn_valid = 0u; continue; }
                if (de[0] & 0x40u) {
                    yl_zero(lfn_w, sizeof(lfn_w));
                    yl_zero(lfn, sizeof(lfn));
                    lfn_valid = 1u; lfn_expect_ord = ord; lfn_chk = de[13];
                } else if (!lfn_valid || ord != lfn_expect_ord || de[13] != lfn_chk) {
                    lfn_valid = 0u; continue;
                }
                static const BYTE offs[13] = { 1,3,5,7,9, 14,16,18,20,22,24, 28,30 };
                DWORD base_idx = (ord - 1u) * 13u;
                for (DWORD k = 0u; k < 13u && base_idx + k < 259u; ++k) {
                    WORD wc = yl_rd16(&de[offs[k]]);
                    if (wc == 0x0000u || wc == 0xffffu) {
                        lfn_w[base_idx + k] = 0u;
                        lfn[base_idx + k] = 0;
                        break;
                    }
                    lfn_w[base_idx + k] = (WCHAR)wc;
                    lfn[base_idx + k] = (wc < 128u) ? (char)wc : '?';
                }
                lfn_expect_ord = ord - 1u;
                continue;
            }
            if (de[11] & 0x08u) { lfn_valid = 0u; continue; }

            char sname[16];
            yl_fmt_short_name(de, sname);
            BOOL use_lfn = (lfn_valid && lfn_expect_ord == 0u &&
                            yl_fat_lfn_chk(de) == lfn_chk && lfn_w[0] != 0u) ? 1u : 0u;
            const char *disp = use_lfn ? lfn : sname;
            WCHAR wdisp[260];
            if (use_lfn) {
                DWORD wi = 0u;
                while (lfn_w[wi] && wi < 258u) { wdisp[wi] = lfn_w[wi]; wi++; }
                wdisp[wi] = 0u;
            } else {
                yl_decode_short_to_w(sname, wdisp, 260u);
            }
            lfn_valid = 0u;

            if (wdisp[0] == '.' && wdisp[1] == 0u) continue;

            DWORD fclus = ((DWORD)yl_rd16(&de[20]) << 16) | yl_rd16(&de[26]);
            if (!v->is_fat32) fclus &= 0xffffu;
            if ((de[11] & 0x10u) && fclus == 0u && v->is_fat32)
                fclus = v->root_clus;
            DWORD fsize = yl_rd32(&de[28]);

            if (list_out && count < max_items) {
                YL_FAT_DIRENT *it = &list_out[count++];
                yl_zero(it, sizeof(*it));
                it->found      = 1u;
                it->attr       = de[11];
                it->first_clus = fclus;
                it->file_size  = fsize;
                it->dir_lba    = lba + (off / 512u);
                it->dir_off    = off & 511u;
                yl_copy(it->raw_83, de, 11u);
                DWORD ni = 0u;
                while (disp[ni] && ni < 126u) { it->name[ni] = disp[ni]; ni++; }
                it->name[ni] = 0;
                DWORD wi = 0u;
                while (wdisp[wi] && wi < 258u) { it->wname[wi] = wdisp[wi]; wi++; }
                it->wname[wi] = 0u;
            }

            BOOL hit = 0u;
            if (match_raw83) {
                hit = 1u;
                for (DWORD k = 0u; k < 11u; ++k) if (de[k] != match_raw83[k]) { hit = 0u; break; }
            } else if (match_wname) {
                hit = yl_weq_ci_backend(wdisp, match_wname);
            } else if (match_name && (c_streq_i(disp, match_name) || c_streq_i(sname, match_name))) {
                hit = 1u;
            }
            if (hit) {
                if (single_out) {
                    single_out->found      = 1u;
                    single_out->attr       = de[11];
                    single_out->first_clus = fclus;
                    single_out->file_size  = fsize;
                    single_out->dir_lba    = lba + (off / 512u);
                    single_out->dir_off    = off & 511u;
                    yl_copy(single_out->raw_83, de, 11u);
                    DWORD ni = 0u;
                    while (disp[ni] && ni < 126u) { single_out->name[ni] = disp[ni]; ni++; }
                    single_out->name[ni] = 0;
                    DWORD wi = 0u;
                    while (wdisp[wi] && wi < 258u) { single_out->wname[wi] = wdisp[wi]; wi++; }
                    single_out->wname[wi] = 0u;
                }
                if (cnt_out) *cnt_out = count;
                return 1;
            }
        }
        if (v->is_fat32 || dir_clus != 0u) {
            DWORD nxt = 0u;
            if (!yl_fat_next_clus(h_usb, v, cur_c, &nxt)) return -1;
            cur_c = nxt;
        }
    }
    if (cnt_out) *cnt_out = count;
    return 0;
}

static int yl_fat_scan_dir(HANDLE h_usb, const YL_FAT_VOL *v, DWORD dir_clus,
                           const char *match_name, const BYTE *match_raw83,
                           YL_FAT_DIRENT *list_out, DWORD max_items, DWORD *cnt_out,
                           YL_FAT_DIRENT *single_out)
{
    return yl_fat_scan_dir_ex(h_usb, v, dir_clus, match_name, (const WCHAR *)0, match_raw83,
                              list_out, max_items, cnt_out, single_out);
}

static BOOL yl_is_valid_83_ch(BYTE c)
{
    if (c <= 0x20u || c >= 0x7fu) return 0u;
    switch (c) {
    case '"': case '*': case '+': case ',': case '.': case '/': case ':':
    case ';': case '<': case '=': case '>': case '?': case '[': case '\\':
    case ']': case '|':
        return 0u;
    default:
        return 1u;
    }
}

static BOOL yl_dirent_matches(const YL_FAT_VOL *v, const BYTE *de, const BYTE exp83[11], DWORD nclus, DWORD fsz)
{
    if (de[0] == 0x00u || de[0] == 0xE5u) return 0u;
    for (DWORD k = 0u; k < 11u; ++k) if (de[k] != exp83[k]) return 0u;
    DWORD dc = ((DWORD)yl_rd16(&de[20]) << 16) | yl_rd16(&de[26]);
    if (!v->is_fat32) dc &= 0xffffu;
    return (dc == nclus && yl_rd32(&de[28]) == fsz) ? 1u : 0u;
}

#ifndef CREATE_NEW
#define CREATE_NEW         1u
#endif

#define YL_FAT_ERR_EXISTS  (-11)
#define YL_FAT_ERR_UNKNOWN (-12)
#define YL_FAT_ERR_CHANGED (-13)

typedef struct {
    BOOL  valid;
    DWORD slot;
    DWORD media_id;
    DWORD dir_clus;
    DWORD dir_lba;
    DWORD dir_off;
    DWORD first_clus;
    DWORD file_size;
    BYTE  attr;
    BYTE  raw_83[11];
} YL_FAT_OVERWRITE_TOKEN;

typedef struct {
    BOOL  valid;
    BOOL  has_stat;
    DWORD slot;
    DWORD media_id;
    DWORD attr;
    DWORD size_hi;
    DWORD size_lo;
    DWORD mtime_lo;
    DWORD mtime_hi;
} YL_FAT16_OVERWRITE_TOKEN;

/* Browsed removable directory snapshot bound to a non-zero media_id and full path from root */
typedef struct {
    DWORD media_id;
    DWORD dir_clus;
    WCHAR dir_path[260];
} YL_FAT_BROWSE_CTX;

typedef struct {
    BOOL  valid;
    BOOL  has_find;
    DWORD attr;
    DWORD size_hi;
    DWORD size_lo;
    DWORD mtime_lo;
    DWORD mtime_hi;
    DWORD ctime_lo;
    DWORD ctime_hi;
} YL_LOCAL_OVERWRITE_TOKEN;

static BOOL yl_stat_path_w(const WCHAR *path, YL_LOCAL_OVERWRITE_TOKEN *out)
{
    yl_zero(out, sizeof(*out));
    if (!path || path[0] == 0u) return 0u;
    WIN32_FIND_DATAW fd;
    yl_zero(&fd, sizeof(fd));
    HANDLE hf = FindFirstFileW(path, &fd);
    if (hf != INVALID_HANDLE_VALUE) {
        FindClose(hf);
        out->valid    = 1u;
        out->has_find = 1u;
        out->attr     = fd.dwFileAttributes;
        out->size_hi  = fd.nFileSizeHigh;
        out->size_lo  = fd.nFileSizeLow;
        out->mtime_lo = fd.ftLastWriteTime[0];
        out->mtime_hi = fd.ftLastWriteTime[1];
        out->ctime_lo = fd.ftCreationTime[0];
        out->ctime_hi = fd.ftCreationTime[1];
        return 1u;
    }
    DWORD attr = GetFileAttributesW(path);
    if (attr != 0xFFFFFFFFu) {
        out->valid    = 1u;
        out->has_find = 0u;
        out->attr     = attr;
        return 1u;
    }
    return 0u;
}

static BOOL yl_local_tok_matches(const YL_LOCAL_OVERWRITE_TOKEN *a, const YL_LOCAL_OVERWRITE_TOKEN *b)
{
    /* Refuse degraded attribute-only comparison: require full FindFirstFileW size & timestamps */
    if (!a || !b || !a->valid || !b->valid || !a->has_find || !b->has_find) return 0u;
    if (a->attr != b->attr) return 0u;
    if (a->size_hi != b->size_hi || a->size_lo != b->size_lo) return 0u;
    if (a->mtime_lo != b->mtime_lo || a->mtime_hi != b->mtime_hi) return 0u;
    if (a->ctime_lo != b->ctime_lo || a->ctime_hi != b->ctime_hi) return 0u;
    return 1u;
}

static void yl_vol_unlock_slot(HANDLE h_usb, DWORD slot);
static BOOL yl_query_slot_media_id(HANDLE h_usb, DWORD slot, DWORD *out_mid);

/* Re-resolves a browsed relative directory path (e.g. u"" or u"\\SUB1\\SUB2") from the mounted
 * volume root, proving every segment still exists with ATTR_DIRECTORY (0x10) — never a regular file! */
static BOOL yl_fat_resolve_dir_path(HANDLE h_usb, const YL_FAT_VOL *v, const WCHAR *rel_path, DWORD *out_clus)
{
    if (!v || !out_clus) return 0u;
    DWORD cur_clus = v->is_fat32 ? v->root_clus : 0u;
    if (v->is_fat32 && cur_clus < 2u) return 0u;

    if (!rel_path || rel_path[0] == 0u) {
        *out_clus = cur_clus;
        return 1u;
    }

    DWORD i = 0u;
    while (rel_path[i] != 0u) {
        while (rel_path[i] == '\\' || rel_path[i] == '/') i++;
        if (rel_path[i] == 0u) break;

        WCHAR seg[260];
        DWORD sl = 0u;
        while (rel_path[i] != 0u && rel_path[i] != '\\' && rel_path[i] != '/') {
            if (sl >= 255u) return 0u;
            seg[sl++] = rel_path[i++];
        }
        seg[sl] = 0u;
        if ((sl == 1u && seg[0] == '.') || (sl == 2u && seg[0] == '.' && seg[1] == '.')) {
            return 0u;
        }

        YL_FAT_DIRENT de;
        yl_zero(&de, sizeof(de));
        int sr = yl_fat_scan_dir_ex(h_usb, v, cur_clus, 0, seg, 0, 0, 0u, 0, &de);
        if (sr != 1 || (de.attr & 0x10u) == 0u || de.first_clus < 2u) {
            return 0u;
        }
        cur_clus = de.first_clus;
    }
    *out_clus = cur_clus;
    return 1u;
}

static HANDLE yl_create_unique_sibling_tmp(const WCHAR *loc_path, WCHAR tmp_out[260])
{
    tmp_out[0] = 0u;
    if (!loc_path || loc_path[0] == 0u) return INVALID_HANDLE_VALUE;
    DWORD lp_len = 0u;
    DWORD dir_pfx = 0u;
    while (loc_path[lp_len] != 0u) {
        if (lp_len >= 259u) return INVALID_HANDLE_VALUE;
        if (loc_path[lp_len] == '\\' || loc_path[lp_len] == '/') {
            dir_pfx = lp_len + 1u;
        }
        lp_len++;
    }
    if (lp_len == 0u || dir_pfx == lp_len) return INVALID_HANDLE_VALUE;

    /* Normal directory depth: <parent>\~YLT0001.TMP .. ~YLT9999.TMP.
     * Near-MAX_PATH directory depth (>=248 chars): <parent>\~1 .. ~9 so all <259 paths work. */
    BOOL compact = (dir_pfx + 12u >= 260u) ? 1u : 0u;
    if (compact && dir_pfx + 2u >= 260u) return INVALID_HANDLE_VALUE;
    DWORD max_seq = compact ? 9u : 9999u;

    for (DWORD seq = 1u; seq <= max_seq; ++seq) {
        for (DWORD i = 0u; i < dir_pfx; ++i) tmp_out[i] = loc_path[i];
        DWORD p = dir_pfx;
        if (compact) {
            tmp_out[p++] = '~';
            tmp_out[p++] = (WCHAR)('0' + seq);
            tmp_out[p]   = 0u;
        } else {
            tmp_out[p++] = '~';
            tmp_out[p++] = 'Y';
            tmp_out[p++] = 'L';
            tmp_out[p++] = 'T';
            tmp_out[p++] = (WCHAR)('0' + ((seq / 1000u) % 10u));
            tmp_out[p++] = (WCHAR)('0' + ((seq / 100u) % 10u));
            tmp_out[p++] = (WCHAR)('0' + ((seq / 10u) % 10u));
            tmp_out[p++] = (WCHAR)('0' + (seq % 10u));
            tmp_out[p++] = '.';
            tmp_out[p++] = 'T';
            tmp_out[p++] = 'M';
            tmp_out[p++] = 'P';
            tmp_out[p]   = 0u;
        }
        HANDLE hf = CreateFileW(tmp_out, GENERIC_WRITE, 0u, 0, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, 0);
        if (hf != INVALID_HANDLE_VALUE) {
            return hf;
        }
        DWORD le = GetLastError();
        if (le != 80u /* ERROR_FILE_EXISTS */ && le != 183u /* ERROR_ALREADY_EXISTS */) {
            tmp_out[0] = 0u;
            return INVALID_HANDLE_VALUE;
        }
    }
    tmp_out[0] = 0u;
    return INVALID_HANDLE_VALUE;
}

static int yl_fat_pull_entry(HANDLE h_usb, DWORD slot, const YL_FAT_BROWSE_CTX *bctx,
                             const YL_FAT_DIRENT *ent, const WCHAR *loc_path,
                             BOOL allow_overwrite, YL_LOCAL_OVERWRITE_TOKEN *io_tok)
{
    if (!bctx || bctx->media_id == 0u) return YL_FAT_ERR_CHANGED;
    if (!ent || ent->wname[0] == 0u || (ent->attr & 0x10u) || !loc_path || loc_path[0] == 0u) return -2;

    /* ZH-R2/ZH-R5: Verify source media_id, parent directory path/cluster, and live source entry
     * on BOTH first call (before overwrite prompt) AND confirmed second call! */
    DWORD mid = 0u;
    if (!yl_query_slot_media_id(h_usb, slot, &mid) || mid != bctx->media_id) {
        return YL_FAT_ERR_CHANGED;
    }

    YL_FAT_VOL v;
    if (!yl_fat_mount_vol_bound(h_usb, slot, mid, &v)) return -1;

    DWORD resolved_dir = 0u;
    if (!yl_fat_resolve_dir_path(h_usb, &v, bctx->dir_path, &resolved_dir)) {
        return YL_FAT_ERR_CHANGED;
    }
    DWORD exp_dir = v.is_fat32 ? ((bctx->dir_clus >= 2u) ? bctx->dir_clus : v.root_clus) : bctx->dir_clus;
    if (resolved_dir != exp_dir) {
        return YL_FAT_ERR_CHANGED;
    }

    YL_FAT_DIRENT live_ent;
    yl_zero(&live_ent, sizeof(live_ent));
    int sr = yl_fat_scan_dir_ex(h_usb, &v, resolved_dir, 0, ent->wname, 0, 0, 0u, 0, &live_ent);
    if (sr != 1 || (live_ent.attr & 0x10u) != 0u ||
        live_ent.attr != ent->attr ||
        live_ent.first_clus != ent->first_clus ||
        live_ent.file_size != ent->file_size ||
        live_ent.dir_lba != ent->dir_lba ||
        live_ent.dir_off != ent->dir_off) {
        return YL_FAT_ERR_CHANGED;
    }
    for (DWORD k = 0u; k < 11u; ++k) {
        if (live_ent.raw_83[k] != ent->raw_83[k]) return YL_FAT_ERR_CHANGED;
    }

    YL_LOCAL_OVERWRITE_TOKEN cur_tok;
    BOOL dst_exists = yl_stat_path_w(loc_path, &cur_tok);
    if (!allow_overwrite) {
        if (dst_exists) {
            if (cur_tok.attr & FILE_ATTRIBUTE_DIRECTORY) return -2;
            if (!cur_tok.has_find) return -5; /* refuse degraded overwrite token without full metadata */
            if (io_tok) yl_copy(io_tok, &cur_tok, sizeof(cur_tok));
            return YL_FAT_ERR_EXISTS;
        }
    } else {
        if (!io_tok || !io_tok->valid || !io_tok->has_find || !dst_exists) return YL_FAT_ERR_CHANGED;
        if (cur_tok.attr & FILE_ATTRIBUTE_DIRECTORY) return -2;
        if (!yl_local_tok_matches(io_tok, &cur_tok)) return YL_FAT_ERR_CHANGED;
    }

    /* ZH-R5: Unique sibling temp file with CREATE_NEW — never touches pre-existing .yltmp/.TMP files */
    WCHAR tmp_path[260];
    HANDLE hf = yl_create_unique_sibling_tmp(loc_path, tmp_path);
    if (hf == INVALID_HANDLE_VALUE) return -2;

    DWORD rem = live_ent.file_size, clus = live_ent.first_clus;
    DWORD clus_bytes = v.sec_per_clus * 512u, guard = 0u;
    while (rem > 0u) {
        if (clus < 2u || clus >= 0x0ffffff8u || guard++ > v.total_clus) {
            CloseHandle(hf);
            (void)DeleteFileW(tmp_path);
            return -3;
        }
        if (!yl_raw_read_secs(h_usb, slot, yl_fat_clus_lba(&v, clus), v.sec_per_clus, g_fat_clus_buf)) {
            CloseHandle(hf);
            (void)DeleteFileW(tmp_path);
            return -4;
        }
        DWORD chunk = (rem > clus_bytes) ? clus_bytes : rem;
        DWORD wr = 0u;
        if (!WriteFile(hf, g_fat_clus_buf, chunk, &wr, 0) || wr != chunk) {
            CloseHandle(hf);
            (void)DeleteFileW(tmp_path);
            return -5;
        }
        rem -= chunk;
        if (rem > 0u && !yl_fat_next_clus(h_usb, &v, clus, &clus)) {
            CloseHandle(hf);
            (void)DeleteFileW(tmp_path);
            return -4;
        }
    }
    if (!FlushFileBuffers(hf)) {
        CloseHandle(hf);
        (void)DeleteFileW(tmp_path);
        return -5;
    }
    if (!CloseHandle(hf)) {
        (void)DeleteFileW(tmp_path);
        return -5;
    }

    /* Confirm source media did not change mid-stream before publishing to local target */
    g_fat_active_mid = 0u;
    DWORD mid_end = 0u;
    if (!yl_query_slot_media_id(h_usb, slot, &mid_end) || mid_end != mid) {
        (void)DeleteFileW(tmp_path);
        return YL_FAT_ERR_CHANGED;
    }

    if (!allow_overwrite) {
        /* Publish WITHOUT MOVEFILE_REPLACE_EXISTING so concurrent creation of loc_path cannot be clobbered */
        if (!MoveFileExW(tmp_path, loc_path, 0u)) {
            DWORD le = GetLastError();
            (void)DeleteFileW(tmp_path);
            if (le == 80u || le == 183u || yl_stat_path_w(loc_path, &cur_tok)) {
                if (yl_stat_path_w(loc_path, &cur_tok) && cur_tok.has_find && io_tok) {
                    yl_copy(io_tok, &cur_tok, sizeof(cur_tok));
                }
                return YL_FAT_ERR_EXISTS;
            }
            return -5;
        }
        return 0;
    }

    /* Re-verify confirmed local destination identity right before replacement */
    if (!yl_stat_path_w(loc_path, &cur_tok) || !yl_local_tok_matches(io_tok, &cur_tok)) {
        (void)DeleteFileW(tmp_path);
        return YL_FAT_ERR_CHANGED;
    }
    if (!MoveFileExW(tmp_path, loc_path, 0x00000001u /* MOVEFILE_REPLACE_EXISTING */)) {
        (void)DeleteFileW(tmp_path);
        return -5;
    }
    return 0;
}

static void yl_vol_unlock_slot(HANDLE h_usb, DWORD slot)
{
    DWORD ret = 0u;
    g_fat_active_mid = 0u;
    (void)DeviceIoControl(h_usb, IOCTL_USB8089_VOL_UNLOCK, &slot, 4u, 0, 0u, &ret, 0);
}

static BOOL yl_is_pure_83_w(const WCHAR *w, DWORD wlen)
{
    if (wlen == 0u || wlen > 12u) return 0u;
    DWORD dot_pos = 0xFFFFFFFFu;
    for (DWORD i = 0u; i < wlen; ++i) {
        if (w[i] >= 0x80u) return 0u;
        BYTE c = (BYTE)w[i];
        if (c == '.') {
            if (dot_pos != 0xFFFFFFFFu || i == 0u || i > 8u) return 0u;
            dot_pos = i;
            continue;
        }
        if (c >= 'a' && c <= 'z') return 0u; /* preserve case via LFN */
        if (!yl_is_valid_83_ch(c)) return 0u;
    }
    if (dot_pos == 0xFFFFFFFFu) return (wlen <= 8u) ? 1u : 0u;
    DWORD ext_len = wlen - dot_pos - 1u;
    return (ext_len >= 1u && ext_len <= 3u) ? 1u : 0u;
}

static BOOL yl_make_unique_83_name(HANDLE h_usb, const YL_FAT_VOL *v, DWORD dir_clus,
                                   const WCHAR *leaf_w, DWORD wlen, BYTE out11[11])
{
    BYTE base[8], ext[3];
    DWORD bi = 0u, ei = 0u;
    DWORD dot_pos = 0xFFFFFFFFu;
    for (DWORD i = 0u; i < wlen; ++i) if (leaf_w[i] == '.') dot_pos = i;
    for (DWORD i = 0u; i < wlen && i != dot_pos && bi < 8u; ++i) {
        if (leaf_w[i] < 0x80u) {
            BYTE c = (BYTE)c_toup((char)leaf_w[i]);
            if (yl_is_valid_83_ch(c)) base[bi++] = c;
        }
    }
    if (bi == 0u) { base[0] = 'F'; base[1] = 'I'; base[2] = 'L'; base[3] = 'E'; bi = 4u; }
    if (dot_pos != 0xFFFFFFFFu) {
        for (DWORD i = dot_pos + 1u; i < wlen && ei < 3u; ++i) {
            if (leaf_w[i] < 0x80u) {
                BYTE c = (BYTE)c_toup((char)leaf_w[i]);
                if (yl_is_valid_83_ch(c)) ext[ei++] = c;
            }
        }
    }

    /* Try plain 8.3 first if pure 8.3 */
    if (yl_is_pure_83_w(leaf_w, wlen)) {
        for (DWORD k = 0u; k < 11u; ++k) out11[k] = ' ';
        for (DWORD k = 0u; k < bi; ++k) out11[k] = base[k];
        for (DWORD k = 0u; k < ei; ++k) out11[8u + k] = ext[k];
        if (yl_fat_scan_dir_ex(h_usb, v, dir_clus, 0, 0, out11, 0, 0u, 0, 0) == 0) return 1u;
    }

    /* Generate collision-free ~1..~9999 numeric-tail 8.3 alias (ZH-R2) */
    for (DWORD seq = 1u; seq <= 9999u; ++seq) {
        char tail[8];
        DWORD tl = 0u, tmp = seq;
        tail[tl++] = '~';
        char rev[8]; DWORD rl = 0u;
        while (tmp > 0u) { rev[rl++] = (char)('0' + (tmp % 10u)); tmp /= 10u; }
        while (rl > 0u) tail[tl++] = rev[--rl];
        DWORD pfx = 8u - tl;
        if (pfx > bi) pfx = bi;
        for (DWORD k = 0u; k < 11u; ++k) out11[k] = ' ';
        for (DWORD k = 0u; k < pfx; ++k) out11[k] = base[k];
        for (DWORD k = 0u; k < tl; ++k) out11[pfx + k] = (BYTE)tail[k];
        for (DWORD k = 0u; k < ei; ++k) out11[8u + k] = ext[k];
        int sr = yl_fat_scan_dir_ex(h_usb, v, dir_clus, 0, 0, out11, 0, 0u, 0, 0);
        if (sr == 0) return 1u;
        if (sr < 0) return 0u;
    }
    return 0u;
}

static BOOL yl_query_slot_media_id(HANDLE h_usb, DWORD slot, DWORD *out_mid)
{
    if (out_mid) *out_mid = 0u;
    if (h_usb == INVALID_HANDLE_VALUE || slot >= USB8089_MAX_SLOTS || !out_mid) return 0u;
    USB8089_SLOT_INFO slots[USB8089_MAX_SLOTS];
    DWORD ret = 0u;
    yl_zero(slots, sizeof(slots));
    if (DeviceIoControl(h_usb, IOCTL_USB8089_GET_SLOTS, 0, 0u, slots, sizeof(slots), &ret, 0) &&
        ret >= sizeof(slots)) {
        if (!slots[slot].dev_present || !slots[slot].media_present || slots[slot].media_id == 0u)
            return 0u;
        *out_mid = slots[slot].media_id;
        return 1u;
    }
    DWORD mid = 0u;
    USB8089_VOL_LOCK_REQ lreq = { slot, 5000u };
    if (DeviceIoControl(h_usb, IOCTL_USB8089_VOL_LOCK, &lreq, sizeof(lreq), &mid, sizeof(mid), &ret, 0) &&
        ret >= 4u && mid != 0u) {
        yl_vol_unlock_slot(h_usb, slot);
        *out_mid = mid;
        return 1u;
    }
    return 0u;
}

/* ZH-R2: Media-ID, parent-directory & target-file-bound FAT16 push helper (no degraded stat fallback) */
static int yl_fat16_push_file_w(HANDLE h_usb, DWORD slot, const YL_FAT_BROWSE_CTX *bctx,
                                const WCHAR *src, const WCHAR *dst16,
                                BOOL allow_overwrite, YL_FAT16_OVERWRITE_TOKEN *io_tok)
{
    if (h_usb == INVALID_HANDLE_VALUE || !src || !dst16) return -1;
    if (!bctx || bctx->media_id == 0u) return YL_FAT_ERR_CHANGED;
    DWORD mid = 0u;
    if (!yl_query_slot_media_id(h_usb, slot, &mid)) return -2;
    if (mid != bctx->media_id) return YL_FAT_ERR_CHANGED;

    /* Verify browsed directory path & cluster on the live FAT16 volume as well */
    YL_FAT_VOL v16;
    if (yl_fat_mount_vol_bound(h_usb, slot, mid, &v16) && !v16.is_fat32) {
        DWORD resolved_dir = 0u;
        BOOL dir_ok = yl_fat_resolve_dir_path(h_usb, &v16, bctx->dir_path, &resolved_dir);
        g_fat_active_mid = 0u;
        if (!dir_ok || resolved_dir != bctx->dir_clus) {
            return YL_FAT_ERR_CHANGED;
        }
    } else {
        g_fat_active_mid = 0u;
    }

    /* If dst16 targets a subdirectory (e.g. S:\SUB\FILE.TXT), confirm parent is still a directory */
    DWORD last_sep = 0u;
    for (DWORD i = 0u; dst16[i] != 0u; ++i) {
        if (dst16[i] == '\\' || dst16[i] == '/') last_sep = i;
    }
    if (last_sep > 3u) {
        WCHAR pdir[260];
        if (last_sep >= 259u) return -10;
        for (DWORD i = 0u; i < last_sep; ++i) pdir[i] = dst16[i];
        pdir[last_sep] = 0u;
        DWORD pattr = GetFileAttributesW(pdir);
        if (pattr == 0xFFFFFFFFu || (pattr & FILE_ATTRIBUTE_DIRECTORY) == 0u) {
            return YL_FAT_ERR_CHANGED;
        }
    }

    if (!allow_overwrite) {
        if (CopyFileW(src, dst16, 1u)) {
            DWORD mid_after = 0u;
            if (!yl_query_slot_media_id(h_usb, slot, &mid_after) || mid_after != mid) return YL_FAT_ERR_CHANGED;
            return (yl_flush_slot_volume(h_usb, slot) < 0) ? -9 : 0;
        }
        DWORD le = GetLastError();
        if (le == 80u /* ERROR_FILE_EXISTS */ || le == 183u /* ERROR_ALREADY_EXISTS */) {
            DWORD mid2 = 0u;
            if (!yl_query_slot_media_id(h_usb, slot, &mid2) || mid2 != mid) return YL_FAT_ERR_CHANGED;
            WIN32_FIND_DATAW fd;
            yl_zero(&fd, sizeof(fd));
            HANDLE hff = FindFirstFileW(dst16, &fd);
            if (hff == INVALID_HANDLE_VALUE) {
                /* Refuse degraded overwrite confirmation when target file metadata cannot be obtained */
                return -6;
            }
            FindClose(hff);
            if (fd.dwFileAttributes & (0x10u | 0x01u | 0x04u | 0x08u)) return -4;
            if (io_tok) {
                yl_zero(io_tok, sizeof(*io_tok));
                io_tok->valid    = 1u;
                io_tok->has_stat = 1u;
                io_tok->slot     = slot;
                io_tok->media_id = mid;
                io_tok->attr     = fd.dwFileAttributes;
                io_tok->size_hi  = fd.nFileSizeHigh;
                io_tok->size_lo  = fd.nFileSizeLow;
                io_tok->mtime_lo = fd.ftLastWriteTime[0];
                io_tok->mtime_hi = fd.ftLastWriteTime[1];
            }
            return YL_FAT_ERR_EXISTS;
        }
        return -6;
    }

    if (!io_tok || !io_tok->valid || !io_tok->has_stat ||
        io_tok->slot != slot || io_tok->media_id != mid)
        return YL_FAT_ERR_CHANGED;

    WIN32_FIND_DATAW fd;
    yl_zero(&fd, sizeof(fd));
    HANDLE hff = FindFirstFileW(dst16, &fd);
    if (hff == INVALID_HANDLE_VALUE) return YL_FAT_ERR_CHANGED;
    FindClose(hff);
    if (fd.dwFileAttributes != io_tok->attr ||
        fd.nFileSizeHigh != io_tok->size_hi ||
        fd.nFileSizeLow != io_tok->size_lo ||
        fd.ftLastWriteTime[0] != io_tok->mtime_lo ||
        fd.ftLastWriteTime[1] != io_tok->mtime_hi) {
        return YL_FAT_ERR_CHANGED;
    }
    DWORD mid_pre = 0u;
    if (!yl_query_slot_media_id(h_usb, slot, &mid_pre) || mid_pre != io_tok->media_id)
        return YL_FAT_ERR_CHANGED;

    if (!CopyFileW(src, dst16, 0u)) return -6;
    return (yl_flush_slot_volume(h_usb, slot) < 0) ? -9 : 0;
}

static int yl_fat32_push_file_w(HANDLE h_usb, DWORD slot, const YL_FAT_BROWSE_CTX *bctx,
                                const WCHAR *loc_path, const char *leaf_ascii, const WCHAR *leaf_w,
                                BOOL allow_overwrite, YL_FAT_OVERWRITE_TOKEN *io_tok)
{
    if (!bctx || bctx->media_id == 0u) return YL_FAT_ERR_CHANGED;
    WCHAR wname_buf[260];
    const WCHAR *eff_w = leaf_w;
    if (!eff_w || eff_w[0] == 0u) {
        DWORD ai = 0u;
        while (leaf_ascii && leaf_ascii[ai] && ai < 258u) { wname_buf[ai] = (WCHAR)(BYTE)leaf_ascii[ai]; ai++; }
        wname_buf[ai] = 0u;
        eff_w = wname_buf;
    }
    DWORD wlen = 0u;
    while (eff_w[wlen] != 0u) {
        wlen++;
        if (wlen > 255u) return -10; /* ZH-R5: explicitly reject >255 UTF-16 LFN instead of truncating */
    }
    if (wlen == 0u) return -10;
    if (allow_overwrite && (!io_tok || !io_tok->valid || io_tok->media_id != bctx->media_id))
        return YL_FAT_ERR_CHANGED;

    HANDLE hf = CreateFileW(loc_path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (hf == INVALID_HANDLE_VALUE) return -1;
    DWORD fsize_hi = 0u;
    DWORD fsize = GetFileSize(hf, &fsize_hi);
    if ((fsize == 0xffffffffu && GetLastError() != 0u) || fsize_hi != 0u) {
        CloseHandle(hf);
        return -1;
    }

    DWORD locked_mid = 0u, lret = 0u;
    USB8089_VOL_LOCK_REQ lreq = { slot, 15000u };
    if (!DeviceIoControl(h_usb, IOCTL_USB8089_VOL_LOCK, &lreq, sizeof(lreq),
                         &locked_mid, sizeof(locked_mid), &lret, 0) ||
        lret < 4u || locked_mid == 0u) {
        CloseHandle(hf);
        return -2;
    }
    /* ZH-R2: Reject media swap under lock on BOTH first write attempt AND confirmed overwrite! */
    if (locked_mid != bctx->media_id) {
        CloseHandle(hf);
        yl_vol_unlock_slot(h_usb, slot);
        return YL_FAT_ERR_CHANGED;
    }

    YL_FAT_VOL v;
    if (!yl_fat_mount_vol_bound(h_usb, slot, locked_mid, &v) || !v.is_fat32) {
        CloseHandle(hf);
        yl_vol_unlock_slot(h_usb, slot);
        return -2;
    }
    /* Re-resolve browsed directory path from root to guarantee target cluster is a real ATTR_DIRECTORY
     * on this exact disk (never a regular file's data cluster from a swapped or mutated volume!). */
    DWORD dir_clus = 0u;
    if (!yl_fat_resolve_dir_path(h_usb, &v, bctx->dir_path, &dir_clus)) {
        CloseHandle(hf);
        yl_vol_unlock_slot(h_usb, slot);
        return YL_FAT_ERR_CHANGED;
    }
    DWORD exp_clus = (bctx->dir_clus >= 2u) ? bctx->dir_clus : v.root_clus;
    if (dir_clus != exp_clus) {
        CloseHandle(hf);
        yl_vol_unlock_slot(h_usb, slot);
        return YL_FAT_ERR_CHANGED;
    }

    /* ZH-R2: Match existing entry strictly by full Unicode name (never by 8.3 alias!) */
    YL_FAT_DIRENT existing;
    yl_zero(&existing, sizeof(existing));
    int sr = yl_fat_scan_dir_ex(h_usb, &v, dir_clus, 0, eff_w, 0, 0, 0u, 0, &existing);
    if (sr < 0) {
        CloseHandle(hf);
        yl_vol_unlock_slot(h_usb, slot);
        return -3;
    }
    BOOL exists = (sr == 1) ? 1u : 0u;
    if (exists && !allow_overwrite) {
        if (existing.attr & (0x10u | 0x01u | 0x04u | 0x08u)) {
            CloseHandle(hf);
            yl_vol_unlock_slot(h_usb, slot);
            return -4;
        }
        /* ZH-R2: Capture media_id + exact directory entry identity before releasing volume lock */
        if (io_tok) {
            yl_zero(io_tok, sizeof(*io_tok));
            io_tok->valid      = 1u;
            io_tok->slot       = slot;
            io_tok->media_id   = locked_mid;
            io_tok->dir_clus   = dir_clus;
            io_tok->dir_lba    = existing.dir_lba;
            io_tok->dir_off    = existing.dir_off;
            io_tok->first_clus = existing.first_clus;
            io_tok->file_size  = existing.file_size;
            io_tok->attr       = existing.attr;
            yl_copy(io_tok->raw_83, existing.raw_83, 11u);
        }
        CloseHandle(hf);
        yl_vol_unlock_slot(h_usb, slot);
        return YL_FAT_ERR_EXISTS;
    }
    if (allow_overwrite) {
        /* ZH-R2: Re-verify media_id + directory + dirent identity under the newly acquired volume lock! */
        BOOL match_83 = 1u;
        if (exists) {
            for (DWORD k = 0u; k < 11u; ++k) {
                if (existing.raw_83[k] != io_tok->raw_83[k]) { match_83 = 0u; break; }
            }
        }
        if (!exists || !match_83 ||
            io_tok->slot != slot ||
            io_tok->media_id != locked_mid ||
            io_tok->dir_clus != dir_clus ||
            io_tok->dir_lba != existing.dir_lba ||
            io_tok->dir_off != existing.dir_off ||
            io_tok->first_clus != existing.first_clus ||
            io_tok->file_size != existing.file_size ||
            io_tok->attr != existing.attr) {
            CloseHandle(hf);
            yl_vol_unlock_slot(h_usb, slot);
            return YL_FAT_ERR_CHANGED;
        }
    }
    if (exists && (existing.attr & (0x10u | 0x01u | 0x04u | 0x08u))) {
        CloseHandle(hf);
        yl_vol_unlock_slot(h_usb, slot);
        return -4;
    }

    BYTE n83[11];
    if (!exists) {
        if (!yl_make_unique_83_name(h_usb, &v, dir_clus, eff_w, wlen, n83)) {
            CloseHandle(hf);
            yl_vol_unlock_slot(h_usb, slot);
            return -3;
        }
    } else {
        yl_copy(n83, existing.raw_83, 11u);
    }

    DWORD new_first_clus = 0u, prev_clus = 0u, rem = fsize;
    DWORD clus_bytes = v.sec_per_clus * 512u;
    while (rem > 0u) {
        BOOL unrec = 0u;
        DWORD nc = yl_fat_alloc_clus(h_usb, &v, prev_clus, &unrec);
        if (!nc) {
            CloseHandle(hf);
            (void)yl_fat_free_chain(h_usb, &v, new_first_clus);
            yl_vol_unlock_slot(h_usb, slot);
            return -5;
        }
        if (!new_first_clus) new_first_clus = nc;
        if (prev_clus) {
            BOOL l_unrec = 0u;
            if (!yl_fat_set_clus(h_usb, &v, prev_clus, nc, &l_unrec)) {
                BOOL f_unrec = 0u;
                (void)yl_fat_set_clus(h_usb, &v, nc, 0u, &f_unrec);
                CloseHandle(hf);
                (void)yl_fat_free_chain(h_usb, &v, new_first_clus);
                yl_vol_unlock_slot(h_usb, slot);
                return -5;
            }
        }
        prev_clus = nc;

        yl_zero(g_fat_clus_buf, clus_bytes);
        DWORD to_rd = (rem > clus_bytes) ? clus_bytes : rem;
        DWORD rd = 0u;
        if (!ReadFile(hf, g_fat_clus_buf, to_rd, &rd, 0) || rd != to_rd ||
            !yl_raw_write_secs(h_usb, slot, yl_fat_clus_lba(&v, nc), v.sec_per_clus, g_fat_clus_buf)) {
            CloseHandle(hf);
            (void)yl_fat_free_chain(h_usb, &v, new_first_clus);
            yl_vol_unlock_slot(h_usb, slot);
            return -6;
        }
        rem -= to_rd;
    }
    CloseHandle(hf);

    BYTE sec[512];
    if (exists) {
        if (!yl_raw_read_secs(h_usb, slot, existing.dir_lba, 1u, sec)) {
            (void)yl_fat_free_chain(h_usb, &v, new_first_clus);
            yl_vol_unlock_slot(h_usb, slot);
            return -7;
        }
        BYTE *de = &sec[existing.dir_off];
        yl_wr16(&de[20], (WORD)(new_first_clus >> 16));
        yl_wr16(&de[26], (WORD)(new_first_clus & 0xffffu));
        yl_wr32(&de[28], fsize);
        if (!yl_raw_write_secs(h_usb, slot, existing.dir_lba, 1u, sec)) {
            BYTE chk[512];
            if (!yl_raw_read_secs(h_usb, slot, existing.dir_lba, 1u, chk)) {
                /* ZH-R3: Commit state unknown — NEVER free new_first_clus if dir entry might reference it! */
                yl_vol_unlock_slot(h_usb, slot);
                return YL_FAT_ERR_UNKNOWN;
            }
            if (!yl_dirent_matches(&v, &chk[existing.dir_off], existing.raw_83, new_first_clus, fsize)) {
                /* Confirmed dir entry does NOT point to new_first_clus -> safe to free */
                (void)yl_fat_free_chain(h_usb, &v, new_first_clus);
                yl_vol_unlock_slot(h_usb, slot);
                return -7;
            }
        }
        if (existing.first_clus >= 2u && existing.first_clus != new_first_clus)
            (void)yl_fat_free_chain(h_usb, &v, existing.first_clus);
    } else {
        /* ZH-R3: Cross-sector & cross-cluster contiguous slot allocator preserving 0x00 end-of-dir semantics */
        DWORD need_lfn = yl_is_pure_83_w(eff_w, wlen) ? 0u : ((wlen + 12u) / 13u);
        DWORD need_slots = need_lfn + 1u; /* max 21 slots (20 LFN + 1 short) */
        BYTE  lfn_chk = yl_fat_lfn_chk(n83);

        DWORD slot_lba[22];
        DWORD slot_off[22];
        DWORD run = 0u;
        BOOL  in_eof = 0u;
        DWORD cur_c = dir_clus, guard = 0u;

        while (run < need_slots && cur_c >= 2u && cur_c < 0x0ffffff8u && guard++ <= v.total_clus) {
            DWORD lba = yl_fat_clus_lba(&v, cur_c);
            for (DWORD s = 0u; s < v.sec_per_clus && run < need_slots; ++s) {
                if (!yl_raw_read_secs(h_usb, slot, lba + s, 1u, sec)) {
                    (void)yl_fat_free_chain(h_usb, &v, new_first_clus);
                    yl_vol_unlock_slot(h_usb, slot);
                    return -7;
                }
                for (DWORD off = 0u; off < 512u && run < need_slots; off += 32u) {
                    BYTE b0 = sec[off];
                    if (in_eof) {
                        slot_lba[run] = lba + s;
                        slot_off[run] = off;
                        run++;
                    } else if (b0 == 0x00u) {
                        in_eof = 1u;
                        slot_lba[run] = lba + s;
                        slot_off[run] = off;
                        run++;
                    } else if (b0 == 0xE5u) {
                        slot_lba[run] = lba + s;
                        slot_off[run] = off;
                        run++;
                    } else {
                        run = 0u;
                    }
                }
            }
            if (run < need_slots) {
                DWORD nxt = 0u;
                if (!yl_fat_next_clus(h_usb, &v, cur_c, &nxt)) break;
                if (nxt >= 0x0ffffff8u) {
                    BOOL u1 = 0u, u2 = 0u;
                    nxt = yl_fat_alloc_clus(h_usb, &v, cur_c, &u1);
                    if (!nxt) break;
                    yl_zero(g_fat_clus_buf, clus_bytes);
                    if (!yl_raw_write_secs(h_usb, slot, yl_fat_clus_lba(&v, nxt), v.sec_per_clus, g_fat_clus_buf) ||
                        !yl_fat_set_clus(h_usb, &v, cur_c, nxt, &u2)) {
                        BOOL u3 = 0u;
                        (void)yl_fat_set_clus(h_usb, &v, nxt, 0u, &u3);
                        break;
                    }
                }
                cur_c = nxt;
            }
        }
        if (run < need_slots) {
            (void)yl_fat_free_chain(h_usb, &v, new_first_clus);
            yl_vol_unlock_slot(h_usb, slot);
            return -8;
        }

        /* Build all 32-byte directory records in memory */
        BYTE recs[21][32];
        static const BYTE lfn_offs[13] = { 1,3,5,7,9, 14,16,18,20,22,24, 28,30 };
        for (DWORD li = 0u; li < need_lfn; ++li) {
            DWORD ord = need_lfn - li;
            BYTE *le = recs[li];
            yl_zero(le, 32u);
            le[0] = (BYTE)(ord | ((li == 0u) ? 0x40u : 0x00u));
            le[11] = 0x0Fu;
            le[13] = lfn_chk;
            DWORD base_idx = (ord - 1u) * 13u;
            for (DWORD k = 0u; k < 13u; ++k) {
                WORD ch = 0xFFFFu;
                if (base_idx + k < wlen) ch = (WORD)eff_w[base_idx + k];
                else if (base_idx + k == wlen) ch = 0x0000u;
                yl_wr16(&le[lfn_offs[k]], ch);
            }
        }
        BYTE *se = recs[need_lfn];
        yl_zero(se, 32u);
        yl_copy(se, n83, 11u);
        se[11] = 0x20u;
        yl_wr16(&se[20], (WORD)(new_first_clus >> 16));
        yl_wr16(&se[26], (WORD)(new_first_clus & 0xffffu));
        yl_wr32(&se[28], fsize);

        /* ZH-R3: Save original directory sectors BEFORE writing so we can cleanly roll back,
         * and NEVER free new_first_clus unless rollback + readback confirms it is unreferenced! */
        DWORD saved_lba[3];
        BYTE  saved_sec[3][512];
        DWORD saved_cnt = 0u;
        BOOL  dir_write_ok = 1u;

        DWORD idx = 0u;
        while (idx < need_slots) {
            DWORD cur_lba = slot_lba[idx];
            if (!yl_raw_read_secs(h_usb, slot, cur_lba, 1u, sec)) {
                dir_write_ok = 0u;
                break;
            }
            if (saved_cnt < 3u) {
                saved_lba[saved_cnt] = cur_lba;
                yl_copy(saved_sec[saved_cnt], sec, 512u);
                saved_cnt++;
            }
            while (idx < need_slots && slot_lba[idx] == cur_lba) {
                yl_copy(&sec[slot_off[idx]], recs[idx], 32u);
                idx++;
            }
            if (in_eof && idx == need_slots && slot_off[need_slots - 1u] + 32u < 512u) {
                sec[slot_off[need_slots - 1u] + 32u] = 0x00u;
            }
            if (!yl_raw_write_secs(h_usb, slot, cur_lba, 1u, sec)) {
                dir_write_ok = 0u;
                break;
            }
        }

        YL_FAT_DIRENT verify;
        yl_zero(&verify, sizeof(verify));
        int vrc = dir_write_ok ? yl_fat_scan_dir_ex(h_usb, &v, dir_clus, 0, eff_w, 0, 0, 0u, 0, &verify) : -1;
        if (!dir_write_ok || vrc != 1 || verify.first_clus != new_first_clus || verify.file_size != fsize) {
            /* Attempt rollback of original directory sectors before deciding whether new_first_clus is safe to free */
            BOOL rb_ok = (saved_cnt > 0u) ? 1u : 0u;
            for (DWORD ri = 0u; ri < saved_cnt; ++ri) {
                if (!yl_raw_write_secs(h_usb, slot, saved_lba[ri], 1u, saved_sec[ri])) rb_ok = 0u;
            }
            if (rb_ok && yl_fat_scan_dir_ex(h_usb, &v, dir_clus, 0, eff_w, 0, 0, 0u, 0, 0) == 0) {
                /* Confirmed directory no longer references new_first_clus -> safe to free */
                (void)yl_fat_free_chain(h_usb, &v, new_first_clus);
                yl_vol_unlock_slot(h_usb, slot);
                return -7;
            }
            /* State unknown: keep new_first_clus allocated to prevent cross-linked free cluster corruption! */
            yl_vol_unlock_slot(h_usb, slot);
            return YL_FAT_ERR_UNKNOWN;
        }
    }

    USB8089_FLUSH_REQ freq = { slot, locked_mid };
    BOOL sync_ok = DeviceIoControl(h_usb, IOCTL_USB8089_FLUSH_SLOT, &freq, sizeof(freq), 0, 0u, &lret, 0);
    yl_vol_unlock_slot(h_usb, slot);
    return sync_ok ? 0 : -9;
}

#endif /* YLPANEL_BACKEND_H */
