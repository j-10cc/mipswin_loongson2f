/* AMD CS5536 AC'97 User-Mode MME WaveOut Driver (CS5536AC.DLL) for Windows NT 3.51 MIPS
 * Bridges WINMM.DLL (Control Panel Sounds, Media Player, PlaySound, async waveOut) -> \\.\CS5536AC0.
 *
 * Pre-release hardened (R17/R18/R19):
 *   - R17: Asynchronous worker thread + FIFO WAVEHDR queue; WODM_WRITE returns immediately;
 *          WOM_DONE fires only after hardware playback completes; WODM_CLOSE enforces
 *          WAVERR_STILLPLAYING; WODM_GETPOS reports monotonic hardware-backed progress.
 *   - R18: Non-destructive WODM_PAUSE / WODM_RESTART via CS5536 BM0 pause/resume; WODM_RESET
 *          stops DMA, drains all queued WAVEHDRs with WHDR_DONE + WOM_DONE, and zeroes position.
 *   - R19: Split (in_idx, frac_q12) resampler supporting arbitrary buffer sizes (>= 2^20 frames)
 *          with zero 32-bit shift overflow and zero 64-bit libgcc helpers.
 */
#include <stdint.h>

typedef uint8_t   BYTE;
typedef uint16_t  WORD, WCHAR;
typedef uint32_t  DWORD, UINT, ULONG, BOOL;
typedef int32_t   LONG, LRESULT;
typedef uintptr_t DWORD_PTR;
typedef void     *HANDLE, *PVOID, *HDRVR;

#define TRUE                 1u
#define FALSE                0u
#define INVALID_HANDLE_VALUE ((HANDLE)(uintptr_t)0xffffffffu)
#define INFINITE_WAIT        0xffffffffu
#define GENERIC_READ         0x80000000u
#define GENERIC_WRITE        0x40000000u
#define FILE_SHARE_READ      1u
#define FILE_SHARE_WRITE     2u
#define OPEN_EXISTING        3u
#define FILE_ATTRIBUTE_NORMAL 0x80u

/* DriverProc messages */
#define DRV_LOAD             0x0001u
#define DRV_ENABLE           0x0002u
#define DRV_OPEN             0x0003u
#define DRV_CLOSE            0x0004u
#define DRV_DISABLE          0x0005u
#define DRV_FREE             0x0006u
#define DRV_CONFIGURE        0x0007u
#define DRV_QUERYCONFIGURE   0x0008u

/* MME WaveOut messages */
#define WODM_GETNUMDEVS      3u
#define WODM_GETDEVCAPS      4u
#define WODM_OPEN            5u
#define WODM_CLOSE           6u
#define WODM_PREPARE         7u
#define WODM_UNPREPARE       8u
#define WODM_WRITE           9u
#define WODM_PAUSE           10u
#define WODM_RESTART         11u
#define WODM_RESET           12u
#define WODM_GETPOS          13u
#define WODM_GETPITCH        14u
#define WODM_SETPITCH        15u
#define WODM_GETVOLUME       16u
#define WODM_SETVOLUME       17u
#define WODM_GETPLAYBACKRATE 18u
#define WODM_SETPLAYBACKRATE 19u
#define WODM_BREAKLOOP       20u

#define WOM_OPEN             0x03BBu
#define WOM_CLOSE            0x03BCu
#define WOM_DONE             0x03BDu

#define MMSYSERR_NOERROR     0u
#define MMSYSERR_ERROR       1u
#define MMSYSERR_BADDEVICEID 2u
#define MMSYSERR_ALLOCATED   4u
#define MMSYSERR_INVALHANDLE 5u
#define MMSYSERR_NOTSUPPORTED 8u
#define MMSYSERR_INVALPARAM  11u
#define WAVERR_BADFORMAT     32u
#define WAVERR_STILLPLAYING  33u
#define WAVERR_UNPREPARED    34u

#define WAVE_FORMAT_PCM      1u
#define WAVE_FORMAT_QUERY    0x0001u
#define WHDR_DONE            0x00000001u
#define WHDR_PREPARED        0x00000002u
#define WHDR_INQUEUE         0x00000010u

#define TIME_MS              0x0001u
#define TIME_SAMPLES         0x0002u
#define TIME_BYTES           0x0004u

#define IOCTL_CS5536_SET_FORMAT 0x80002000u
#define IOCTL_CS5536_SET_VOLUME 0x80002004u
#define IOCTL_CS5536_GET_STATUS 0x8000200Cu
#define IOCTL_CS5536_STOP       0x80002010u
#define IOCTL_CS5536_GET_HWPOS  0x80002014u
#define IOCTL_CS5536_PAUSE      0x80002018u
#define IOCTL_CS5536_RESUME     0x8000201Cu
#define IOCTL_CS5536_DRAIN_IDLE 0x80002020u

#define MAX_RING_PREFILL_BYTES  32768u
#define CHUNK_OUT_FRAMES        1024u
#define CHUNK_OUT_BYTES         (CHUNK_OUT_FRAMES * 4u)

