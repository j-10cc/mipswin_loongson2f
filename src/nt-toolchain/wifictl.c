/* WIFICTL.EXE — Yeeloong 8089B Onboard Realtek RTL8187B Wi-Fi Control & WPA2-PSK Utility
 * Usage:
 *   wifictl                       - Show RF switch, USB hardware, 802.11 link & counters
 *   wifictl status                - Same as above
 *   wifictl rf <on|off>           - Toggle KB3310B EC hardware Wi-Fi radio (0xF4FA)
 *   wifictl scan                  - Active channel 1..13 scan and list nearby APs
 *   wifictl connect <ssid> [pass] [wep]
 *                                 - Connect to Open, WEP-40/104, or WPA2-PSK (AES-CCMP) AP
 *   wifictl disconnect            - Send 802.11 Deauth and disconnect
 *   wifictl save                  - Save current Wi-Fi profile for auto-connect at boot
 *   wifictl forget                - Erase saved boot auto-connect Wi-Fi profile
 */
#include <stdint.h>

typedef uint8_t  BYTE, UCHAR;
typedef uint16_t WORD, USHORT;
typedef uint32_t DWORD, ULONG, BOOL;
typedef int32_t  LONG;
typedef void    *HANDLE, *PVOID;

#define INVALID_HANDLE_VALUE  ((HANDLE)(uintptr_t)0xffffffffu)
#define STD_OUTPUT_HANDLE     ((DWORD)0xfffffff5u)
#define GENERIC_READ          0x80000000u
#define GENERIC_WRITE         0x40000000u
#define FILE_SHARE_READ       1u
#define FILE_SHARE_WRITE      2u
#define OPEN_EXISTING         3u

#define IOCTL_WIFI_GET_STATUS 0x80002500u
#define IOCTL_WIFI_SCAN       0x80002504u
#define IOCTL_WIFI_CONNECT    0x80002508u
#define IOCTL_WIFI_DISCONNECT 0x8000250Cu
#define IOCTL_WIFI_RF_CTRL    0x80002510u
#define IOCTL_WIFI_PROFILE    0x80002514u

#define WIFI_STATE_DISCONNECTED   0u
#define WIFI_STATE_SCANNING       1u
#define WIFI_STATE_AUTHENTICATING 2u
#define WIFI_STATE_ASSOCIATING    3u
#define WIFI_STATE_4WAY_HS        4u
#define WIFI_STATE_CONNECTED      5u

#define WIFI_SEC_OPEN             0u
#define WIFI_SEC_WEP              1u
#define WIFI_SEC_WPA2_PSK         2u
#define WIFI_SEC_AUTO             0xffu

#define WIFI_CIPHER_TKIP          2u
#define WIFI_MAX_BSS              24u

typedef struct {
    ULONG   version, usb_present, is_sim, ec_present, rf_on;
    ULONG   state, sec_mode, group_cipher, cur_channel;
    LONG    rssi_dbm;
    ULONG   eapol_step, last_reason, saved_valid;
    UCHAR   mac[6];
    UCHAR   bssid[6];
    char    ssid[36];
    ULONG   tx_pkts, rx_pkts, tx_err, rx_err, rx_beacons, rx_decrypt_err;
} WIFI_STATUS_OUT;

typedef struct {
    ULONG   valid, channel, sec_mode, group_cipher;
    LONG    rssi_dbm;
    USHORT  capab;
    UCHAR   has_erp, pad0;
    UCHAR   bssid[6];
    UCHAR   pad1[2];
    char    ssid[36];
} WIFI_BSS_INFO;

typedef struct {
    char    ssid[36];
    UCHAR   bssid_hint[6];
    UCHAR   sec_mode;
    UCHAR   wep_key_idx;
    ULONG   key_len;
    UCHAR   key[32];
} WIFI_CONNECT_REQ;

