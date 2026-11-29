/* Lemote Yeeloong 8089B Power & KB3310B EC Control/Diagnostic CLI (ECCTL.EXE)
 * Usage:
 *   ecctl                  - Show EC telemetry (AC/battery/temp/fan/brightness)
 *   ecctl bright <0-8>     - Set LCD backlight brightness (0..8)
 *   ecctl dump <hex> [len] - Dump raw KB3310B EC registers (e.g. ecctl dump f4d0 32)
 *   ecctl read <hex>       - Read 1 byte from EC register
 *   ecctl write <hex> <val>- Write 1 byte to EC register
 *   ecctl poweroff         - Hardware power-off (yl2f89_shutdown)
 *   ecctl reboot           - Hardware reboot (KB3310B 0xF4EC=1)
 */
#include <stdint.h>

typedef uint8_t  BYTE;
typedef uint32_t DWORD, BOOL;
typedef void    *HANDLE, *PVOID;

#define INVALID_HANDLE_VALUE ((HANDLE)(uintptr_t)0xffffffffu)
#define STD_OUTPUT_HANDLE    ((DWORD)0xfffffff5u)
#define GENERIC_READ         0x80000000u
#define GENERIC_WRITE        0x40000000u
#define FILE_SHARE_READ      1u
#define FILE_SHARE_WRITE     2u
#define OPEN_EXISTING        3u
#define FILE_ATTRIBUTE_NORMAL 0x80u

#define IOCTL_YLPWR_EC_READ     0x80002100u
#define IOCTL_YLPWR_EC_WRITE    0x80002104u
#define IOCTL_YLPWR_GET_INFO    0x80002108u
#define IOCTL_YLPWR_SET_BRIGHT  0x8000210Cu
#define IOCTL_YLPWR_POWEROFF    0x80002110u
#define IOCTL_YLPWR_REBOOT      0x80002114u
#define IOCTL_YLPWR_GET_CACHE   0x80002118u

extern HANDLE GetStdHandle(DWORD nStdHandle);
extern BOOL   WriteFile(HANDLE h, const void *buf, DWORD len, DWORD *written, PVOID ovl);
extern HANDLE CreateFileA(const char *name, DWORD access, DWORD share, PVOID sa,
                          DWORD disp, DWORD flags, HANDLE tmpl);
extern BOOL   DeviceIoControl(HANDLE h, DWORD code, PVOID inb, DWORD inl,
                              PVOID outb, DWORD outl, DWORD *ret, PVOID ovl);
extern BOOL   CloseHandle(HANDLE h);
extern char  *GetCommandLineA(void);
extern void   ExitProcess(DWORD code);

static HANDLE g_out;

static void puts_s(const char *s)
{
    DWORD n = 0u, w = 0u;
    while (s[n]) n++;
    WriteFile(g_out, s, n, &w, 0);
}