typedef struct __attribute__((aligned(8))) {
    DWORD opaque[20];
} CRITICAL_SECTION_BUF;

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
    DWORD_PTR     dwCallback;
    DWORD_PTR     dwInstance;
    DWORD         dnDevNode;
} WAVEOPENDESC;

typedef struct _WAVEHDR {
    BYTE            *lpData;
    DWORD            dwBufferLength;
    DWORD            dwBytesRecorded;
    DWORD_PTR        dwUser;
    DWORD            dwFlags;
    DWORD            dwLoops;
    struct _WAVEHDR *lpNext;
    DWORD            reserved;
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
extern HANDLE CreateThread(PVOID sa, DWORD stack_sz, PVOID start_fn, PVOID param,
                           DWORD flags, DWORD *tid);
extern DWORD  GetCurrentThreadId(void);
extern HANDLE CreateEventA(PVOID sa, BOOL manual_reset, BOOL init_state, const char *name);
extern BOOL   SetEvent(HANDLE hEvent);
extern BOOL   ResetEvent(HANDLE hEvent);
extern DWORD  WaitForSingleObject(HANDLE hHandle, DWORD ms);
extern void   InitializeCriticalSection(CRITICAL_SECTION_BUF *cs);
extern void   EnterCriticalSection(CRITICAL_SECTION_BUF *cs);
extern void   LeaveCriticalSection(CRITICAL_SECTION_BUF *cs);
extern void   DeleteCriticalSection(CRITICAL_SECTION_BUF *cs);
extern BOOL   DriverCallback(DWORD_PTR dwCallback, DWORD dwFlags, HDRVR hDevice,
                             DWORD dwMsg, DWORD_PTR dwUser, DWORD_PTR dwParam1, DWORD_PTR dwParam2);

typedef struct {
    CRITICAL_SECTION_BUF cs;
    BOOL      cs_init;
    HANDLE    hDev;
    HANDLE    hWave;
    HANDLE    hThread;
    HANDLE    hWakeEvent;
    HANDLE    hResetDoneEvent;
    DWORD     worker_tid;
    DWORD_PTR dwCallback;
    DWORD_PTR dwInstance;
    DWORD     dwFlags;
    DWORD    rate;
    WORD     channels;
    WORD     bits;
    DWORD    hw_present;
    BOOL     sim_backend;
    DWORD    volume;
    BOOL     in_use;
    BOOL     paused;
    BOOL     closing;
    BOOL     reset_req;
    BOOL     worker_in_chunk;
    BOOL     io_error;
    BOOL     stalled;
    DWORD    queued_count;
    WAVEHDR *conv_head;
    WAVEHDR *conv_tail;
    WAVEHDR *cur_hdr;
    DWORD    cur_in_idx;
    DWORD    cur_frac_q12;
    DWORD    pending_out_off;
    DWORD    pending_out_bytes;
    WAVEHDR *play_head;
    WAVEHDR *play_tail;
    DWORD    submitted_out_bytes;
    DWORD    consumed_out_bytes;
    DWORD    submitted_in_bytes;
    DWORD    last_pos_samples;
    DWORD    sim_last_tick;
    DWORD    stall_ms;
    int16_t  conv_buf[CHUNK_OUT_FRAMES * 2u];
} WOD_INST;

static WOD_INST g_inst;

static void mem_zero(void *dst, DWORD n)
{
    BYTE *p = (BYTE *)dst;
    while (n--) *p++ = 0u;
}

static void wod_notify(WOD_INST *st, DWORD msg, DWORD_PTR p1, DWORD_PTR p2)
{
    if (st->dwCallback) {
        DriverCallback(st->dwCallback, st->dwFlags >> 16, st->hWave,
                       msg, st->dwInstance, p1, p2);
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

/* R19: Overflow-free split (in_idx, frac_q12) linear resampler to 48 kHz 16-bit stereo.
 * Converts up to max_out_frames in one step without `in_frames << 12` overflow or 64-bit math. */
static DWORD wod_resample_chunk(const BYTE *src, DWORD in_frames, DWORD rate, WORD ch, WORD bits,
                                DWORD *io_in_idx, DWORD *io_frac_q12,
                                int16_t *out_stereo, DWORD max_out_frames)
{
    if (in_frames == 0u || rate < 8000u) {
        *io_in_idx = in_frames;
        *io_frac_q12 = 0u;
        return 0u;
    }
    DWORD step_q12 = (rate << 12) / 48000u;
    if (step_q12 == 0u)
        step_q12 = 1u;

    DWORD in_idx = *io_in_idx;
    DWORD frac   = *io_frac_q12;
    DWORD out_n  = 0u;

    while (in_idx < in_frames && out_n < max_out_frames) {
        DWORD i0 = in_idx;
        DWORD i1 = (i0 + 1u < in_frames) ? (i0 + 1u) : i0;
        int16_t l0, r0, l1, r1;
        wod_decode_frame(src, i0, ch, bits, &l0, &r0);
        wod_decode_frame(src, i1, ch, bits, &l1, &r1);
        int32_t l = (int32_t)l0 + ((((int32_t)l1 - (int32_t)l0) * (int32_t)frac) >> 12);
        int32_t r = (int32_t)r0 + ((((int32_t)r1 - (int32_t)r0) * (int32_t)frac) >> 12);
        out_stereo[out_n * 2u]      = (int16_t)l;
        out_stereo[out_n * 2u + 1u] = (int16_t)r;
        out_n++;

        frac += step_q12;
        in_idx += (frac >> 12);
        frac &= 0xfffu;
    }

    *io_in_idx   = in_idx;
    *io_frac_q12 = frac;
    return out_n;
}

/* RR13: Strictly separate real CS5536 AC'97 hardware progress (!st->sim_backend) from
 * headless simulation (st->sim_backend). Real hardware NEVER advances consumed_out_bytes
 * via wall-clock on stall or query failure. */
static void wod_sync_consumed_locked(WOD_INST *st)
{
    DWORD now = GetTickCount();
    DWORD dt  = now - st->sim_last_tick;
    st->sim_last_tick = now;

    if (st->paused || st->io_error || st->hDev == INVALID_HANDLE_VALUE)
        return;

    DWORD unplayed = st->submitted_out_bytes - st->consumed_out_bytes;
    if ((int32_t)unplayed <= 0) {
        st->consumed_out_bytes = st->submitted_out_bytes;
        st->stall_ms = 0u;
        st->stalled  = FALSE;
        return;
    }

    if (!st->sim_backend) {
        DWORD hwinfo[4] = { 0u, 0u, 0u, 0u };
        DWORD ret = 0u;
        if (!DeviceIoControl(st->hDev, IOCTL_CS5536_GET_HWPOS, 0, 0,
                             hwinfo, sizeof(hwinfo), &ret, 0) ||
            ret < sizeof(hwinfo)) {
            st->io_error = TRUE;
            return;
        }
        DWORD hw_cons = hwinfo[3];
        if ((int32_t)(hw_cons - st->consumed_out_bytes) > 0) {
            st->consumed_out_bytes = hw_cons;
            if ((int32_t)(st->submitted_out_bytes - st->consumed_out_bytes) < 0)
                st->consumed_out_bytes = st->submitted_out_bytes;
            st->stall_ms = 0u;
            st->stalled  = FALSE;
            return;
        }
        st->stall_ms += (dt > 60000u) ? 60000u : dt;
        if (st->stall_ms >= 300u)
            st->stalled = TRUE;
        /* Escalate prolonged >= 2000 ms hardware freeze into io_error abort (without faking
         * consumed_out_bytes) so synchronous PlaySound(SND_SYNC) callers never hang forever. */
        if (st->stall_ms >= 2000u)
            st->io_error = TRUE;
        return;
    }

    /* Explicit simulation backend ONLY when kernel driver reported hw_present == 0 */
    DWORD adv = (dt > 10000u) ? unplayed : (dt * 192u);
    if (adv >= unplayed)
        st->consumed_out_bytes = st->submitted_out_bytes;
    else
        st->consumed_out_bytes += adv;
}

static void wod_q_append(WAVEHDR **head, WAVEHDR **tail, WAVEHDR *hdr)
{
    hdr->lpNext = 0;
    if (*tail)
        (*tail)->lpNext = hdr;
    else
        *head = hdr;
    *tail = hdr;
}

static void wod_collect_abort_locked(WOD_INST *st, WAVEHDR **abort_head, WAVEHDR **abort_tail)
{
    while (st->play_head) {
        WAVEHDR *h = st->play_head;
        st->play_head = h->lpNext;
        h->lpNext = 0;
        h->dwFlags = (h->dwFlags & ~WHDR_INQUEUE) | WHDR_DONE;
        wod_q_append(abort_head, abort_tail, h);
    }
    st->play_tail = 0;

    if (st->cur_hdr) {
        WAVEHDR *h = st->cur_hdr;
        st->cur_hdr = 0;
        h->lpNext = 0;
        h->dwFlags = (h->dwFlags & ~WHDR_INQUEUE) | WHDR_DONE;
        wod_q_append(abort_head, abort_tail, h);
    }
    st->cur_in_idx = 0u;
    st->cur_frac_q12 = 0u;
    st->pending_out_off = 0u;
    st->pending_out_bytes = 0u;

    while (st->conv_head) {
        WAVEHDR *h = st->conv_head;
        st->conv_head = h->lpNext;
        h->lpNext = 0;
        h->dwFlags = (h->dwFlags & ~WHDR_INQUEUE) | WHDR_DONE;
        wod_q_append(abort_head, abort_tail, h);
    }
    st->conv_tail = 0;
    st->queued_count = 0u;
}

static DWORD wod_worker_proc(PVOID param)
{
    WOD_INST *st = (WOD_INST *)param;

    for (;;) {
        WAVEHDR *done_head = 0;
        WAVEHDR *done_tail = 0;

        EnterCriticalSection(&st->cs);
        if (st->closing) {
            LeaveCriticalSection(&st->cs);
            return 0u;
        }

        wod_sync_consumed_locked(st);

        if (st->io_error) {
            /* RR13: On hard write/query failure, stop DMA and release queued headers once
             * without advancing consumed_out_bytes so callers never deadlock waiting on WHDR_DONE. */
            wod_collect_abort_locked(st, &done_head, &done_tail);
            if (done_head && st->hDev != INVALID_HANDLE_VALUE) {
                DWORD ret = 0u;
                (void)DeviceIoControl(st->hDev, IOCTL_CS5536_STOP, 0, 0, 0, 0, &ret, 0);
            }
            LeaveCriticalSection(&st->cs);
            if (done_head) {
                while (done_head) {
                    WAVEHDR *next = done_head->lpNext;
                    done_head->lpNext = 0;
                    wod_notify(st, WOM_DONE, (DWORD_PTR)done_head, 0u);
                    done_head = next;
                }
                continue;
            }
            WaitForSingleObject(st->hWakeEvent, INFINITE_WAIT);
            continue;
        }

        while (st->play_head) {
            WAVEHDR *h = st->play_head;
            if ((int32_t)(st->consumed_out_bytes - h->reserved) < 0)
                break;
            st->play_head = h->lpNext;
            if (!st->play_head)
                st->play_tail = 0;
            h->lpNext = 0;
            h->dwFlags = (h->dwFlags & ~WHDR_INQUEUE) | WHDR_DONE;
            if (st->queued_count > 0u)
                st->queued_count--;
            wod_q_append(&done_head, &done_tail, h);
        }

        if (done_head) {
            if (!st->play_head && !st->cur_hdr && !st->conv_head && !st->paused &&
                st->pending_out_bytes == 0u && st->hDev != INVALID_HANDLE_VALUE) {
                DWORD ret = 0u;
                (void)DeviceIoControl(st->hDev, IOCTL_CS5536_DRAIN_IDLE, 0, 0, 0, 0, &ret, 0);
            }
            LeaveCriticalSection(&st->cs);
            while (done_head) {
                WAVEHDR *next = done_head->lpNext;
                done_head->lpNext = 0;
                wod_notify(st, WOM_DONE, (DWORD_PTR)done_head, 0u);
                done_head = next;
            }
            continue;
        }

        if (!st->reset_req) {
            if (!st->cur_hdr && st->conv_head) {
                st->cur_hdr = st->conv_head;
                st->conv_head = st->cur_hdr->lpNext;
                if (!st->conv_head)
                    st->conv_tail = 0;
                st->cur_hdr->lpNext = 0;
                st->cur_in_idx = 0u;
                st->cur_frac_q12 = 0u;
                st->pending_out_off = 0u;
                st->pending_out_bytes = 0u;
            }

            if (st->cur_hdr) {
                WAVEHDR *hdr = st->cur_hdr;
                DWORD bps = (st->bits == 8u) ? 1u : 2u;
                DWORD in_frame_bytes = bps * (DWORD)st->channels;
                DWORD in_frames = in_frame_bytes ? (hdr->dwBufferLength / in_frame_bytes) : 0u;
                DWORD buffered = st->submitted_out_bytes - st->consumed_out_bytes;

                /* 1. Resample next chunk only when no short-write remainder is pending */
                if (st->pending_out_bytes == 0u && st->cur_in_idx < in_frames &&
                    buffered + CHUNK_OUT_BYTES <= MAX_RING_PREFILL_BYTES) {
                    DWORD in_idx = st->cur_in_idx;
                    DWORD frac_q12 = st->cur_frac_q12;
                    DWORD rate = st->rate;
                    WORD  ch = st->channels;
                    WORD  bits = st->bits;

                    st->worker_in_chunk = TRUE;
                    LeaveCriticalSection(&st->cs);

                    DWORD out_frames = wod_resample_chunk(hdr->lpData, in_frames, rate, ch, bits,
                                                          &in_idx, &frac_q12,
                                                          st->conv_buf, CHUNK_OUT_FRAMES);
                    DWORD out_bytes = out_frames * 4u;

                    EnterCriticalSection(&st->cs);
                    st->worker_in_chunk = FALSE;
                    if (st->reset_req || st->io_error) {
                        SetEvent(st->hResetDoneEvent);
                        LeaveCriticalSection(&st->cs);
                        WaitForSingleObject(st->hWakeEvent, 5u);
                        continue;
                    }

                    st->cur_in_idx = in_idx;
                    st->cur_frac_q12 = frac_q12;
                    st->pending_out_off = 0u;
                    st->pending_out_bytes = out_bytes;
                }

                /* 2. Submit pending resampled bytes, advancing submitted_out_bytes ONLY by actual written */
                buffered = st->submitted_out_bytes - st->consumed_out_bytes;
                if (st->pending_out_bytes > 0u && buffered < MAX_RING_PREFILL_BYTES) {
                    if (st->hDev == INVALID_HANDLE_VALUE) {
                        st->io_error = TRUE;
                        LeaveCriticalSection(&st->cs);
                        continue;
                    }
                    DWORD room = MAX_RING_PREFILL_BYTES - buffered;
                    DWORD to_wr = (st->pending_out_bytes < room) ? st->pending_out_bytes : room;
                    if (st->submitted_out_bytes == st->consumed_out_bytes) {
                        st->sim_last_tick = GetTickCount();
                        st->stall_ms = 0u;
                        st->stalled  = FALSE;
                    }
                    DWORD written = 0u;
                    BOOL wok = WriteFile(st->hDev,
                                         ((const BYTE *)st->conv_buf) + st->pending_out_off,
                                         to_wr, &written, 0);
                    if (!wok || written == 0u || written > to_wr) {
                        st->io_error = TRUE;
                        LeaveCriticalSection(&st->cs);
                        continue;
                    }
                    st->submitted_out_bytes += written;
                    st->pending_out_off     += written;
                    st->pending_out_bytes   -= written;
                }

                /* 3. Move header to play queue once all input frames and pending bytes are submitted */
                if (st->pending_out_bytes == 0u && st->cur_in_idx >= in_frames) {
                    st->submitted_in_bytes += in_frames * in_frame_bytes;
                    hdr->reserved = st->submitted_out_bytes;
                    st->cur_hdr = 0;
                    wod_q_append(&st->play_head, &st->play_tail, hdr);
                    LeaveCriticalSection(&st->cs);
                    continue;
                }

                if (st->pending_out_bytes > 0u &&
                    (st->submitted_out_bytes - st->consumed_out_bytes) < MAX_RING_PREFILL_BYTES) {
                    LeaveCriticalSection(&st->cs);
                    continue;
                }
            }
        }

        DWORD wait_ms = INFINITE_WAIT;
        if (!st->paused && !st->reset_req && !st->io_error &&
            (st->play_head || st->cur_hdr || st->conv_head)) {
            wait_ms = st->stalled ? 20u : 8u;
        }
        LeaveCriticalSection(&st->cs);
        WaitForSingleObject(st->hWakeEvent, wait_ms);
    }
}

BOOL DllMain(HANDLE hInst, DWORD reason, PVOID reserved)
{
    (void)hInst;
    if (reason == 1u) { /* DLL_PROCESS_ATTACH */
        mem_zero(&g_inst, sizeof(g_inst));
        g_inst.hDev = INVALID_HANDLE_VALUE;
        g_inst.volume = 0xd000d000u;
        InitializeCriticalSection(&g_inst.cs);
        g_inst.cs_init = TRUE;
    } else if (reason == 0u) { /* DLL_PROCESS_DETACH */
        if (!reserved && g_inst.cs_init && !g_inst.in_use) {
            DeleteCriticalSection(&g_inst.cs);
            g_inst.cs_init = FALSE;
        }
    }
    return TRUE;
}

LRESULT DriverProc(DWORD_PTR dwDriverId, HDRVR hDriver, UINT uMsg, DWORD_PTR lParam1, DWORD_PTR lParam2)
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

DWORD wodMessage(UINT uDeviceID, UINT uMsg, DWORD_PTR dwUser, DWORD_PTR dwParam1, DWORD_PTR dwParam2)
{
    if (uMsg == WODM_GETNUMDEVS)
        return 1u;

    if (uDeviceID != 0u)
        return MMSYSERR_BADDEVICEID;

    switch (uMsg) {
    case WODM_GETDEVCAPS: {
        WAVEOUTCAPSW *caps = (WAVEOUTCAPSW *)dwParam1;
        DWORD sz = (DWORD)dwParam2;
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
        tmp.dwFormats = 0x00000FFFu;
        tmp.wChannels = 2u;
        tmp.dwSupport = 0x0004u | 0x0008u | 0x0020u; /* VOLUME | LRVOLUME | SAMPLEACCURATE */
        DWORD copy_len = (sz < sizeof(tmp)) ? sz : (DWORD)sizeof(tmp);
        BYTE *d = (BYTE *)caps;
        const BYTE *s = (const BYTE *)&tmp;
        for (DWORD i = 0u; i < copy_len; ++i) d[i] = s[i];
        return MMSYSERR_NOERROR;
    }

    case WODM_OPEN: {
        WAVEOPENDESC *desc = (WAVEOPENDESC *)dwParam1;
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
        if (!dwUser)
            return MMSYSERR_INVALPARAM;

        EnterCriticalSection(&g_inst.cs);
        if (g_inst.in_use) {
            LeaveCriticalSection(&g_inst.cs);
            return MMSYSERR_ALLOCATED;
        }

        HANDLE h = CreateFileA("\\\\.\\CS5536AC0", GENERIC_READ | GENERIC_WRITE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE, 0,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
        if (h == INVALID_HANDLE_VALUE) {
            LeaveCriticalSection(&g_inst.cs);
            return MMSYSERR_ERROR;
        }

        HANDLE ev_wake  = CreateEventA(0, FALSE, FALSE, 0);
        HANDLE ev_reset = CreateEventA(0, FALSE, FALSE, 0);
        if (!ev_wake || !ev_reset) {
            if (ev_wake)  CloseHandle(ev_wake);
            if (ev_reset) CloseHandle(ev_reset);
            CloseHandle(h);
            LeaveCriticalSection(&g_inst.cs);
            return MMSYSERR_ERROR;
        }

        DWORD fmt_in[3] = { 48000u, 2u, 16u };
        DWORD ret = 0u;
        DeviceIoControl(h, IOCTL_CS5536_STOP, 0, 0, 0, 0, &ret, 0);
        DeviceIoControl(h, IOCTL_CS5536_SET_FORMAT, fmt_in, sizeof(fmt_in), 0, 0, &ret, 0);
        DeviceIoControl(h, IOCTL_CS5536_SET_VOLUME, &g_inst.volume, 4u, 0, 0, &ret, 0);

        DWORD hwinfo[4] = { 0u, 0u, 0u, 0u };
        if (!DeviceIoControl(h, IOCTL_CS5536_GET_HWPOS, 0, 0, hwinfo, sizeof(hwinfo), &ret, 0) ||
            ret < sizeof(hwinfo)) {
            CloseHandle(ev_wake);
            CloseHandle(ev_reset);
            CloseHandle(h);
            LeaveCriticalSection(&g_inst.cs);
            return MMSYSERR_ERROR;
        }

        g_inst.hDev = h;
        g_inst.hWave = desc->hWave;
        g_inst.hWakeEvent = ev_wake;
        g_inst.hResetDoneEvent = ev_reset;
        g_inst.worker_tid = 0u;
        g_inst.dwCallback = desc->dwCallback;
        g_inst.dwInstance = desc->dwInstance;
        g_inst.dwFlags = (DWORD)dwParam2;
        g_inst.rate = fmt->nSamplesPerSec;
        g_inst.channels = fmt->nChannels;
        g_inst.bits = fmt->wBitsPerSample;
        g_inst.hw_present = hwinfo[0];
        g_inst.sim_backend = (hwinfo[0] == 0u) ? TRUE : FALSE;
        g_inst.paused = FALSE;
        g_inst.closing = FALSE;
        g_inst.reset_req = FALSE;
        g_inst.worker_in_chunk = FALSE;
        g_inst.io_error = FALSE;
        g_inst.stalled = FALSE;
        g_inst.queued_count = 0u;
        g_inst.conv_head = 0;
        g_inst.conv_tail = 0;
        g_inst.cur_hdr = 0;
        g_inst.cur_in_idx = 0u;
        g_inst.cur_frac_q12 = 0u;
        g_inst.pending_out_off = 0u;
        g_inst.pending_out_bytes = 0u;
        g_inst.play_head = 0;
        g_inst.play_tail = 0;
        g_inst.submitted_out_bytes = 0u;
        g_inst.consumed_out_bytes = 0u;
        g_inst.submitted_in_bytes = 0u;
        g_inst.last_pos_samples = 0u;
        g_inst.sim_last_tick = GetTickCount();
        g_inst.stall_ms = 0u;
        g_inst.in_use = TRUE;

        g_inst.hThread = CreateThread(0, 0u, (PVOID)wod_worker_proc, &g_inst, 0u, &g_inst.worker_tid);
        if (!g_inst.hThread) {
            g_inst.in_use = FALSE;
            CloseHandle(ev_wake);
            CloseHandle(ev_reset);
            CloseHandle(h);
            g_inst.hDev = INVALID_HANDLE_VALUE;
            g_inst.hWakeEvent = 0;
            g_inst.hResetDoneEvent = 0;
            LeaveCriticalSection(&g_inst.cs);
            return MMSYSERR_ERROR;
        }

        *(DWORD_PTR *)dwUser = (DWORD_PTR)&g_inst;
        LeaveCriticalSection(&g_inst.cs);

        wod_notify(&g_inst, WOM_OPEN, 0u, 0u);
        return MMSYSERR_NOERROR;
    }

    case WODM_CLOSE: {
        WOD_INST *st = (WOD_INST *)dwUser;
        if (!st)
            return MMSYSERR_INVALHANDLE;

        EnterCriticalSection(&st->cs);
        if (!st->in_use) {
            LeaveCriticalSection(&st->cs);
            return MMSYSERR_INVALHANDLE;
        }
        if (st->queued_count > 0u || st->play_head || st->cur_hdr || st->conv_head) {
            LeaveCriticalSection(&st->cs);
            return WAVERR_STILLPLAYING;
        }
        st->closing = TRUE;
        HANDLE hThread = st->hThread;
        st->hThread = 0;
        SetEvent(st->hWakeEvent);
        LeaveCriticalSection(&st->cs);

        if (hThread) {
            if (GetCurrentThreadId() != st->worker_tid)
                WaitForSingleObject(hThread, 5000u);
            CloseHandle(hThread);
        }

        EnterCriticalSection(&st->cs);
        if (st->hDev != INVALID_HANDLE_VALUE) {
            DWORD ret = 0u;
            DeviceIoControl(st->hDev, IOCTL_CS5536_STOP, 0, 0, 0, 0, &ret, 0);
            CloseHandle(st->hDev);
            st->hDev = INVALID_HANDLE_VALUE;
        }
        if (st->hWakeEvent) {
            CloseHandle(st->hWakeEvent);
            st->hWakeEvent = 0;
        }
        if (st->hResetDoneEvent) {
            CloseHandle(st->hResetDoneEvent);
            st->hResetDoneEvent = 0;
        }
        st->in_use = FALSE;
        LeaveCriticalSection(&st->cs);

        wod_notify(st, WOM_CLOSE, 0u, 0u);
        return MMSYSERR_NOERROR;
    }

    case WODM_PREPARE:
    case WODM_UNPREPARE:
        return MMSYSERR_NOTSUPPORTED; /* Let WINMM handle default header prepare/unprepare */

    case WODM_WRITE: {
        WOD_INST *st = (WOD_INST *)dwUser;
        WAVEHDR *hdr = (WAVEHDR *)dwParam1;
        if (!st)
            return MMSYSERR_INVALHANDLE;
        if (!hdr || (!hdr->lpData && hdr->dwBufferLength > 0u))
            return MMSYSERR_INVALPARAM;
        if (!(hdr->dwFlags & WHDR_PREPARED))
            return WAVERR_UNPREPARED;

        EnterCriticalSection(&st->cs);
        if (!st->in_use || st->closing) {
            LeaveCriticalSection(&st->cs);
            return MMSYSERR_INVALHANDLE;
        }
        if (st->io_error) {
            LeaveCriticalSection(&st->cs);
            return MMSYSERR_ERROR;
        }
        if (hdr->dwFlags & WHDR_INQUEUE) {
            LeaveCriticalSection(&st->cs);
            return WAVERR_STILLPLAYING;
        }

        hdr->dwFlags = (hdr->dwFlags & ~WHDR_DONE) | WHDR_INQUEUE;
        hdr->lpNext = 0;
        hdr->reserved = 0u;
        wod_q_append(&st->conv_head, &st->conv_tail, hdr);
        st->queued_count++;
        SetEvent(st->hWakeEvent);
        LeaveCriticalSection(&st->cs);
        return MMSYSERR_NOERROR;
    }

    case WODM_PAUSE: {
        WOD_INST *st = (WOD_INST *)dwUser;
        if (!st)
            return MMSYSERR_INVALHANDLE;
        EnterCriticalSection(&st->cs);
        if (!st->in_use) {
            LeaveCriticalSection(&st->cs);
            return MMSYSERR_INVALHANDLE;
        }
        wod_sync_consumed_locked(st);
        if (st->io_error) {
            SetEvent(st->hWakeEvent);
            LeaveCriticalSection(&st->cs);
            return MMSYSERR_ERROR;
        }
        if (!st->paused) {
            DWORD ret = 0u;
            if (!DeviceIoControl(st->hDev, IOCTL_CS5536_PAUSE, 0, 0, 0, 0, &ret, 0) && !st->sim_backend) {
                st->io_error = TRUE;
                SetEvent(st->hWakeEvent);
                LeaveCriticalSection(&st->cs);
                return MMSYSERR_ERROR;
            }
            st->paused = TRUE;
        }
        LeaveCriticalSection(&st->cs);
        return MMSYSERR_NOERROR;
    }

    case WODM_RESTART: {
        WOD_INST *st = (WOD_INST *)dwUser;
        if (!st)
            return MMSYSERR_INVALHANDLE;
        EnterCriticalSection(&st->cs);
        if (!st->in_use) {
            LeaveCriticalSection(&st->cs);
            return MMSYSERR_INVALHANDLE;
        }
        if (st->io_error) {
            SetEvent(st->hWakeEvent);
            LeaveCriticalSection(&st->cs);
            return MMSYSERR_ERROR;
        }
        if (st->paused) {
            DWORD ret = 0u;
            if (!DeviceIoControl(st->hDev, IOCTL_CS5536_RESUME, 0, 0, 0, 0, &ret, 0) && !st->sim_backend) {
                st->io_error = TRUE;
                SetEvent(st->hWakeEvent);
                LeaveCriticalSection(&st->cs);
                return MMSYSERR_ERROR;
            }
            st->paused = FALSE;
            st->sim_last_tick = GetTickCount();
            st->stall_ms = 0u;
            st->stalled  = FALSE;
            SetEvent(st->hWakeEvent);
        }
        LeaveCriticalSection(&st->cs);
        return MMSYSERR_NOERROR;
    }

    case WODM_RESET: {
        WOD_INST *st = (WOD_INST *)dwUser;
        if (!st)
            return MMSYSERR_INVALHANDLE;

        WAVEHDR *abort_head = 0;
        WAVEHDR *abort_tail = 0;

        EnterCriticalSection(&st->cs);
        if (!st->in_use) {
            LeaveCriticalSection(&st->cs);
            return MMSYSERR_INVALHANDLE;
        }
        st->reset_req = TRUE;
        ResetEvent(st->hResetDoneEvent);
        DWORD ret = 0u;
        (void)DeviceIoControl(st->hDev, IOCTL_CS5536_STOP, 0, 0, 0, 0, &ret, 0);
        SetEvent(st->hWakeEvent);

        while (st->worker_in_chunk && GetCurrentThreadId() != st->worker_tid) {
            LeaveCriticalSection(&st->cs);
            WaitForSingleObject(st->hResetDoneEvent, 50u);
            EnterCriticalSection(&st->cs);
        }

        /* Drain all in-flight and queued WAVEHDRs in exact FIFO submission order. */
        wod_collect_abort_locked(st, &abort_head, &abort_tail);

        st->paused = FALSE;
        st->io_error = FALSE;
        st->stalled = FALSE;
        st->submitted_out_bytes = 0u;
        st->consumed_out_bytes = 0u;
        st->submitted_in_bytes = 0u;
        st->last_pos_samples = 0u;
        st->sim_last_tick = GetTickCount();
        st->stall_ms = 0u;
        st->reset_req = FALSE;
        SetEvent(st->hWakeEvent);
        LeaveCriticalSection(&st->cs);

        while (abort_head) {
            WAVEHDR *next = abort_head->lpNext;
            abort_head->lpNext = 0;
            wod_notify(st, WOM_DONE, (DWORD_PTR)abort_head, 0u);
            abort_head = next;
        }
        return MMSYSERR_NOERROR;
    }

    case WODM_BREAKLOOP:
        return MMSYSERR_NOERROR;

    case WODM_GETPOS: {
        WOD_INST *st = (WOD_INST *)dwUser;
        MMTIME *mmt = (MMTIME *)dwParam1;
        if (!st || !mmt || dwParam2 < 8u)
            return MMSYSERR_INVALPARAM;

        EnterCriticalSection(&st->cs);
        if (!st->in_use) {
            LeaveCriticalSection(&st->cs);
            return MMSYSERR_INVALHANDLE;
        }
        wod_sync_consumed_locked(st);
        if (st->io_error) {
            SetEvent(st->hWakeEvent);
            LeaveCriticalSection(&st->cs);
            return MMSYSERR_ERROR;
        }

        DWORD out_frames = st->consumed_out_bytes >> 2;
        DWORD secs = out_frames / 48000u;
        DWORD rem  = out_frames % 48000u;
        DWORD in_samples = secs * st->rate + (rem * st->rate) / 48000u;
        if (in_samples < st->last_pos_samples)
            in_samples = st->last_pos_samples;
        st->last_pos_samples = in_samples;

        DWORD bps = (st->bits == 8u) ? 1u : 2u;
        DWORD in_frame_bytes = bps * (DWORD)st->channels;
        DWORD in_bytes = in_samples * in_frame_bytes;
        if (!st->stalled && st->pending_out_bytes == 0u &&
            st->consumed_out_bytes == st->submitted_out_bytes &&
            !st->conv_head && !st->cur_hdr && in_bytes < st->submitted_in_bytes) {
            in_bytes = st->submitted_in_bytes;
        }
        DWORD ms = secs * 1000u + (rem * 1000u) / 48000u;

        if (mmt->wType == TIME_MS) {
            mmt->u = ms;
        } else if (mmt->wType == TIME_SAMPLES) {
            mmt->u = in_samples;
        } else {
            mmt->wType = TIME_BYTES;
            mmt->u = in_bytes;
        }
        LeaveCriticalSection(&st->cs);
        return MMSYSERR_NOERROR;
    }

    case WODM_GETVOLUME: {
        DWORD *vol = (DWORD *)dwParam1;
        if (!vol)
            return MMSYSERR_INVALPARAM;
        *vol = g_inst.volume;
        return MMSYSERR_NOERROR;
    }

    case WODM_SETVOLUME: {
        EnterCriticalSection(&g_inst.cs);
        g_inst.volume = (DWORD)dwParam1;
        if (g_inst.in_use && g_inst.hDev != INVALID_HANDLE_VALUE) {
            DWORD ret = 0u;
            DeviceIoControl(g_inst.hDev, IOCTL_CS5536_SET_VOLUME, &g_inst.volume, 4u, 0, 0, &ret, 0);
        }
        LeaveCriticalSection(&g_inst.cs);
        return MMSYSERR_NOERROR;
    }

    default:
        return MMSYSERR_NOTSUPPORTED;
    }
}
