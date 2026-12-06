/* NT 4.0 Unified MME Audio Suite Verification Tool (WAVTEST.EXE) for Yeeloong 8089B
 * Verifies all 4 MME subsystems in CS5536AC.DLL + CS5536AC.SYS:
 *   1. Mixer   (mxdMessage): Master / Wave / SW Synth / Mic / Recording controls
 *   2. WaveOut (wodMessage): TADA.WAV playback
 *   3. MIDI    (modMessage): Polyphonic GM arpeggio + MCISEQ CANYON.MID playback
 *   4. WaveIn  (widMessage): 22.05 kHz 16-bit stereo capture (+ 'wavtest loopback' 3s mic->speaker test)
 *
 * Usage:
 *   wavtest            — Run full automated 4-part suite (Mixer + WaveOut + MIDI + WaveIn)
 *   wavtest loopback   — Record 3 seconds from Microphone and play back immediately
 *   wavtest midi       — Play 5 seconds of %SystemRoot%\Media\CANYON.MID via MCI Sequencer
 *   wavtest vol <0..100> — Set system Master Volume percentage
 */
#include <stdint.h>

typedef uint8_t  BYTE;
typedef uint16_t WORD, WCHAR;
typedef uint32_t DWORD, UINT, BOOL;
typedef void    *HANDLE, *PVOID;

#define TRUE              1u
#define FALSE             0u
#define STD_OUTPUT_HANDLE ((DWORD)0xfffffff5u)
#define SND_SYNC          0x00000000u
#define SND_FILENAME      0x00020000u
#define WHDR_DONE         0x00000001u

typedef struct {
    WORD  wFormatTag;
    WORD  nChannels;
    DWORD nSamplesPerSec;
    DWORD nAvgBytesPerSec;
    WORD  nBlockAlign;
    WORD  wBitsPerSample;
    WORD  cbSize;
} WAVEFORMATEX;

typedef struct {
    BYTE  *lpData;
    DWORD  dwBufferLength;
    DWORD  dwBytesRecorded;
    DWORD  dwUser;
    DWORD  dwFlags;
    DWORD  dwLoops;
    void  *lpNext;
    DWORD  reserved;
} WAVEHDR;

typedef struct { WORD wMid, wPid; DWORD vVer; WCHAR szPname[32]; DWORD dwFormats; WORD wCh, wRes; DWORD dwSup; } WAVEOUTCAPSW;
typedef struct { WORD wMid, wPid; DWORD vVer; WCHAR szPname[32]; DWORD dwFormats; WORD wCh, wRes; } WAVEINCAPSW;
typedef struct { WORD wMid, wPid; DWORD vVer; WCHAR szPname[32]; WORD wTech, wVoices, wNotes, wChMask; DWORD dwSup; } MIDIOUTCAPSW;
typedef struct { WORD wMid, wPid; DWORD vVer; WCHAR szPname[32]; DWORD fdwSup, cDest; } MIXERCAPSW;

typedef struct {
    DWORD cbStruct, dwDestination, dwSource, dwLineID, fdwLine, dwUser, dwComponentType, cChannels, cConnections, cControls;
    WCHAR szShortName[16], szName[64];
    struct { DWORD dwType, dwDeviceID; WORD wMid, wPid; DWORD vVer; WCHAR szPname[32]; } Target;
} MIXERLINEW;

typedef struct {
    DWORD cbStruct, dwControlID, dwControlType, fdwControl, cMultipleItems;
    WCHAR szShortName[16], szName[64];
    DWORD Bounds[6], Metrics[6];
} MIXERCONTROLW;

typedef struct {
    DWORD cbStruct, dwLineID, dwControlID, cControls, cbmxctrl;
    MIXERCONTROLW *pamxctrl;
} MIXERLINECONTROLSW;

typedef struct {
    DWORD cbStruct, dwControlID, cChannels, cMultipleItems, cbDetails;
    PVOID paDetails;
} MIXERCONTROLDETAILS;

extern HANDLE GetStdHandle(DWORD nStdHandle);
extern BOOL   WriteFile(HANDLE h, const void *buf, DWORD len, DWORD *written, PVOID ovl);
extern char  *GetCommandLineA(void);
extern UINT   GetWindowsDirectoryA(char *lpBuffer, UINT uSize);
extern void   Sleep(DWORD ms);
extern void   ExitProcess(DWORD code);

