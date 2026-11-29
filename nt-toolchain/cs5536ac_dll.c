/* AMD CS5536 AC'97 User-Mode MME WaveOut Driver (CS5536AC.DLL) for Windows NT 3.51 MIPS
 * Bridges WINMM.DLL (Control Panel Sounds, Media Player, PlaySound) -> \\.\CS5536AC0.
 */
#include <stdint.h>

typedef uint8_t  BYTE;
typedef uint16_t WORD, WCHAR;
typedef uint32_t DWORD, UINT, ULONG, BOOL;
typedef int32_t  LONG, LRESULT;
typedef void    *HANDLE, *PVOID, *HDRVR;

#define TRUE  1u
#define FALSE 0u
#define INVALID_HANDLE_VALUE ((HANDLE)(uintptr_t)0xffffffffu)
#define GENERIC_READ         0x80000000u
#define GENERIC_WRITE        0x40000000u
#define FILE_SHARE_READ      1u
#define FILE_SHARE_WRITE     2u
#define OPEN_EXISTING        3u
#define FILE_ATTRIBUTE_NORMAL 0x80u

/* DriverProc messages */
#define DRV_LOAD            0x0001u
#define DRV_ENABLE          0x0002u
#define DRV_OPEN            0x0003u
#define DRV_CLOSE           0x0004u
#define DRV_DISABLE         0x0005u
#define DRV_FREE            0x0006u
#define DRV_CONFIGURE       0x0007u
#define DRV_QUERYCONFIGURE  0x0008u

/* MME WaveOut messages */
#define WODM_GETNUMDEVS     3u
#define WODM_GETDEVCAPS     4u
#define WODM_OPEN           5u
#define WODM_CLOSE          6u
#define WODM_PREPARE        7u
#define WODM_UNPREPARE      8u
#define WODM_WRITE          9u
#define WODM_PAUSE          10u
#define WODM_RESTART        11u
#define WODM_RESET          12u
#define WODM_GETPOS         13u
#define WODM_GETPITCH       14u
#define WODM_SETPITCH       15u
#define WODM_GETVOLUME      16u
#define WODM_SETVOLUME      17u
#define WODM_GETPLAYBACKRATE 18u
#define WODM_SETPLAYBACKRATE 19u
#define WODM_BREAKLOOP      20u

#define WOM_OPEN            0x03BBu
#define WOM_CLOSE           0x03BCu
#define WOM_DONE            0x03BDu

#define MMSYSERR_NOERROR        0u
#define MMSYSERR_ERROR          1u
#define MMSYSERR_BADDEVICEID    2u
#define MMSYSERR_ALLOCATED      4u
#define MMSYSERR_INVALHANDLE    5u
#define MMSYSERR_NOTSUPPORTED   8u
#define MMSYSERR_INVALPARAM     11u
#define WAVERR_BADFORMAT        32u
#define WAVERR_STILLPLAYING     33u

#define WAVE_FORMAT_PCM         1u
#define WAVE_FORMAT_QUERY       0x0001u
#define WHDR_DONE               0x00000001u
#define WHDR_PREPARED           0x00000002u
#define WHDR_INQUEUE            0x00000010u

#define IOCTL_CS5536_SET_FORMAT 0x80002000u
#define IOCTL_CS5536_SET_VOLUME 0x80002004u
#define IOCTL_CS5536_GET_STATUS 0x8000200Cu
#define IOCTL_CS5536_STOP       0x80002010u
#define IOCTL_CS5536_GET_HWPOS  0x80002014u
#define RING_BYTES              65536u

typedef struct {
    WORD  wFormatTag;
    WORD  nChannels;
    DWORD nSamplesPerSec;
    DWORD nAvgBytesPerSec;
    WORD  nBlockAlign;
    WORD  wBitsPerSample;
} WAVEFORMATEX;

typedef struct {
    HANDLE        hWave;
    WAVEFORMATEX *lpFormat;
    DWORD         dwCallback;
    DWORD         dwInstance;
    DWORD         dnDevNode;
} WAVEOPENDESC;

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