extern HANDLE GetStdHandle(DWORD nStdHandle);
extern BOOL   WriteFile(HANDLE h, const void *buf, DWORD len, DWORD *written, PVOID ovl);
extern HANDLE CreateFileA(const char *name, DWORD access, DWORD share, PVOID sa,
                          DWORD disp, DWORD flags, HANDLE tmpl);
extern BOOL   DeviceIoControl(HANDLE h, DWORD code, PVOID inb, DWORD inl,
                              PVOID outb, DWORD outl, DWORD *ret, PVOID ovl);
extern BOOL   CloseHandle(HANDLE h);
extern char  *GetCommandLineA(void);
extern void   Sleep(DWORD ms);
extern void   ExitProcess(DWORD code);

static HANDLE g_out;
static HANDLE g_drv;

static void mem_zero(void *p, DWORD n) { volatile BYTE *b = (volatile BYTE *)p; while (n--) *b++ = 0u; }
static void mem_copy(void *d, const void *s, DWORD n)
{
    BYTE *db = (BYTE *)d; const BYTE *sb = (const BYTE *)s;
    while (n--) *db++ = *sb++;
}

static DWORD str_len(const char *s) { DWORD n = 0u; while (s[n]) n++; return n; }
static char to_up(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }

static int str_eq_i(const char *a, const char *b)
{
    while (*a && *b) {
        if (to_up(*a) != to_up(*b)) return 0;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

static int str_eq_cs(const char *a, const char *b)
{
    while (*a && *b) {
        if (*a != *b) return 0;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

static void puts_s(const char *s)
{
    DWORD n = str_len(s), w = 0u;
    if (n) WriteFile(g_out, s, n, &w, 0);
}

static void put_hex(DWORD v, DWORD digits)
{
    static const char hx[] = "0123456789ABCDEF";
    char buf[12];
    for (DWORD i = 0u; i < digits; ++i)
        buf[i] = hx[(v >> ((digits - 1u - i) * 4u)) & 15u];
    buf[digits] = 0;
    puts_s(buf);
}

static void put_dec(DWORD v)
{
    char buf[16];
    DWORD i = 0u;
    if (v == 0u) { puts_s("0"); return; }
    while (v) { buf[i++] = (char)('0' + (v % 10u)); v /= 10u; }
    while (i--) { DWORD w = 0u; WriteFile(g_out, &buf[i], 1u, &w, 0); }
}

static void put_sdec(LONG v)
{
    if (v < 0) { puts_s("-"); put_dec((DWORD)(-v)); }
    else       { put_dec((DWORD)v); }
}

static void put_mac(const UCHAR m[6])
{
    for (DWORD i = 0u; i < 6u; ++i) {
        if (i) puts_s(":");
        put_hex(m[i], 2u);
    }
}

static DWORD split_args(char *cmd, char *argv[], DWORD max_args)
{
    DWORD argc = 0u;
    char *p = cmd;
    while (*p && argc < max_args) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        if (*p == '"') {
            p++; argv[argc++] = p;
            while (*p && *p != '"') p++;
        } else {
            argv[argc++] = p;
            while (*p && *p != ' ' && *p != '\t') p++;
        }
        if (*p) *p++ = 0;
    }
    return argc;
}

/* ============================================================================
 * Fast Pre-Keyed PBKDF2-HMAC-SHA1 (IEEE 802.11i WPA2-PSK 4096 iterations)
 * ============================================================================ */
typedef struct {
    DWORD st[5];
    DWORD count;
    BYTE  buf[64];
} SHA1_CTX;

static inline DWORD rol32(DWORD v, DWORD n) { return (v << n) | (v >> (32u - n)); }

static void sha1_block(SHA1_CTX *c, const BYTE b[64])
{
    DWORD W[80];
    for (DWORD i = 0u; i < 16u; ++i)
        W[i] = ((DWORD)b[i*4] << 24) | ((DWORD)b[i*4+1] << 16) | ((DWORD)b[i*4+2] << 8) | (DWORD)b[i*4+3];
    for (DWORD i = 16u; i < 80u; ++i)
        W[i] = rol32(W[i-3] ^ W[i-8] ^ W[i-14] ^ W[i-16], 1u);

    DWORD a = c->st[0], b0 = c->st[1], c0 = c->st[2], d = c->st[3], e = c->st[4];
    for (DWORD i = 0u; i < 80u; ++i) {
        DWORD f, k;
        if (i < 20u)      { f = (b0 & c0) | ((~b0) & d);         k = 0x5a827999u; }
        else if (i < 40u) { f = b0 ^ c0 ^ d;                     k = 0x6ed9eba1u; }
        else if (i < 60u) { f = (b0 & c0) | (b0 & d) | (c0 & d); k = 0x8f1bbcdcu; }
        else              { f = b0 ^ c0 ^ d;                     k = 0xca62c1d6u; }
        DWORD t = rol32(a, 5u) + f + e + k + W[i];
        e = d; d = c0; c0 = rol32(b0, 30u); b0 = a; a = t;
    }
    c->st[0] += a; c->st[1] += b0; c->st[2] += c0; c->st[3] += d; c->st[4] += e;
}

static void sha1_init(SHA1_CTX *c)
{
    c->st[0] = 0x67452301u; c->st[1] = 0xefcdab89u; c->st[2] = 0x98badcfeu;
    c->st[3] = 0x10325476u; c->st[4] = 0xc3d2e1f0u; c->count = 0u;
}

static void sha1_update(SHA1_CTX *c, const void *data, DWORD len)
{
    const BYTE *p = (const BYTE *)data;
    DWORD idx = c->count & 63u;
    c->count += len;
    while (len--) {
        c->buf[idx++] = *p++;
        if (idx == 64u) { sha1_block(c, c->buf); idx = 0u; }
    }
}

static void sha1_final(SHA1_CTX *c, BYTE out[20])
{
    DWORD bits_lo = c->count << 3;
    DWORD bits_hi = c->count >> 29;
    BYTE pad = 0x80u, zero = 0u;
    sha1_update(c, &pad, 1u);
    while ((c->count & 63u) != 56u) sha1_update(c, &zero, 1u);
    BYTE lenb[8] = {
        (BYTE)((bits_hi >> 24) & 0xffu), (BYTE)((bits_hi >> 16) & 0xffu),
        (BYTE)((bits_hi >> 8) & 0xffu),  (BYTE)(bits_hi & 0xffu),
        (BYTE)((bits_lo >> 24) & 0xffu), (BYTE)((bits_lo >> 16) & 0xffu),
        (BYTE)((bits_lo >> 8) & 0xffu),  (BYTE)(bits_lo & 0xffu)
    };
    sha1_update(c, lenb, 8u);
    for (DWORD i = 0u; i < 5u; ++i) {
        out[i*4+0] = (BYTE)((c->st[i] >> 24) & 0xffu);
        out[i*4+1] = (BYTE)((c->st[i] >> 16) & 0xffu);
        out[i*4+2] = (BYTE)((c->st[i] >> 8) & 0xffu);
        out[i*4+3] = (BYTE)(c->st[i] & 0xffu);
    }
}

static void pbkdf2_wpa2_pmk(const char *pass, DWORD pass_len,
                            const char *ssid, DWORD ssid_len, BYTE pmk[32])
{
    BYTE kpad[64], ipad[64], opad[64];
    mem_zero(kpad, 64u);
    if (pass_len > 64u) {
        SHA1_CTX t; sha1_init(&t); sha1_update(&t, pass, pass_len); sha1_final(&t, kpad);
    } else {
        mem_copy(kpad, pass, pass_len);
    }
    for (DWORD i = 0u; i < 64u; ++i) { ipad[i] = kpad[i] ^ 0x36u; opad[i] = kpad[i] ^ 0x5cu; }

    SHA1_CTX base_in, base_out;
    sha1_init(&base_in);  sha1_update(&base_in,  ipad, 64u);
    sha1_init(&base_out); sha1_update(&base_out, opad, 64u);

    BYTE full[40];
    for (DWORD blk = 1u; blk <= 2u; ++blk) {
        BYTE be_i[4] = { 0u, 0u, 0u, (BYTE)blk };
        BYTE u[20], acc[20], inner[20];
        SHA1_CTX ci, co;

        mem_copy(&ci, &base_in, sizeof(ci));
        sha1_update(&ci, ssid, ssid_len);
        sha1_update(&ci, be_i, 4u);
        sha1_final(&ci, inner);
        mem_copy(&co, &base_out, sizeof(co));
        sha1_update(&co, inner, 20u);
        sha1_final(&co, u);
        mem_copy(acc, u, 20u);

        for (DWORD iter = 1u; iter < 4096u; ++iter) {
            mem_copy(&ci, &base_in, sizeof(ci));
            sha1_update(&ci, u, 20u);
            sha1_final(&ci, inner);
            mem_copy(&co, &base_out, sizeof(co));
            sha1_update(&co, inner, 20u);
            sha1_final(&co, u);
            for (DWORD k = 0u; k < 20u; ++k) acc[k] ^= u[k];
        }
        mem_copy(full + (blk - 1u) * 20u, acc, 20u);
    }
    mem_copy(pmk, full, 32u);
}

static int hex_val(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static BOOL parse_hex_bytes(const char *s, DWORD hex_chars, BYTE *out)
{
    if (str_len(s) != hex_chars || (hex_chars & 1u) != 0u) return 0;
    for (DWORD i = 0u; i < hex_chars; i += 2u) {
        int hi = hex_val(s[i]), lo = hex_val(s[i + 1u]);
        if (hi < 0 || lo < 0) return 0;
        out[i >> 1] = (BYTE)((hi << 4) | lo);
    }
    return 1u;
}

/* ============================================================================
 * CLI Subcommands
 * ============================================================================ */
static const char *state_name(ULONG s)
{
    switch (s) {
    case WIFI_STATE_DISCONNECTED:   return "DISCONNECTED";
    case WIFI_STATE_SCANNING:       return "SCANNING";
    case WIFI_STATE_AUTHENTICATING: return "AUTHENTICATING";
    case WIFI_STATE_ASSOCIATING:    return "ASSOCIATING";
    case WIFI_STATE_4WAY_HS:        return "4WAY_HANDSHAKE";
    case WIFI_STATE_CONNECTED:      return "CONNECTED";
    default:                        return "UNKNOWN";
    }
}

static const char *sec_name(ULONG sec, ULONG grp)
{
    if (sec == WIFI_SEC_OPEN) return "Open";
    if (sec == WIFI_SEC_WEP)  return "WEP";
    if (sec == WIFI_SEC_WPA2_PSK)
        return (grp == WIFI_CIPHER_TKIP) ? "WPA2-PSK (CCMP+TKIP)" : "WPA2-PSK (AES-CCMP)";
    return "Unknown";
}

static int cmd_status(void)
{
    static WIFI_STATUS_OUT st;
    DWORD ret = 0u;
    if (!DeviceIoControl(g_drv, IOCTL_WIFI_GET_STATUS, 0, 0u, &st, sizeof(st), &ret, 0)) {
        puts_s("ERROR: IOCTL_WIFI_GET_STATUS failed.\r\n");
        return 2;
    }

    puts_s("Yeeloong 8089B Realtek RTL8187B Wireless LAN Status:\r\n");
    puts_s("  RF Switch   : "); puts_s(st.rf_on ? "ON" : "OFF (Hardware RF-Kill)");
    puts_s(st.ec_present ? " [KB3310B EC 0xF4FA]\r\n" : " [Software]\r\n");
    puts_s("  USB Adapter : ");
    if (!st.usb_present) puts_s("NOT PRESENT\r\n");
    else if (st.is_sim)  puts_s("ATTACHED (QEMU YL8187SIM Virtual 802.11i Pipe)\r\n");
    else                 puts_s("ATTACHED (Realtek 0bda:8189 USB 2.0 802.11b/g)\r\n");

    puts_s("  MAC Address : "); put_mac(st.mac); puts_s("\r\n");
    puts_s("  Link State  : "); puts_s(state_name(st.state));
    if (st.state == WIFI_STATE_4WAY_HS) {
        puts_s(" (EAPOL step "); put_dec(st.eapol_step); puts_s("/4)");
    }
    if (st.last_reason) {
        puts_s(" [LastReason=0x"); put_hex(st.last_reason, 5u); puts_s("]");
    }
    puts_s("\r\n");

    if (st.ssid[0]) {
        puts_s("  SSID        : "); puts_s(st.ssid); puts_s("\r\n");
        puts_s("  BSSID / Ch  : "); put_mac(st.bssid);
        puts_s("  (Channel "); put_dec(st.cur_channel);
        puts_s(", RSSI "); put_sdec(st.rssi_dbm); puts_s(" dBm)\r\n");
        puts_s("  Security    : "); puts_s(sec_name(st.sec_mode, st.group_cipher)); puts_s("\r\n");
    }
    puts_s("  Boot Profile: "); puts_s(st.saved_valid ? "SAVED (Auto-Connect ON)\r\n" : "NONE\r\n");
    puts_s("  Counters    : TX="); put_dec(st.tx_pkts);
    puts_s("  RX="); put_dec(st.rx_pkts);
    puts_s("  Beacons="); put_dec(st.rx_beacons);
    puts_s("  TXErr="); put_dec(st.tx_err);
    puts_s("  RXErr="); put_dec(st.rx_err);
    puts_s("  DecErr="); put_dec(st.rx_decrypt_err);
    puts_s("\r\n");
    return 0;
}

static int cmd_scan(void)
{
    static WIFI_BSS_INFO bss[WIFI_MAX_BSS];
    ULONG active = 1u;
    DWORD ret = 0u;
    puts_s("Scanning 2.4 GHz 802.11b/g channels...\r\n");
    if (!DeviceIoControl(g_drv, IOCTL_WIFI_SCAN, &active, 4u, bss, sizeof(bss), &ret, 0)) {
        puts_s("ERROR: IOCTL_WIFI_SCAN failed.\r\n");
        return 2;
    }

    puts_s("  CH   RSSI     BSSID              SECURITY               SSID\r\n");
    puts_s("  --   -------  -----------------  ---------------------  --------------------\r\n");
    ULONG count = 0u;
    for (ULONG i = 0u; i < WIFI_MAX_BSS; ++i) {
        if (!bss[i].valid) continue;
        count++;
        puts_s("  ");
        if (bss[i].channel < 10u) puts_s(" ");
        put_dec(bss[i].channel);
        puts_s("   ");
        put_sdec(bss[i].rssi_dbm);
        puts_s(" dBm  ");
        put_mac(bss[i].bssid);
        puts_s("  ");
        const char *sn = sec_name(bss[i].sec_mode, bss[i].group_cipher);
        puts_s(sn);
        for (DWORD p = str_len(sn); p < 23u; ++p) puts_s(" ");
        puts_s(bss[i].ssid);
        puts_s("\r\n");
    }
    if (count == 0u)
        puts_s("  (No 802.11b/g networks found. Check 'wifictl rf on' and antenna.)\r\n");
    return 0;
}

static int cmd_connect(DWORD argc, char *argv[])
{
    if (argc < 3u) {
        puts_s("Usage: wifictl connect <SSID> [passphrase_or_key] [wep]\r\n");
        return 1;
    }
    const char *ssid = argv[2];
    const char *pass = (argc >= 4u) ? argv[3] : 0;
    BOOL force_wep   = (argc >= 5u && str_eq_i(argv[4], "wep")) ? 1u : 0u;

    DWORD slen = str_len(ssid);
    if (slen == 0u || slen > 32u) {
        puts_s("ERROR: SSID must be 1..32 characters.\r\n");
        return 1;
    }

    static WIFI_CONNECT_REQ req;
    mem_zero(&req, sizeof(req));
    mem_copy(req.ssid, ssid, slen);

    if (!pass || !pass[0]) {
        req.sec_mode = WIFI_SEC_OPEN;
        req.key_len  = 0u;
    } else {
        /* Check cached scan list to auto-detect WEP vs WPA2-PSK when ambiguous */
        static WIFI_BSS_INFO bss[WIFI_MAX_BSS];
        ULONG active = 0u;
        DWORD ret = 0u;
        UCHAR seen_sec = WIFI_SEC_AUTO;
        if (DeviceIoControl(g_drv, IOCTL_WIFI_SCAN, &active, 4u, bss, sizeof(bss), &ret, 0)) {
            for (ULONG i = 0u; i < WIFI_MAX_BSS; ++i) {
                if (bss[i].valid && str_eq_cs(bss[i].ssid, ssid)) {
                    seen_sec = (UCHAR)bss[i].sec_mode;
                    break;
                }
            }
        }

        DWORD plen = str_len(pass);
        if (force_wep || seen_sec == WIFI_SEC_WEP ||
            (!force_wep && seen_sec == WIFI_SEC_AUTO && (plen == 5u || plen == 13u) && plen < 8u)) {
            req.sec_mode = WIFI_SEC_WEP;
            if (plen == 5u || plen == 13u) {
                req.key_len = plen;
                mem_copy(req.key, pass, plen);
            } else if (plen == 10u && parse_hex_bytes(pass, 10u, req.key)) {
                req.key_len = 5u;
            } else if (plen == 26u && parse_hex_bytes(pass, 26u, req.key)) {
                req.key_len = 13u;
            } else {
                puts_s("ERROR: WEP key must be 5/13 ASCII chars or 10/26 hex digits.\r\n");
                return 1;
            }
        } else {
            req.sec_mode = WIFI_SEC_WPA2_PSK;
            req.key_len  = 32u;
            if (plen == 64u && parse_hex_bytes(pass, 64u, req.key)) {
                /* Raw 64-hex-digit 256-bit PMK */
            } else if (plen >= 8u && plen <= 63u) {
                puts_s("Deriving WPA2-PSK PMK (PBKDF2-HMAC-SHA1, 4096 iterations)...\r\n");
                pbkdf2_wpa2_pmk(pass, plen, ssid, slen, req.key);
            } else {
                puts_s("ERROR: WPA2-PSK passphrase must be 8..63 ASCII chars (or 64 hex PMK).\r\n");
                return 1;
            }
        }
    }

    DWORD ret = 0u;
    if (!DeviceIoControl(g_drv, IOCTL_WIFI_CONNECT, &req, sizeof(req), 0, 0u, &ret, 0)) {
        puts_s("ERROR: IOCTL_WIFI_CONNECT failed.\r\n");
        return 2;
    }

    puts_s("Connecting to \""); puts_s(ssid); puts_s("\"...");
    static WIFI_STATUS_OUT st;
    for (DWORD w = 0u; w < 55u; ++w) {
        Sleep(150u);
        if (!DeviceIoControl(g_drv, IOCTL_WIFI_GET_STATUS, 0, 0u, &st, sizeof(st), &ret, 0))
            break;
        if (st.state == WIFI_STATE_CONNECTED) {
            puts_s(" CONNECTED!\r\n");
            puts_s("  BSSID="); put_mac(st.bssid);
            puts_s("  Ch="); put_dec(st.cur_channel);
            puts_s("  RSSI="); put_sdec(st.rssi_dbm); puts_s(" dBm  Security=");
            puts_s(sec_name(st.sec_mode, st.group_cipher));
            puts_s("\r\n");
            return 0;
        }
        if (w >= 4u && st.state == WIFI_STATE_DISCONNECTED && st.last_reason != 0u) {
            puts_s(" FAILED (reason=0x"); put_hex(st.last_reason, 5u); puts_s(")\r\n");
            return 3;
        }
    }
    puts_s(" TIMEOUT (state="); puts_s(state_name(st.state)); puts_s(")\r\n");
    return 4;
}

static void show_usage(void)
{
    puts_s("Usage:\r\n");
    puts_s("  wifictl status                        - Show radio & 802.11 link status\r\n");
    puts_s("  wifictl rf <on|off>                   - Toggle KB3310B hardware Wi-Fi switch\r\n");
    puts_s("  wifictl scan                          - Scan 2.4 GHz channels 1..13\r\n");
    puts_s("  wifictl connect <ssid> [pass] [wep]   - Connect to Open / WEP / WPA2-PSK AP\r\n");
    puts_s("  wifictl disconnect                    - Disconnect from current AP\r\n");
    puts_s("  wifictl save                          - Save active profile for boot auto-connect\r\n");
    puts_s("  wifictl forget                        - Clear saved boot Wi-Fi profile\r\n");
}

void mainCRTStartup(void)
{
    g_out = GetStdHandle(STD_OUTPUT_HANDLE);
    g_drv = CreateFileA("\\\\.\\RTL8187B", GENERIC_READ | GENERIC_WRITE,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0u, 0);
    if (g_drv == INVALID_HANDLE_VALUE) {
        puts_s("ERROR: Cannot open \\\\.\\RTL8187B (is RTL8187B.SYS installed via Network Control Panel?).\r\n");
        ExitProcess(1u);
    }

    static char cmd_copy[512];
    char *raw = GetCommandLineA();
    DWORD ci = 0u;
    while (raw && raw[ci] && ci < 510u) { cmd_copy[ci] = raw[ci]; ci++; }
    cmd_copy[ci] = 0;

    char *argv[12];
    DWORD argc = split_args(cmd_copy, argv, 12u);
    int rc = 0;

    if (argc <= 1u || str_eq_i(argv[1], "status")) {
        rc = cmd_status();
    } else if (str_eq_i(argv[1], "scan")) {
        rc = cmd_scan();
    } else if (str_eq_i(argv[1], "connect")) {
        rc = cmd_connect(argc, argv);
    } else if (str_eq_i(argv[1], "disconnect")) {
        DWORD ret = 0u;
        DeviceIoControl(g_drv, IOCTL_WIFI_DISCONNECT, 0, 0u, 0, 0u, &ret, 0);
        Sleep(100u);
        puts_s("Disconnected.\r\n");
    } else if (str_eq_i(argv[1], "rf") && argc >= 3u) {
        ULONG v = str_eq_i(argv[2], "on") ? 1u : (str_eq_i(argv[2], "off") ? 0u : 2u);
        if (v == 2u) {
            show_usage();
            rc = 1;
        } else {
            ULONG out_v = 0u;
            DWORD ret = 0u;
            DeviceIoControl(g_drv, IOCTL_WIFI_RF_CTRL, &v, 4u, &out_v, 4u, &ret, 0);
            if (v == 1u) Sleep(600u);
            else         Sleep(150u);
            rc = cmd_status();
        }
    } else if (str_eq_i(argv[1], "save")) {
        ULONG cmd = 1u;
        DWORD ret = 0u;
        if (DeviceIoControl(g_drv, IOCTL_WIFI_PROFILE, &cmd, 4u, 0, 0u, &ret, 0))
            puts_s("Saved active Wi-Fi profile to Services\\Rtl8187b\\Parameters (auto-connect at boot).\r\n");
        else {
            puts_s("ERROR: Failed to save profile (connect to a network first).\r\n");
            rc = 2;
        }
    } else if (str_eq_i(argv[1], "forget")) {
        ULONG cmd = 2u;
        DWORD ret = 0u;
        DeviceIoControl(g_drv, IOCTL_WIFI_PROFILE, &cmd, 4u, 0, 0u, &ret, 0);
        puts_s("Cleared saved boot Wi-Fi profile.\r\n");
    } else {
        show_usage();
        rc = 1;
    }

    CloseHandle(g_drv);
    ExitProcess((DWORD)rc);
}
