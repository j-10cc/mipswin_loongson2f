/* ACTEST.EXE — User-mode verification tool for CS5536AC.SYS (Yeeloong 8089B NT 3.51 MIPS).
 * Opens \\.\CS5536AC0, prints hardware/ALC203 codec status, plays 440 Hz + 880 Hz test tones,
 * and prints updated IRQ 9 & DMA byte counters.
 */
#include <stdint.h>

typedef uint32_t DWORD, BOOL;
typedef void    *HANDLE, *LPVOID;

#define INVALID_HANDLE_VALUE ((HANDLE)(uintptr_t)0xffffffffu)
#define STD_OUTPUT_HANDLE    ((DWORD)0xfffffff5u)
#define GENERIC_READ         0x80000000u
#define GENERIC_WRITE        0x40000000u
#define OPEN_EXISTING        3u

#define IOCTL_CS5536_PLAY_TONE  0x80002008u
#define IOCTL_CS5536_GET_STATUS 0x8000200Cu

extern HANDLE GetStdHandle(DWORD nStdHandle);
extern HANDLE CreateFileA(const char *name, DWORD access, DWORD share, LPVOID sec,
                          DWORD disp, DWORD flags, HANDLE tmpl);
extern BOOL   DeviceIoControl(HANDLE h, DWORD code, LPVOID in_buf, DWORD in_sz,
                              LPVOID out_buf, DWORD out_sz, DWORD *ret, LPVOID ovl);
extern BOOL   WriteFile(HANDLE h, const void *buf, DWORD len, DWORD *written, LPVOID ovl);
extern BOOL   CloseHandle(HANDLE h);
extern void   ExitProcess(DWORD code);

static HANDLE g_out;

static void puts_raw(const char *s)
{
    DWORD n = 0;
    while (s[n]) n++;
    DWORD w = 0;
    WriteFile(g_out, s, n, &w, 0);
}

static void put_hex(DWORD v)
{
    char buf[11];
    buf[0] = '0'; buf[1] = 'x';
    const char *hex = "0123456789ABCDEF";
    for (int i = 0; i < 8; ++i)
        buf[2 + i] = hex[(v >> (28 - i * 4)) & 0xfu];
    buf[10] = 0;
    puts_raw(buf);
}

static void put_dec(DWORD v)
{
    char buf[16];
    int i = 15;
    buf[i] = 0;
    if (v == 0) {
        buf[--i] = '0';
    } else {
        while (v > 0 && i > 0) {
            buf[--i] = (char)('0' + (v % 10u));
            v /= 10u;
        }
    }
    puts_raw(&buf[i]);
}

void mainCRTStartup(void)
{
    g_out = GetStdHandle(STD_OUTPUT_HANDLE);
    puts_raw("CS5536 AC'97 / ALC203 Audio Test (Yeeloong 8089B)\r\n");

    HANDLE h = CreateFileA("\\\\.\\CS5536AC0", GENERIC_READ | GENERIC_WRITE,
                           0, 0, OPEN_EXISTING, 0, 0);
    if (h == INVALID_HANDLE_VALUE) {
        puts_raw("ERROR: Cannot open \\\\.\\CS5536AC0 (run 'net start cs5536ac' first)\r\n");
        ExitProcess(1);
    }

    DWORD st[5] = { 0, 0, 0, 0, 0 };
    DWORD ret = 0;
    if (!DeviceIoControl(h, IOCTL_CS5536_GET_STATUS, 0, 0, st, sizeof(st), &ret, 0)) {
        puts_raw("ERROR: IOCTL_CS5536_GET_STATUS failed\r\n");
        CloseHandle(h);
        ExitProcess(2);
    }

    puts_raw("  hw_present  = "); put_dec(st[0]); puts_raw("\r\n");
    puts_raw("  codec_id    = "); put_hex(st[1]);
    if ((st[1] >> 8) == 0x00414c47u) puts_raw(" (Realtek ALC203 OK!)");
    puts_raw("\r\n");
    puts_raw("  sample_rate = "); put_dec(st[4]); puts_raw(" Hz\r\n");
    puts_raw("  irq_count   = "); put_dec(st[2]); puts_raw("\r\n");

    puts_raw("Playing 440 Hz (400 ms) + 880 Hz (400 ms) test tones...\r\n");
    DWORD tone1[2] = { 440u, 400u };
    DWORD tone2[2] = { 880u, 400u };
    DeviceIoControl(h, IOCTL_CS5536_PLAY_TONE, tone1, sizeof(tone1), 0, 0, &ret, 0);
    DeviceIoControl(h, IOCTL_CS5536_PLAY_TONE, tone2, sizeof(tone2), 0, 0, &ret, 0);

    if (DeviceIoControl(h, IOCTL_CS5536_GET_STATUS, 0, 0, st, sizeof(st), &ret, 0)) {
        puts_raw("After tone:\r\n");
        puts_raw("  irq_count    = "); put_dec(st[2]); puts_raw("\r\n");
        puts_raw("  bytes_played = "); put_dec(st[3]); puts_raw("\r\n");
    }

    CloseHandle(h);
    ExitProcess(0);
}