typedef struct {
    DWORD wType;
    DWORD u;
} MMTIME;

/* WAVEOUTCAPSW (84 bytes on NT 3.51) */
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

/* Imports from KERNEL32.DLL and WINMM.DLL */
extern HANDLE CreateFileA(const char *name, DWORD access, DWORD share, PVOID sa,
                          DWORD disp, DWORD flags, HANDLE tmpl);
extern BOOL   CloseHandle(HANDLE h);
extern BOOL   DeviceIoControl(HANDLE h, DWORD code, PVOID inb, DWORD inl,
                              PVOID outb, DWORD outl, DWORD *ret, PVOID ovl);
extern BOOL   WriteFile(HANDLE h, const void *buf, DWORD len, DWORD *written, PVOID ovl);
extern void   Sleep(DWORD ms);
extern DWORD  GetTickCount(void);
extern BOOL   DriverCallback(DWORD dwCallback, DWORD dwFlags, HDRVR hDevice,
                             DWORD dwMsg, DWORD dwUser, DWORD dwParam1, DWORD dwParam2);

typedef struct {
    HANDLE hDev;
    HANDLE hWave;
    DWORD  dwCallback;
    DWORD  dwInstance;
    DWORD  dwFlags;
    DWORD  rate;
    WORD   channels;
    WORD   bits;
    DWORD  bytes_written;
    DWORD  out_bytes_total;
    DWORD  start_tick;
    DWORD  hw_present;
    DWORD  volume;
    BOOL   in_use;
} WOD_INST;

static WOD_INST g_inst;
static int16_t  g_conv_buf[4096]; /* 8 KiB stereo 16-bit chunk conversion buffer */

static void mem_zero(void *dst, DWORD n)
{
    BYTE *p = (BYTE *)dst;
    while (n--) *p++ = 0u;
}

static void wod_notify(WOD_INST *st, DWORD msg, DWORD p1, DWORD p2)
{
    if (st->dwCallback) {
        DriverCallback(st->dwCallback, st->dwFlags >> 16, st->hWave,
                       msg, st->dwInstance, p1, p2);
    }
}

static void wod_wait_ring_space(WOD_INST *st, DWORD max_buffered)
{
    if (!st->hw_present || st->out_bytes_total == 0u)
        return;
    /* Pace at exact 48 kHz 16-bit stereo rate = 192 bytes/ms using wall clock. */
    for (DWORD tries = 0u; tries < 2000u; ++tries) {
        DWORD elapsed_ms = GetTickCount() - st->start_tick;
        DWORD played_est = elapsed_ms * 192u;
        if (st->out_bytes_total <= played_est + max_buffered)
            return;
        Sleep(10u);
    }
}

static void wod_decode_frame(const BYTE *src, DWORD idx, WORD ch, WORD bits, int16_t *l, int16_t *r)
{
    DWORD bps = (bits == 8u) ? 1u : 2u;
    const BYTE *p = src + idx * bps * (DWORD)ch;
    if (bits == 8u) {
        *l = (int16_t)(((int32_t)p[0] - 128) << 8);
        *r = (ch >= 2u) ? (int16_t)(((int32_t)p[1] - 128) << 8) : *l;
    } else {
        *l = (int16_t)((WORD)p[0] | ((WORD)p[1] << 8));
        *r = (ch >= 2u) ? (int16_t)((WORD)p[2] | ((WORD)p[3] << 8)) : *l;
    }
}