extern UINT   waveOutGetNumDevs(void);
extern UINT   waveOutGetDevCapsW(UINT id, WAVEOUTCAPSW *p, UINT cb);
extern UINT   waveOutOpen(HANDLE *ph, UINT id, const WAVEFORMATEX *fmt, DWORD cb, DWORD inst, DWORD flags);
extern UINT   waveOutPrepareHeader(HANDLE h, WAVEHDR *hdr, UINT cb);
extern UINT   waveOutWrite(HANDLE h, WAVEHDR *hdr, UINT cb);
extern UINT   waveOutUnprepareHeader(HANDLE h, WAVEHDR *hdr, UINT cb);
extern UINT   waveOutClose(HANDLE h);
extern BOOL   PlaySoundA(const char *pszSound, HANDLE hmod, DWORD fdwSound);

extern UINT   waveInGetNumDevs(void);
extern UINT   waveInGetDevCapsW(UINT id, WAVEINCAPSW *p, UINT cb);
extern UINT   waveInOpen(HANDLE *ph, UINT id, const WAVEFORMATEX *fmt, DWORD cb, DWORD inst, DWORD flags);
extern UINT   waveInPrepareHeader(HANDLE h, WAVEHDR *hdr, UINT cb);
extern UINT   waveInAddBuffer(HANDLE h, WAVEHDR *hdr, UINT cb);
extern UINT   waveInStart(HANDLE h);
extern UINT   waveInStop(HANDLE h);
extern UINT   waveInReset(HANDLE h);
extern UINT   waveInUnprepareHeader(HANDLE h, WAVEHDR *hdr, UINT cb);
extern UINT   waveInClose(HANDLE h);

extern UINT   mixerGetNumDevs(void);
extern UINT   mixerGetDevCapsW(UINT id, MIXERCAPSW *p, UINT cb);
extern UINT   mixerOpen(HANDLE *ph, UINT id, DWORD cb, DWORD inst, DWORD flags);
extern UINT   mixerGetLineInfoW(HANDLE h, MIXERLINEW *ml, DWORD flags);
extern UINT   mixerGetLineControlsW(HANDLE h, MIXERLINECONTROLSW *mlc, DWORD flags);
extern UINT   mixerGetControlDetailsW(HANDLE h, MIXERCONTROLDETAILS *mcd, DWORD flags);
extern UINT   mixerSetControlDetails(HANDLE h, MIXERCONTROLDETAILS *mcd, DWORD flags);
extern UINT   mixerClose(HANDLE h);

extern UINT   midiOutGetNumDevs(void);
extern UINT   midiOutGetDevCapsW(UINT id, MIDIOUTCAPSW *p, UINT cb);
extern UINT   midiOutOpen(HANDLE *ph, UINT id, DWORD cb, DWORD inst, DWORD flags);
extern UINT   midiOutShortMsg(HANDLE h, DWORD msg);
extern UINT   midiOutClose(HANDLE h);
extern DWORD  mciSendStringA(const char *cmd, char *retStr, UINT cchRet, HANDLE cb);

static HANDLE g_out;
static BYTE   g_rec_buf[264600]; /* 3 seconds at 22050 Hz 16-bit stereo */

static void mem_zero(void *p, DWORD n)
{
    BYTE *b = (BYTE *)p;
    while (n--) *b++ = 0u;
}

static void puts_s(const char *s)
{
    DWORD n = 0u, w = 0u;
    while (s[n]) n++;
    WriteFile(g_out, s, n, &w, 0);
}

