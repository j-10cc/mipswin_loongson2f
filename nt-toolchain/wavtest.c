/* M2.2 MME WaveOut Verification Tool (WAVTEST.EXE) for Windows NT 3.51 MIPS
 * Verifies WINMM.DLL -> CS5536AC.DLL -> \\.\CS5536AC0 end-to-end playback.
 */
#include <stdint.h>

typedef uint16_t WORD, WCHAR;
typedef uint32_t DWORD, UINT, BOOL;
typedef void    *HANDLE, *PVOID;

#define STD_OUTPUT_HANDLE ((DWORD)0xfffffff5u)
#define SND_SYNC          0x00000000u
#define SND_FILENAME      0x00020000u

typedef struct {
    WORD  wMid;
    WORD  wPid;
    DWORD vDriverVersion;
    WCHAR szPname[32];
    DWORD dwFormats;
    WORD  wChannels;
    WORD  wReserved1;
    DWORD dwSupport;
} WAVEOUTCAPSW;

extern HANDLE GetStdHandle(DWORD nStdHandle);
extern BOOL   WriteFile(HANDLE h, const void *buf, DWORD len, DWORD *written, PVOID ovl);
extern char  *GetCommandLineA(void);
extern void   ExitProcess(DWORD code);
extern UINT   waveOutGetNumDevs(void);
extern UINT   waveOutGetDevCapsW(UINT uDeviceID, WAVEOUTCAPSW *pwoc, UINT cbwoc);
extern BOOL   PlaySoundA(const char *pszSound, HANDLE hmod, DWORD fdwSound);

static HANDLE g_out;

static void puts_s(const char *s)
{
    DWORD n = 0u, w = 0u;
    while (s[n]) n++;
    WriteFile(g_out, s, n, &w, 0);
}

static void put_dec(DWORD v)
{
    char buf[16];
    DWORD i = 0u;
    if (v == 0u) { puts_s("0"); return; }
    while (v) { buf[i++] = (char)('0' + (v % 10u)); v /= 10u; }
    while (i--) { DWORD w = 0u; WriteFile(g_out, &buf[i], 1u, &w, 0); }
}

void mainCRTStartup(void)
{
    g_out = GetStdHandle(STD_OUTPUT_HANDLE);
    puts_s("Windows NT 3.51 MME WaveOut Test (CS5536AC.DLL)\r\n");

    UINT ndevs = waveOutGetNumDevs();
    puts_s("  waveOutGetNumDevs() = "); put_dec(ndevs); puts_s("\r\n");
    if (ndevs == 0u) {
        puts_s("ERROR: No MME WaveOut device registered (import CS5536AC.REG and reboot).\r\n");
        ExitProcess(1u);
    }

    WAVEOUTCAPSW caps;
    for (DWORD i = 0u; i < sizeof(caps); ++i) ((uint8_t *)&caps)[i] = 0u;
    UINT err = waveOutGetDevCapsW(0u, &caps, (UINT)sizeof(caps));
    if (err == 0u) {
        char name[34];
        DWORD k = 0u;
        while (k < 31u && caps.szPname[k]) {
            name[k] = (caps.szPname[k] < 128u) ? (char)caps.szPname[k] : '?';
            k++;
        }
        name[k] = 0;
        puts_s("  Device 0: "); puts_s(name); puts_s("\r\n");
    }

    const char *wav = "C:\\WINNT35\\TADA.WAV";
    char cmdbuf[256];
    const char *raw = GetCommandLineA();
    DWORD ci = 0u;
    while (raw && raw[ci] && ci < 255u) { cmdbuf[ci] = raw[ci]; ci++; }
    cmdbuf[ci] = 0;
    char *p = cmdbuf;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '"') { p++; while (*p && *p != '"') p++; if (*p) p++; }
    else { while (*p && *p != ' ' && *p != '\t') p++; }
    while (*p == ' ' || *p == '\t') p++;
    if (*p) wav = p;

    puts_s("  PlaySoundA: "); puts_s(wav); puts_s(" ... ");
    BOOL ok = PlaySoundA(wav, 0, SND_FILENAME | SND_SYNC);
    puts_s(ok ? "OK!\r\n" : "FAILED!\r\n");
    ExitProcess(ok ? 0u : 2u);
}