static void put_hex(DWORD v, DWORD digits)
{
    static const char hx[] = "0123456789ABCDEF";
    char buf[10];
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

static int str_eq(const char *a, const char *b)
{
    while (*a && *b) {
        char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a;
        char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
        if (ca != cb) return 0;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

static DWORD parse_hex(const char *s)
{
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    DWORD v = 0u;
    while (*s) {
        char c = *s++;
        DWORD d;
        if (c >= '0' && c <= '9') d = (DWORD)(c - '0');
        else if (c >= 'a' && c <= 'f') d = 10u + (DWORD)(c - 'a');
        else if (c >= 'A' && c <= 'F') d = 10u + (DWORD)(c - 'A');
        else break;
        v = (v << 4) | d;
    }
    return v;
}

static DWORD parse_dec(const char *s)
{
    DWORD v = 0u;
    while (*s >= '0' && *s <= '9') { v = v * 10u + (DWORD)(*s - '0'); s++; }
    return v;
}

static DWORD split_args(char *cmd, char *argv[], DWORD max_args)
{
    DWORD argc = 0u;
    char *p = cmd;
    while (*p && argc < max_args) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        if (*p == '"') {
            p++;
            argv[argc++] = p;
            while (*p && *p != '"') p++;
        } else {
            argv[argc++] = p;
            while (*p && *p != ' ' && *p != '\t') p++;
        }
        if (*p) *p++ = 0;
    }
    return argc;
}

void mainCRTStartup(void)
{
    g_out = GetStdHandle(STD_OUTPUT_HANDLE);
    char cmdbuf[256];
    const char *raw = GetCommandLineA();
    DWORD ci = 0u;
    while (raw && raw[ci] && ci < 255u) { cmdbuf[ci] = raw[ci]; ci++; }
    cmdbuf[ci] = 0;
    char *argv[8];
    DWORD argc = split_args(cmdbuf, argv, 8u);

    HANDLE h = CreateFileA("\\\\.\\YLPOWER0", GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, 0,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) {
        puts_s("ERROR: Cannot open \\\\.\\YLPOWER0 (run 'net start ylpower' first)\r\n");
        ExitProcess(1u);
    }

    DWORD rc = 0u;
    DWORD ret = 0u;
    if (argc < 2u || str_eq(argv[1], "status")) {
        DWORD info[16];
        if (!DeviceIoControl(h, IOCTL_YLPWR_GET_INFO, 0, 0, info, sizeof(info), &ret, 0) || ret < sizeof(info)) {
            puts_s("ERROR: IOCTL_YLPWR_GET_INFO failed\r\n");
            CloseHandle(h);
            ExitProcess(2u);
        }
        puts_s("Yeeloong 8089B Power / KB3310B EC Status:\r\n");
        puts_s("  ec_present   = "); put_dec(info[0]); puts_s("\r\n");
        puts_s("  brightness   = "); put_dec(info[1]); puts_s(" (0..8, reg 0xF4F5)\r\n");
        puts_s("  backlight    = 0x"); put_hex(info[2], 2u); puts_s(" (reg 0xF4F4)\r\n");
        puts_s("  cpu_temp     = "); put_dec(info[3]); puts_s(" C (reg 0xF458)\r\n");
        puts_s("  fan_auto/ctl = 0x"); put_hex(info[4], 2u); puts_s(" / 0x"); put_hex(info[5], 2u);
        puts_s("  fan_spd=0x"); put_hex(info[7], 4u); puts_s("\r\n");
        puts_s("  ac_bat_pwr   = 0x"); put_hex(info[8], 2u);
        puts_s("  bat_sts=0x"); put_hex(info[9], 2u);
        puts_s("  bat_chg=0x"); put_hex(info[10], 2u); puts_s("\r\n");
        puts_s("  bat_volt     = "); put_dec(info[11]); puts_s(" mV  bat_curr=");
        put_dec(info[12]); puts_s("\r\n");
        puts_s("  bat_cap/full = "); put_dec(info[13]); puts_s(" / "); put_dec(info[14]); puts_s("\r\n");
        puts_s("  cpu_gpiodata = 0x"); put_hex(info[15], 8u); puts_s("\r\n");
        DWORD cinfo[4];
        if (DeviceIoControl(h, IOCTL_YLPWR_GET_CACHE, 0, 0, cinfo, sizeof(cinfo), &ret, 0) && cinfo[0]) {
            DWORD tot = cinfo[2] + cinfo[3];
            DWORD pct = 0u;
            if (tot)
                pct = (cinfo[2] > 40000000u) ? (cinfo[2] / ((tot / 100u) ? (tot / 100u) : 1u))
                                             : ((cinfo[2] * 100u) / tot);
            puts_s("  M3 TLB color = mode "); put_dec(cinfo[1]);
            puts_s("  same="); put_dec(cinfo[2]);
            puts_s("  uncached="); put_dec(cinfo[3]);
            puts_s("  same_color_ratio="); put_dec(pct); puts_s("%\r\n");
        }
    } else if (str_eq(argv[1], "cache")) {
        DWORD cinfo[4];
        if (!DeviceIoControl(h, IOCTL_YLPWR_GET_CACHE, 0, 0, cinfo, sizeof(cinfo), &ret, 0) || ret < sizeof(cinfo)) {
            puts_s("ERROR: IOCTL_YLPWR_GET_CACHE failed (please update YLPOWER.SYS and reboot).\r\n");
            rc = 2u;
        } else if (cinfo[0]) {
            DWORD tot = cinfo[2] + cinfo[3];
            DWORD pct = 0u;
            if (tot)
                pct = (cinfo[2] > 40000000u) ? (cinfo[2] / ((tot / 100u) ? (tot / 100u) : 1u))
                                             : ((cinfo[2] * 100u) / tot);
            puts_s("Loongson-2F M3 TLB Color-Aware Refill Telemetry:\r\n");
            puts_s("  cache_mode      = "); put_dec(cinfo[1]); puts_s(" (0=Uncached, 1=M3.1 KSEG0, 2=M3.2 Color-Aware)\r\n");
            puts_s("  same_color_cca3 = "); put_dec(cinfo[2]); puts_s("\r\n");
            puts_s("  uncached_cca2   = "); put_dec(cinfo[3]); puts_s("\r\n");
            puts_s("  same_color_rate = "); put_dec(pct); puts_s("%\r\n");
        } else {
            puts_s("ERROR: M3 cache telemetry block not found (please update NT8089B.ELF).\r\n");
            rc = 2u;
        }
    } else if (str_eq(argv[1], "bright") && argc >= 3u) {
        DWORD lvl = parse_dec(argv[2]);
        if (lvl > 8u) lvl = 8u;
        if (!DeviceIoControl(h, IOCTL_YLPWR_SET_BRIGHT, &lvl, 4u, 0, 0, &ret, 0)) {
            puts_s("ERROR: IOCTL_YLPWR_SET_BRIGHT failed\r\n");
            rc = 2u;
        } else {
            puts_s("Set LCD brightness = "); put_dec(lvl); puts_s("\r\n");
        }
    } else if (str_eq(argv[1], "dump") && argc >= 3u) {
        DWORD addr = parse_hex(argv[2]) & 0xffffu;
        DWORD len = (argc >= 4u) ? parse_dec(argv[3]) : 32u;
        if (len == 0u || len > 256u) len = 32u;
        DWORD req[2] = { addr, len };
        BYTE data[256];
        if (!DeviceIoControl(h, IOCTL_YLPWR_EC_READ, req, 8u, data, len, &ret, 0) || ret != len) {
            puts_s("ERROR: IOCTL_YLPWR_EC_READ failed\r\n");
            rc = 2u;
        } else {
            for (DWORD i = 0u; i < ret; i += 16u) {
                put_hex(addr + i, 4u); puts_s(": ");
                for (DWORD j = 0u; j < 16u && i + j < ret; ++j) {
                    put_hex(data[i + j], 2u); puts_s(" ");
                }
                puts_s("\r\n");
            }
        }
    } else if (str_eq(argv[1], "read") && argc >= 3u) {
        DWORD req[2] = { parse_hex(argv[2]) & 0xffffu, 1u };
        BYTE val = 0u;
        if (!DeviceIoControl(h, IOCTL_YLPWR_EC_READ, req, 8u, &val, 1u, &ret, 0) || ret != 1u) {
            puts_s("ERROR: IOCTL_YLPWR_EC_READ failed\r\n");
            rc = 2u;
        } else {
            puts_s("EC[0x"); put_hex(req[0], 4u); puts_s("] = 0x"); put_hex(val, 2u); puts_s("\r\n");
        }
    } else if (str_eq(argv[1], "write") && argc >= 4u) {
        DWORD req[2] = { parse_hex(argv[2]) & 0xffffu, parse_hex(argv[3]) & 0xffu };
        if (!DeviceIoControl(h, IOCTL_YLPWR_EC_WRITE, req, 8u, 0, 0, &ret, 0)) {
            puts_s("ERROR: IOCTL_YLPWR_EC_WRITE failed\r\n");
            rc = 2u;
        } else {
            puts_s("Wrote EC[0x"); put_hex(req[0], 4u); puts_s("] = 0x"); put_hex(req[1], 2u); puts_s("\r\n");
        }
    } else if (str_eq(argv[1], "poweroff")) {
        puts_s("Triggering Yeeloong 8089B hardware power-off...\r\n");
        if (!DeviceIoControl(h, IOCTL_YLPWR_POWEROFF, 0, 0, 0, 0, &ret, 0)) {
            puts_s("ERROR: IOCTL_YLPWR_POWEROFF failed\r\n");
            rc = 2u;
        }
    } else if (str_eq(argv[1], "reboot")) {
        puts_s("Triggering KB3310B EC hardware reboot...\r\n");
        if (!DeviceIoControl(h, IOCTL_YLPWR_REBOOT, 0, 0, 0, 0, &ret, 0)) {
            puts_s("ERROR: IOCTL_YLPWR_REBOOT failed\r\n");
            rc = 2u;
        }
    } else {
        puts_s("Usage: ecctl [status | cache | bright <0-8> | dump <hex> [len] | read <hex> | write <hex> <val> | poweroff | reboot]\r\n");
        if (argc >= 2u && !str_eq(argv[1], "help") && !str_eq(argv[1], "/?"))
            rc = 1u;
    }

    CloseHandle(h);
    ExitProcess(rc);
}
