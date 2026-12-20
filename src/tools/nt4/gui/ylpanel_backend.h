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

static int c_streq_cs(const char *a, const char *b)
{
    while (*a && *b) {
        if (*a != *b) return 0;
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

static BOOL yl_fat_mount_vol(HANDLE h_usb, DWORD slot, YL_FAT_VOL *v)
{
    USB8089_SLOT_INFO slots[USB8089_MAX_SLOTS];
    DWORD ret = 0u, mid = 0u;
    yl_zero(slots, sizeof(slots));
    if (slot < USB8089_MAX_SLOTS &&
        DeviceIoControl(h_usb, IOCTL_USB8089_GET_SLOTS, 0, 0u, slots, sizeof(slots), &ret, 0) &&
        ret >= sizeof(slots)) {
        mid = slots[slot].media_id;
    }
    return yl_fat_mount_vol_bound(h_usb, slot, mid, v);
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

static int yl_fat_scan_dir(HANDLE h_usb, const YL_FAT_VOL *v, DWORD dir_clus,
                           const char *match_name, const BYTE *match_raw83,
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
            lfn_valid = 0u;

            if (disp[0] == '.' && disp[1] == 0) continue;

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
                if (use_lfn) {
                    while (lfn_w[wi] && wi < 258u) { it->wname[wi] = lfn_w[wi]; wi++; }
                } else {
                    while (sname[wi] && wi < 258u) { it->wname[wi] = (WCHAR)(BYTE)sname[wi]; wi++; }
                }
                it->wname[wi] = 0u;
            }

            BOOL hit = 0u;
            if (match_raw83) {
                hit = 1u;
                for (DWORD k = 0u; k < 11u; ++k) if (de[k] != match_raw83[k]) { hit = 0u; break; }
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
                    if (use_lfn) {
                        while (lfn_w[wi] && wi < 258u) { single_out->wname[wi] = lfn_w[wi]; wi++; }
                    } else {
                        while (sname[wi] && wi < 258u) { single_out->wname[wi] = (WCHAR)(BYTE)sname[wi]; wi++; }
                    }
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

static void yl_make_83_name(const char *leaf, BYTE out11[11])
{
    for (DWORD i = 0u; i < 11u; ++i) out11[i] = ' ';
    const char *dot = 0;
    for (const char *p = leaf; *p; ++p) if (*p == '.') dot = p;

    DWORD bi = 0u;
    for (const char *p = leaf; *p && p != dot && bi < 8u; ++p) {
        BYTE c = (BYTE)c_toup(*p);
        if (yl_is_valid_83_ch(c)) out11[bi++] = c;
    }
    if (bi == 0u) { out11[0] = 'F'; out11[1] = 'I'; out11[2] = 'L'; out11[3] = 'E'; }
    if (dot && dot[1]) {
        DWORD ei = 0u;
        for (const char *p = dot + 1; *p && ei < 3u; ++p) {
            BYTE c = (BYTE)c_toup(*p);
            if (yl_is_valid_83_ch(c)) out11[8u + ei++] = c;
        }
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

static int yl_fat_pull_entry(HANDLE h_usb, DWORD slot, const YL_FAT_DIRENT *ent, const WCHAR *loc_path)
{
    YL_FAT_VOL v;
    if (!yl_fat_mount_vol(h_usb, slot, &v)) return -1;

    HANDLE hf = CreateFileW(loc_path, GENERIC_WRITE, 0u, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (hf == INVALID_HANDLE_VALUE) return -2;

    DWORD rem = ent->file_size, clus = ent->first_clus;
    DWORD clus_bytes = v.sec_per_clus * 512u, guard = 0u;
    while (rem > 0u) {
        if (clus < 2u || clus >= 0x0ffffff8u || guard++ > v.total_clus) {
            CloseHandle(hf);
            return -3;
        }
        if (!yl_raw_read_secs(h_usb, slot, yl_fat_clus_lba(&v, clus), v.sec_per_clus, g_fat_clus_buf)) {
            CloseHandle(hf);
            return -4;
        }
        DWORD chunk = (rem > clus_bytes) ? clus_bytes : rem;
        DWORD wr = 0u;
        if (!WriteFile(hf, g_fat_clus_buf, chunk, &wr, 0) || wr != chunk) {
            CloseHandle(hf);
            return -5;
        }
        rem -= chunk;
        if (rem > 0u && !yl_fat_next_clus(h_usb, &v, clus, &clus)) {
            CloseHandle(hf);
            return -4;
        }
    }
    CloseHandle(hf);
    return 0;
}

static void yl_vol_unlock_slot(HANDLE h_usb, DWORD slot)
{
    DWORD ret = 0u;
    g_fat_active_mid = 0u;
    (void)DeviceIoControl(h_usb, IOCTL_USB8089_VOL_UNLOCK, &slot, 4u, 0, 0u, &ret, 0);
}

static int yl_fat32_push_file_w(HANDLE h_usb, DWORD slot, DWORD target_dir_clus,
                                const WCHAR *loc_path, const char *leaf_ascii, const WCHAR *leaf_w)
{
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

    YL_FAT_VOL v;
    if (!yl_fat_mount_vol_bound(h_usb, slot, locked_mid, &v) || !v.is_fat32) {
        CloseHandle(hf);
        yl_vol_unlock_slot(h_usb, slot);
        return -2;
    }
    DWORD dir_clus = (target_dir_clus >= 2u) ? target_dir_clus : v.root_clus;

    BYTE n83[11];
    yl_make_83_name(leaf_ascii, n83);
    YL_FAT_DIRENT existing;
    yl_zero(&existing, sizeof(existing));
    int sr = yl_fat_scan_dir(h_usb, &v, dir_clus, 0, n83, 0, 0u, 0, &existing);
    if (sr < 0) {
        CloseHandle(hf);
        yl_vol_unlock_slot(h_usb, slot);
        return -3;
    }
    BOOL exists = (sr == 1) ? 1u : 0u;
    if (exists && (existing.attr & (0x10u | 0x01u | 0x04u | 0x08u))) {
        CloseHandle(hf);
        yl_vol_unlock_slot(h_usb, slot);
        return -4;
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
            if (!yl_raw_read_secs(h_usb, slot, existing.dir_lba, 1u, chk) ||
                !yl_dirent_matches(&v, &chk[existing.dir_off], existing.raw_83, new_first_clus, fsize)) {
                (void)yl_fat_free_chain(h_usb, &v, new_first_clus);
                yl_vol_unlock_slot(h_usb, slot);
                return -7;
            }
        }
        if (existing.first_clus >= 2u && existing.first_clus != new_first_clus)
            (void)yl_fat_free_chain(h_usb, &v, existing.first_clus);
    } else {
        DWORD cur_c = dir_clus, placed = 0u, guard = 0u;
        DWORD wlen = 0u, need_lfn = 0u;
        if (leaf_w && leaf_w[0] != 0u) {
            int has_non_ascii = 0;
            while (leaf_w[wlen] != 0u && wlen < 130u) {
                if (leaf_w[wlen] >= 0x80u) has_non_ascii = 1;
                wlen++;
            }
            if (has_non_ascii || wlen > 12u) {
                need_lfn = (wlen + 12u) / 13u;
                if (need_lfn > 10u) need_lfn = 10u; /* fit cleanly within 1 sector */
            }
        }
        BYTE lfn_chk = yl_fat_lfn_chk(n83);
        while (!placed && cur_c >= 2u && cur_c < 0x0ffffff8u && guard++ <= v.total_clus) {
            DWORD lba = yl_fat_clus_lba(&v, cur_c);
            for (DWORD s = 0u; s < v.sec_per_clus && !placed; ++s) {
                if (!yl_raw_read_secs(h_usb, slot, lba + s, 1u, sec)) {
                    (void)yl_fat_free_chain(h_usb, &v, new_first_clus);
                    yl_vol_unlock_slot(h_usb, slot);
                    return -7;
                }
                DWORD need_slots = need_lfn + 1u;
                for (DWORD off = 0u; off + need_slots * 32u <= 512u; off += 32u) {
                    DWORD run = 0u, saw_end = 0u;
                    for (DWORD k = 0u; k < need_slots; ++k) {
                        BYTE b0 = sec[off + k * 32u];
                        if (b0 == 0x00u) { saw_end = 1u; run++; }
                        else if (b0 == 0xE5u || saw_end) { run++; }
                        else break;
                    }
                    if (run == need_slots) {
                        static const BYTE lfn_offs[13] = { 1,3,5,7,9, 14,16,18,20,22,24, 28,30 };
                        for (DWORD li = 0u; li < need_lfn; ++li) {
                            DWORD ord = need_lfn - li;
                            BYTE *le = &sec[off + li * 32u];
                            yl_zero(le, 32u);
                            le[0] = (BYTE)(ord | ((li == 0u) ? 0x40u : 0x00u));
                            le[11] = 0x0Fu;
                            le[13] = lfn_chk;
                            DWORD base_idx = (ord - 1u) * 13u;
                            for (DWORD k = 0u; k < 13u; ++k) {
                                WORD ch = 0xFFFFu;
                                if (base_idx + k < wlen) ch = (WORD)leaf_w[base_idx + k];
                                else if (base_idx + k == wlen) ch = 0x0000u;
                                yl_wr16(&le[lfn_offs[k]], ch);
                            }
                        }
                        DWORD sf_off = off + need_lfn * 32u;
                        yl_zero(&sec[sf_off], 32u);
                        yl_copy(&sec[sf_off], n83, 11u);
                        sec[sf_off + 11u] = 0x20u;
                        yl_wr16(&sec[sf_off + 20u], (WORD)(new_first_clus >> 16));
                        yl_wr16(&sec[sf_off + 26u], (WORD)(new_first_clus & 0xffffu));
                        yl_wr32(&sec[sf_off + 28u], fsize);
                        if (saw_end && sf_off + 32u < 512u) sec[sf_off + 32u] = 0x00u;
                        if (!yl_raw_write_secs(h_usb, slot, lba + s, 1u, sec)) {
                            BYTE chk[512];
                            if (!yl_raw_read_secs(h_usb, slot, lba + s, 1u, chk) ||
                                !yl_dirent_matches(&v, &chk[sf_off], n83, new_first_clus, fsize)) {
                                (void)yl_fat_free_chain(h_usb, &v, new_first_clus);
                                yl_vol_unlock_slot(h_usb, slot);
                                return -7;
                            }
                        }
                        placed = 1u;
                        break;
                    }
                }
            }
            if (!placed) {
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
        if (!placed) {
            (void)yl_fat_free_chain(h_usb, &v, new_first_clus);
            yl_vol_unlock_slot(h_usb, slot);
            return -8;
        }
    }

    USB8089_FLUSH_REQ freq = { slot, locked_mid };
    BOOL sync_ok = DeviceIoControl(h_usb, IOCTL_USB8089_FLUSH_SLOT, &freq, sizeof(freq), 0, 0u, &lret, 0);
    yl_vol_unlock_slot(h_usb, slot);
    return sync_ok ? 0 : -9;
}

#endif /* YLPANEL_BACKEND_H */