static DWORD wod_write_converted(WOD_INST *st, const BYTE *src, DWORD len)
{
    DWORD bps = (st->bits == 8u) ? 1u : 2u;
    DWORD in_frame_bytes = bps * (DWORD)st->channels;
    if (in_frame_bytes == 0u || st->rate < 8000u)
        return 0u;

    DWORD in_frames = len / in_frame_bytes;
    if (in_frames == 0u)
        return 0u;

    /* Resample to native 48,000 Hz 16-bit stereo using 12-bit fixed-point linear interpolation. */
    DWORD step = (st->rate << 12) / 48000u;
    if (step == 0u) step = 1u;
    DWORD pos = 0u;
    DWORD limit = in_frames << 12;
    DWORD out_idx = 0u;

    while (pos < limit) {
        DWORD i0 = pos >> 12;
        DWORD i1 = (i0 + 1u < in_frames) ? (i0 + 1u) : i0;
        DWORD frac = pos & 0xfffu;
        int16_t l0, r0, l1, r1;
        wod_decode_frame(src, i0, st->channels, st->bits, &l0, &r0);
        wod_decode_frame(src, i1, st->channels, st->bits, &l1, &r1);
        int32_t l = (int32_t)l0 + ((((int32_t)l1 - (int32_t)l0) * (int32_t)frac) >> 12);
        int32_t r = (int32_t)r0 + ((((int32_t)r1 - (int32_t)r0) * (int32_t)frac) >> 12);
        g_conv_buf[out_idx * 2u] = (int16_t)l;
        g_conv_buf[out_idx * 2u + 1u] = (int16_t)r;
        out_idx++;
        pos += step;

        if (out_idx == 1024u) { /* 4096 bytes = 21.3 ms at 48 kHz stereo */
            wod_wait_ring_space(st, 32768u);
            if (st->out_bytes_total == 0u)
                st->start_tick = GetTickCount();
            DWORD written = 0u;
            WriteFile(st->hDev, g_conv_buf, 4096u, &written, 0);
            st->out_bytes_total += 4096u;
            out_idx = 0u;
        }
    }
    if (out_idx > 0u) {
        wod_wait_ring_space(st, 32768u);
        if (st->out_bytes_total == 0u)
            st->start_tick = GetTickCount();
        DWORD out_bytes = out_idx * 4u;
        DWORD written = 0u;
        WriteFile(st->hDev, g_conv_buf, out_bytes, &written, 0);
        st->out_bytes_total += out_bytes;
    }
    return in_frames * in_frame_bytes;
}

BOOL DllMain(HANDLE hInst, DWORD reason, PVOID reserved)
{
    (void)hInst; (void)reserved;
    if (reason == 1u) { /* DLL_PROCESS_ATTACH */
        mem_zero(&g_inst, sizeof(g_inst));
        g_inst.volume = 0xd000d000u;
    }
    return TRUE;
}

LRESULT DriverProc(DWORD dwDriverId, HDRVR hDriver, UINT uMsg, DWORD lParam1, DWORD lParam2)
{
    (void)dwDriverId; (void)hDriver; (void)lParam1; (void)lParam2;
    switch (uMsg) {
    case DRV_LOAD:
    case DRV_ENABLE:
    case DRV_OPEN:
    case DRV_CLOSE:
    case DRV_DISABLE:
    case DRV_FREE:
        return 1;
    case DRV_QUERYCONFIGURE:
    case DRV_CONFIGURE:
        return 0;
    default:
        return 1;
    }
}