static void puts_w(const WCHAR *ws)
{
    char buf[80];
    DWORD i = 0u;
    while (i < 79u && ws[i]) {
        buf[i] = (ws[i] < 128u) ? (char)ws[i] : '?';
        i++;
    }
    buf[i] = 0;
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

static int str_eq_ci(const char *a, const char *b)
{
    while (*a && *b) {
        char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a;
        char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
        if (ca != cb) return 0;
        a++; b++;
    }
    return (*a == 0 && *b == 0);
}

static void build_media_path(char *out, const char *rel)
{
    UINT wlen = GetWindowsDirectoryA(out, 200u);
    if (wlen == 0u || wlen >= 200u) {
        const char *fb = "C:\\WINNT";
        wlen = 0u;
        while (fb[wlen]) { out[wlen] = fb[wlen]; wlen++; }
    }
    if (wlen > 0u && out[wlen - 1u] != '\\')
        out[wlen++] = '\\';
    for (UINT i = 0u; rel[i]; ++i)
        out[wlen++] = rel[i];
    out[wlen] = 0;
}

static int test_mixer(int set_pct)
{
    puts_s("[1/4] Mixer (mxdMessage / SNDVOL32):\r\n");
    UINT n = mixerGetNumDevs();
    puts_s("  mixerGetNumDevs() = "); put_dec(n); puts_s("\r\n");
    if (n == 0u) return 1;

    MIXERCAPSW caps;
    mem_zero(&caps, sizeof(caps));
    if (mixerGetDevCapsW(0u, &caps, sizeof(caps)) != 0u) return 1;
    puts_s("  Mixer 0: "); puts_w(caps.szPname);
    puts_s(" (destinations="); put_dec(caps.cDest); puts_s(")\r\n");

    HANDLE hmx = 0;
    if (mixerOpen(&hmx, 0u, 0u, 0u, 0u) != 0u) return 1;

    MIXERLINEW ml;
    mem_zero(&ml, sizeof(ml));
    ml.cbStruct = sizeof(ml);
    ml.dwComponentType = 4u; /* DST_SPEAKERS */
    if (mixerGetLineInfoW(hmx, &ml, 3u) != 0u) { mixerClose(hmx); return 1; }

    MIXERCONTROLW mc;
    mem_zero(&mc, sizeof(mc));
    MIXERLINECONTROLSW mlc;
    mem_zero(&mlc, sizeof(mlc));
    mlc.cbStruct = sizeof(mlc);
    mlc.dwLineID = ml.dwLineID;
    mlc.dwControlID = 0x50030001u; /* VOLUME */
    mlc.cControls = 1u;
    mlc.cbmxctrl = sizeof(mc);
    mlc.pamxctrl = &mc;
    if (mixerGetLineControlsW(hmx, &mlc, 2u) != 0u) { mixerClose(hmx); return 1; }

    DWORD lr[2] = { 0u, 0u };
    MIXERCONTROLDETAILS mcd;
    mem_zero(&mcd, sizeof(mcd));
    mcd.cbStruct = sizeof(mcd);
    mcd.dwControlID = mc.dwControlID;
    mcd.cChannels = 2u;
    mcd.cbDetails = 4u;
    mcd.paDetails = lr;
    if (mixerGetControlDetailsW(hmx, &mcd, 0u) != 0u) { mixerClose(hmx); return 1; }
    puts_s("  Master Volume L/R = "); put_dec(lr[0]); puts_s(" / "); put_dec(lr[1]);

    if (set_pct >= 0) {
        DWORD v = ((DWORD)set_pct * 65535u) / 100u;
        lr[0] = v; lr[1] = v;
        mixerSetControlDetails(hmx, &mcd, 0u);
        puts_s(" -> Set to "); put_dec((DWORD)set_pct); puts_s("%");
    } else {
        /* Round-trip check */
        DWORD save0 = lr[0], save1 = lr[1];
        lr[0] = 49152u; lr[1] = 49152u;
        mixerSetControlDetails(hmx, &mcd, 0u);
        lr[0] = 0u; lr[1] = 0u;
        mixerGetControlDetailsW(hmx, &mcd, 0u);
        int ok = (lr[0] == 49152u && lr[1] == 49152u);
        lr[0] = save0; lr[1] = save1;
        mixerSetControlDetails(hmx, &mcd, 0u);
        puts_s(ok ? " (Set/Get OK!)\r\n" : " (Set/Get FAILED!)\r\n");
        mixerClose(hmx);
        return ok ? 0 : 1;
    }
    puts_s("\r\n");
    mixerClose(hmx);
    return 0;
}

static int test_waveout(void)
{
    puts_s("[2/4] WaveOut (wodMessage):\r\n");
    UINT ndevs = waveOutGetNumDevs();
    puts_s("  waveOutGetNumDevs() = "); put_dec(ndevs); puts_s("\r\n");
    if (ndevs == 0u) return 1;
    WAVEOUTCAPSW caps;
    mem_zero(&caps, sizeof(caps));
    if (waveOutGetDevCapsW(0u, &caps, sizeof(caps)) == 0u) {
        puts_s("  WaveOut 0: "); puts_w(caps.szPname); puts_s("\r\n");
    }
    char wav[260];
    build_media_path(wav, "Media\\TADA.WAV");
    puts_s("  PlaySoundA: "); puts_s(wav); puts_s(" ... ");
    BOOL ok = PlaySoundA(wav, 0, SND_FILENAME | SND_SYNC);
    puts_s(ok ? "OK!\r\n" : "FAILED!\r\n");
    return ok ? 0 : 1;
}

static int test_midi(DWORD mci_ms)
{
    puts_s("[3/4] MIDI Synth (modMessage + MCI Sequencer):\r\n");
    UINT ndevs = midiOutGetNumDevs();
    puts_s("  midiOutGetNumDevs() = "); put_dec(ndevs); puts_s("\r\n");
    if (ndevs == 0u) return 1;
    MIDIOUTCAPSW caps;
    mem_zero(&caps, sizeof(caps));
    if (midiOutGetDevCapsW(0u, &caps, sizeof(caps)) == 0u) {
        puts_s("  MIDI 0: "); puts_w(caps.szPname);
        puts_s(" (voices="); put_dec(caps.wVoices); puts_s(")\r\n");
    }

    HANDLE hm = 0;
    if (midiOutOpen(&hm, 0u, 0u, 0u, 0u) != 0u) {
        puts_s("  midiOutOpen FAILED!\r\n");
        return 1;
    }
    puts_s("  Direct GM Chord + Drum test ... ");
    midiOutShortMsg(hm, 0x000000C0u); /* Ch0 Acoustic Grand Piano */
    midiOutShortMsg(hm, 0x00643C90u); /* C4 */
    midiOutShortMsg(hm, 0x00644090u); /* E4 */
    midiOutShortMsg(hm, 0x00644390u); /* G4 */
    midiOutShortMsg(hm, 0x00702499u); /* Ch10 Kick Drum */
    Sleep(220u);
    midiOutShortMsg(hm, 0x00684890u); /* C5 */
    midiOutShortMsg(hm, 0x00682699u); /* Ch10 Snare */
    Sleep(260u);
    midiOutShortMsg(hm, 0x00003C80u);
    midiOutShortMsg(hm, 0x00004080u);
    midiOutShortMsg(hm, 0x00004380u);
    midiOutShortMsg(hm, 0x00004880u);
    midiOutClose(hm);
    puts_s("OK!\r\n");

    char mid_path[260];
    build_media_path(mid_path, "Media\\CANYON.MID");
    char cmd_open[320];
    const char *pfx = "open \"";
    const char *sfx = "\" type sequencer alias mtest";
    DWORD k = 0u;
    for (DWORD i = 0u; pfx[i]; ++i) cmd_open[k++] = pfx[i];
    for (DWORD i = 0u; mid_path[i]; ++i) cmd_open[k++] = mid_path[i];
    for (DWORD i = 0u; sfx[i]; ++i) cmd_open[k++] = sfx[i];
    cmd_open[k] = 0;

    puts_s("  MCI Sequencer: "); puts_s(mid_path); puts_s(" ... ");
    if (mciSendStringA(cmd_open, 0, 0u, 0) != 0u) {
        puts_s("OPEN FAILED!\r\n");
        return 1;
    }
    if (mciSendStringA("play mtest", 0, 0u, 0) != 0u) {
        mciSendStringA("close mtest", 0, 0u, 0);
        puts_s("PLAY FAILED!\r\n");
        return 1;
    }
    Sleep(mci_ms);
    mciSendStringA("stop mtest", 0, 0u, 0);
    mciSendStringA("close mtest", 0, 0u, 0);
    puts_s("OK!\r\n");
    return 0;
}

static int test_wavein(BOOL play_back)
{
    puts_s("[4/4] WaveIn Recording (widMessage):\r\n");
    UINT ndevs = waveInGetNumDevs();
    puts_s("  waveInGetNumDevs() = "); put_dec(ndevs); puts_s("\r\n");
    if (ndevs == 0u) return 1;
    WAVEINCAPSW caps;
    mem_zero(&caps, sizeof(caps));
    if (waveInGetDevCapsW(0u, &caps, sizeof(caps)) == 0u) {
        puts_s("  WaveIn 0: "); puts_w(caps.szPname); puts_s("\r\n");
    }

    WAVEFORMATEX fmt;
    fmt.wFormatTag = 1u;
    fmt.nChannels = 2u;
    fmt.nSamplesPerSec = 22050u;
    fmt.wBitsPerSample = 16u;
    fmt.nBlockAlign = 4u;
    fmt.nAvgBytesPerSec = 88200u;
    fmt.cbSize = 0u;

    DWORD want_bytes = play_back ? 264600u : 22052u; /* 3.0s vs 0.25s */
    HANDLE hwi = 0;
    if (waveInOpen(&hwi, 0u, &fmt, 0u, 0u, 0u) != 0u) {
        puts_s("  waveInOpen FAILED!\r\n");
        return 1;
    }

    WAVEHDR hdr;
    mem_zero(&hdr, sizeof(hdr));
    mem_zero(g_rec_buf, want_bytes);
    hdr.lpData = g_rec_buf;
    hdr.dwBufferLength = want_bytes;

    waveInPrepareHeader(hwi, &hdr, sizeof(hdr));
    waveInAddBuffer(hwi, &hdr, sizeof(hdr));
    puts_s(play_back ? "  Recording 3 seconds from Microphone (speak now!)... " : "  Capturing 250 ms PCM... ");
    waveInStart(hwi);

    for (DWORD t = 0u; t < 400u; ++t) {
        if (hdr.dwFlags & WHDR_DONE)
            break;
        Sleep(15u);
    }
    waveInStop(hwi);
    waveInReset(hwi);
    waveInUnprepareHeader(hwi, &hdr, sizeof(hdr));
    waveInClose(hwi);

    int32_t peak = 0;
    const int16_t *s16 = (const int16_t *)g_rec_buf;
    DWORD nsamp = hdr.dwBytesRecorded >> 1;
    for (DWORD i = 0u; i < nsamp; ++i) {
        int32_t v = s16[i];
        if (v < 0) v = -v;
        if (v > peak) peak = v;
    }

    puts_s("recorded="); put_dec(hdr.dwBytesRecorded);
    puts_s(" B, peak="); put_dec((DWORD)peak);
    if (hdr.dwBytesRecorded == 0u) {
        puts_s(" FAILED!\r\n");
        return 1;
    }
    puts_s(" OK!\r\n");

    if (play_back) {
        puts_s("  Playing back recorded audio... ");
        HANDLE hwo = 0;
        if (waveOutOpen(&hwo, 0u, &fmt, 0u, 0u, 0u) == 0u) {
            WAVEHDR ohdr;
            mem_zero(&ohdr, sizeof(ohdr));
            ohdr.lpData = g_rec_buf;
            ohdr.dwBufferLength = hdr.dwBytesRecorded;
            waveOutPrepareHeader(hwo, &ohdr, sizeof(ohdr));
            waveOutWrite(hwo, &ohdr, sizeof(ohdr));
            while (!(ohdr.dwFlags & WHDR_DONE))
                Sleep(20u);
            waveOutUnprepareHeader(hwo, &ohdr, sizeof(ohdr));
            waveOutClose(hwo);
            puts_s("OK!\r\n");
        }
    }
    return 0;
}

void mainCRTStartup(void)
{
    g_out = GetStdHandle(STD_OUTPUT_HANDLE);
    puts_s("Yeeloong 8089B NT 4.0 Full Audio Suite Test (WaveOut + WaveIn + Mixer + MIDI)\r\n");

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

    char arg1[64];
    DWORD ai = 0u;
    while (*p && *p != ' ' && *p != '\t' && ai < 63u) arg1[ai++] = *p++;
    arg1[ai] = 0;
    while (*p == ' ' || *p == '\t') p++;

    if (str_eq_ci(arg1, "loopback")) {
        ExitProcess((DWORD)test_wavein(TRUE));
    } else if (str_eq_ci(arg1, "midi")) {
        ExitProcess((DWORD)test_midi(5000u));
    } else if (str_eq_ci(arg1, "vol")) {
        DWORD pct = 0u;
        while (*p >= '0' && *p <= '9') { pct = pct * 10u + (DWORD)(*p - '0'); p++; }
        if (pct > 100u) pct = 100u;
        ExitProcess((DWORD)test_mixer((int)pct));
    }

    int errs = 0;
    errs += test_mixer(-1);
    errs += test_waveout();
    errs += test_midi(1200u);
    errs += test_wavein(FALSE);
    puts_s(errs == 0 ? "ALL 4 AUDIO SUBSYSTEMS PASSED!\r\n" : "AUDIO TEST REPORTED ERRORS!\r\n");
    ExitProcess((DWORD)errs);
}