DWORD wodMessage(UINT uDeviceID, UINT uMsg, DWORD dwUser, DWORD dwParam1, DWORD dwParam2)
{
    if (uMsg == WODM_GETNUMDEVS)
        return 1u;

    if (uDeviceID != 0u)
        return MMSYSERR_BADDEVICEID;

    switch (uMsg) {
    case WODM_GETDEVCAPS: {
        WAVEOUTCAPSW *caps = (WAVEOUTCAPSW *)(uintptr_t)dwParam1;
        DWORD sz = dwParam2;
        if (!caps || sz < 16u)
            return MMSYSERR_INVALPARAM;
        WAVEOUTCAPSW tmp;
        mem_zero(&tmp, sizeof(tmp));
        tmp.wMid = 1u;
        tmp.wPid = 104u;
        tmp.vDriverVersion = 0x0333u;
        static const WCHAR pname[] = {
            'C','S','5','5','3','6',' ','A','C','9','7',' ','(','A','L','C','2','0','3',')',0
        };
        for (DWORD i = 0u; pname[i] && i < 31u; ++i)
            tmp.szPname[i] = pname[i];
        /* 11/22/44.1 kHz, 8/16-bit, mono/stereo (0x0FFF) */
        tmp.dwFormats = 0x00000FFFu;
        tmp.wChannels = 2u;
        tmp.dwSupport = 0x0004u | 0x0008u; /* WAVECAPS_VOLUME | WAVECAPS_LRVOLUME */
        DWORD copy_len = (sz < sizeof(tmp)) ? sz : (DWORD)sizeof(tmp);
        BYTE *d = (BYTE *)caps;
        const BYTE *s = (const BYTE *)&tmp;
        for (DWORD i = 0u; i < copy_len; ++i) d[i] = s[i];
        return MMSYSERR_NOERROR;
    }

    case WODM_OPEN: {
        WAVEOPENDESC *desc = (WAVEOPENDESC *)(uintptr_t)dwParam1;
        if (!desc || !desc->lpFormat)
            return MMSYSERR_INVALPARAM;
        WAVEFORMATEX *fmt = desc->lpFormat;
        if (fmt->wFormatTag != WAVE_FORMAT_PCM ||
            (fmt->nChannels != 1u && fmt->nChannels != 2u) ||
            (fmt->wBitsPerSample != 8u && fmt->wBitsPerSample != 16u) ||
            fmt->nSamplesPerSec < 8000u || fmt->nSamplesPerSec > 48000u)
            return WAVERR_BADFORMAT;
        if (dwParam2 & WAVE_FORMAT_QUERY)
            return MMSYSERR_NOERROR;
        if (g_inst.in_use)
            return MMSYSERR_ALLOCATED;

        HANDLE h = CreateFileA("\\\\.\\CS5536AC0", GENERIC_READ | GENERIC_WRITE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE, 0,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
        if (h == INVALID_HANDLE_VALUE)
            return MMSYSERR_ERROR;

        DWORD fmt_in[3] = { 48000u, 2u, 16u };
        DWORD ret = 0u;
        DeviceIoControl(h, IOCTL_CS5536_STOP, 0, 0, 0, 0, &ret, 0);
        DeviceIoControl(h, IOCTL_CS5536_SET_FORMAT, fmt_in, sizeof(fmt_in), 0, 0, &ret, 0);
        DeviceIoControl(h, IOCTL_CS5536_SET_VOLUME, &g_inst.volume, 4u, 0, 0, &ret, 0);

        DWORD hwinfo[4] = { 0u, 0u, 0u, 0u };
        DeviceIoControl(h, IOCTL_CS5536_GET_HWPOS, 0, 0, hwinfo, sizeof(hwinfo), &ret, 0);

        g_inst.hDev = h;
        g_inst.hWave = desc->hWave;
        g_inst.dwCallback = desc->dwCallback;
        g_inst.dwInstance = desc->dwInstance;
        g_inst.dwFlags = dwParam2;
        g_inst.rate = fmt->nSamplesPerSec;
        g_inst.channels = fmt->nChannels;
        g_inst.bits = fmt->wBitsPerSample;
        g_inst.bytes_written = 0u;
        g_inst.out_bytes_total = 0u;
        g_inst.start_tick = 0u;
        g_inst.hw_present = hwinfo[0];
        g_inst.in_use = TRUE;

        *(DWORD *)(uintptr_t)dwUser = (DWORD)(uintptr_t)&g_inst;
        wod_notify(&g_inst, WOM_OPEN, 0u, 0u);
        return MMSYSERR_NOERROR;
    }

    case WODM_CLOSE: {
        WOD_INST *st = (WOD_INST *)(uintptr_t)dwUser;
        if (!st || !st->in_use)
            return MMSYSERR_INVALHANDLE;
        /* Pad 12 KiB silence and wait until the entire audio stream has played out of the speaker. */
        if (st->out_bytes_total > 0u) {
            mem_zero(g_conv_buf, 4096u);
            DWORD w = 0u;
            for (DWORD k = 0u; k < 3u; ++k) {
                wod_wait_ring_space(st, 40960u);
                WriteFile(st->hDev, g_conv_buf, 4096u, &w, 0);
            }
            if (st->hw_present) {
                DWORD target_bytes = st->out_bytes_total + 8192u;
                for (DWORD tries = 0u; tries < 2000u; ++tries) {
                    DWORD elapsed_ms = GetTickCount() - st->start_tick;
                    if (elapsed_ms * 192u >= target_bytes)
                        break;
                    Sleep(15u);
                }
            }
        }
        DWORD ret = 0u;
        DeviceIoControl(st->hDev, IOCTL_CS5536_STOP, 0, 0, 0, 0, &ret, 0);
        CloseHandle(st->hDev);
        st->hDev = INVALID_HANDLE_VALUE;
        st->in_use = FALSE;
        wod_notify(st, WOM_CLOSE, 0u, 0u);
        return MMSYSERR_NOERROR;
    }

    case WODM_PREPARE:
    case WODM_UNPREPARE:
        return MMSYSERR_NOTSUPPORTED; /* Let WINMM handle default header prepare/unprepare */

    case WODM_WRITE: {
        WOD_INST *st = (WOD_INST *)(uintptr_t)dwUser;
        WAVEHDR *hdr = (WAVEHDR *)(uintptr_t)dwParam1;
        if (!st || !st->in_use)
            return MMSYSERR_INVALHANDLE;
        if (!hdr || !hdr->lpData)
            return MMSYSERR_INVALPARAM;
        hdr->dwFlags &= ~WHDR_DONE;
        hdr->dwFlags |= WHDR_INQUEUE;
        if (hdr->dwBufferLength > 0u) {
            DWORD n = wod_write_converted(st, hdr->lpData, hdr->dwBufferLength);
            st->bytes_written += n;
        }
        hdr->dwFlags &= ~WHDR_INQUEUE;
        hdr->dwFlags |= WHDR_DONE;
        wod_notify(st, WOM_DONE, (DWORD)(uintptr_t)hdr, 0u);
        return MMSYSERR_NOERROR;
    }

    case WODM_RESET:
    case WODM_PAUSE: {
        WOD_INST *st = (WOD_INST *)(uintptr_t)dwUser;
        if (!st || !st->in_use)
            return MMSYSERR_INVALHANDLE;
        DWORD ret = 0u;
        DeviceIoControl(st->hDev, IOCTL_CS5536_STOP, 0, 0, 0, 0, &ret, 0);
        if (uMsg == WODM_RESET)
            st->bytes_written = 0u;
        return MMSYSERR_NOERROR;
    }

    case WODM_RESTART:
    case WODM_BREAKLOOP:
        return MMSYSERR_NOERROR;

    case WODM_GETPOS: {
        WOD_INST *st = (WOD_INST *)(uintptr_t)dwUser;
        MMTIME *mmt = (MMTIME *)(uintptr_t)dwParam1;
        if (!st || !st->in_use || !mmt)
            return MMSYSERR_INVALPARAM;
        mmt->wType = 0x0004u; /* TIME_BYTES */
        mmt->u = st->bytes_written;
        return MMSYSERR_NOERROR;
    }

    case WODM_GETVOLUME: {
        DWORD *vol = (DWORD *)(uintptr_t)dwParam1;
        if (!vol)
            return MMSYSERR_INVALPARAM;
        *vol = g_inst.volume;
        return MMSYSERR_NOERROR;
    }

    case WODM_SETVOLUME: {
        g_inst.volume = dwParam1;
        if (g_inst.in_use && g_inst.hDev != INVALID_HANDLE_VALUE) {
            DWORD ret = 0u;
            DeviceIoControl(g_inst.hDev, IOCTL_CS5536_SET_VOLUME, &g_inst.volume, 4u, 0, 0, &ret, 0);
        }
        return MMSYSERR_NOERROR;
    }

    default:
        return MMSYSERR_NOTSUPPORTED;
    }
}
