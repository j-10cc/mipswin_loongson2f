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
#define IOCTL_CS5536_GET_MIXER      0x80002020u
#define IOCTL_CS5536_SET_MIXER      0x80002024u
#define IOCTL_CS5536_REC_START      0x80002028u
#define IOCTL_CS5536_REC_STOP       0x8000202Cu
#define IOCTL_CS5536_REC_READ       0x80002030u
#define IOCTL_CS5536_PLAY_OPEN      0x80002034u
#define IOCTL_CS5536_PLAY_CLOSE     0x80002038u
#define IOCTL_CS5536_WRITE_STREAM   0x8000203Cu
#define IOCTL_CS5536_DRAIN_IDLE     0x80002040u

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


/* =========================================================================
 * Full-Duplex MME Extensions ported from NT4: WaveIn, Mixer, Aux & GM MIDI
 * ========================================================================= */
#define DRVM_INIT               100u
/* MME WaveIn messages */
#define WIDM_GETNUMDEVS         50u
#define WIDM_GETDEVCAPS         51u
#define WIDM_OPEN               52u
#define WIDM_CLOSE              53u
#define WIDM_PREPARE            54u
#define WIDM_UNPREPARE          55u
#define WIDM_ADDBUFFER          56u
#define WIDM_START              57u
#define WIDM_STOP               58u
#define WIDM_RESET              59u
#define WIDM_GETPOS             60u

/* MME MIDI Out messages */
#define MODM_GETNUMDEVS         1u
#define MODM_GETDEVCAPS         2u
#define MODM_OPEN               3u
#define MODM_CLOSE              4u
#define MODM_PREPARE            5u
#define MODM_UNPREPARE          6u
#define MODM_DATA               7u
#define MODM_LONGDATA           8u
#define MODM_RESET              9u
#define MODM_GETVOLUME          10u
#define MODM_SETVOLUME          11u
#define MODM_CACHEPATCHES       12u
#define MODM_CACHEDRUMPATCHES   13u

/* MME Mixer messages */
#define MXDM_GETNUMDEVS         1u
#define MXDM_GETDEVCAPS         2u
#define MXDM_OPEN               3u
#define MXDM_CLOSE              4u
#define MXDM_GETLINEINFO        5u
#define MXDM_GETLINECONTROLS    6u
#define MXDM_GETCONTROLDETAILS  7u
#define MXDM_SETCONTROLDETAILS  8u

/* MME Aux messages */
#define AUXDM_GETNUMDEVS        3u
#define AUXDM_GETDEVCAPS        4u
#define AUXDM_GETVOLUME         5u
#define AUXDM_SETVOLUME         6u

#define WIM_OPEN                0x03BEu
#define WIM_CLOSE               0x03BFu
#define WIM_DATA                0x03C0u
#define MOM_OPEN                0x03C7u
#define MOM_CLOSE               0x03C8u
#define MOM_DONE                0x03C9u
#define MM_MIXM_LINE_CHANGE     0x03D0u
#define MM_MIXM_CONTROL_CHANGE  0x03D1u

#define MMSYSERR_INVALFLAG      10u
#define MIXERR_INVALLINE        1024u
#define MIXERR_INVALCONTROL     1025u
#define MIXERR_INVALVALUE       1026u
#define MHDR_DONE               0x00000001u
#define MHDR_INQUEUE            0x00000004u
/* Mixer constants */
#define MIXER_GETLINEINFOF_DESTINATION      0x00000000u
#define MIXER_GETLINEINFOF_SOURCE           0x00000001u
#define MIXER_GETLINEINFOF_LINEID           0x00000002u
#define MIXER_GETLINEINFOF_COMPONENTTYPE    0x00000003u
#define MIXER_GETLINEINFOF_TARGETTYPE       0x00000004u
#define MIXER_GETLINEINFOF_QUERYMASK        0x0000000Fu

#define MIXER_GETLINECONTROLSF_ALL          0x00000000u
#define MIXER_GETLINECONTROLSF_ONEBYID      0x00000001u
#define MIXER_GETLINECONTROLSF_ONEBYTYPE    0x00000002u
#define MIXER_GETLINECONTROLSF_QUERYMASK    0x0000000Fu

#define MIXERLINE_LINEF_ACTIVE              0x00000001u
#define MIXERLINE_LINEF_SOURCE              0x80000000u

#define MIXERLINE_COMPONENTTYPE_DST_SPEAKERS    0x00000004u
#define MIXERLINE_COMPONENTTYPE_DST_WAVEIN      0x00000007u
#define MIXERLINE_COMPONENTTYPE_SRC_MICROPHONE  0x00001003u
#define MIXERLINE_COMPONENTTYPE_SRC_SYNTHESIZER 0x00001004u
#define MIXERLINE_COMPONENTTYPE_SRC_WAVEOUT     0x00001008u
#define MIXERLINE_COMPONENTTYPE_SRC_ANALOG      0x0000100Au

#define MIXERLINE_TARGETTYPE_UNDEFINED      0u
#define MIXERLINE_TARGETTYPE_WAVEOUT        1u
#define MIXERLINE_TARGETTYPE_WAVEIN         2u
#define MIXERLINE_TARGETTYPE_MIDIOUT        3u

#define MIXERCONTROL_CONTROLF_UNIFORM       0x00000001u
#define MIXERCONTROL_CONTROLTYPE_ONOFF      0x20010001u
#define MIXERCONTROL_CONTROLTYPE_MUTE       0x20010002u
#define MIXERCONTROL_CONTROLTYPE_VOLUME     0x50030001u

/* CS5536AC.SYS IOCTLs */
#define MIX_FLAG_MIC_MON_MUTE       0x00000001u
#define MIX_FLAG_REC_MUTE           0x00000002u
#define MIX_FLAG_MIC_BOOST_20DB     0x00000004u
#define MIX_FLAG_REC_SRC_SHIFT      8u
#define MIX_FLAG_REC_SRC_MASK       0x00000300u

/* Exact NT 4.0 MIPS mmsystem structures */
typedef struct {
    ULONG master_vol;
    ULONG master_mute;
    ULONG wave_vol;
    ULONG wave_mute;
    ULONG midi_vol;
    ULONG midi_mute;
    ULONG mic_mon_vol;
    ULONG rec_vol;
    ULONG flags;
} CS5536_MIXER_STATE;

typedef struct {
    BYTE  *lpData;
    DWORD  dwBufferLength;
    DWORD  dwBytesRecorded;
    DWORD  dwUser;
    DWORD  dwFlags;
    void  *lpNext;
    DWORD  reserved;
} MIDIHDR;

typedef struct { /* 80 bytes */
    WORD  wMid;
    WORD  wPid;
    DWORD vDriverVersion;
    WCHAR szPname[32];
    DWORD dwFormats;
    WORD  wChannels;
    WORD  wReserved1;
} WAVEINCAPSW;

typedef struct { /* 84 bytes */
    WORD  wMid;
    WORD  wPid;
    DWORD vDriverVersion;
    WCHAR szPname[32];
    WORD  wTechnology;
    WORD  wVoices;
    WORD  wNotes;
    WORD  wChannelMask;
    DWORD dwSupport;
} MIDIOUTCAPSW;

typedef struct { /* 80 bytes */
    WORD  wMid;
    WORD  wPid;
    DWORD vDriverVersion;
    WCHAR szPname[32];
    DWORD fdwSupport;
    DWORD cDestinations;
} MIXERCAPSW;

typedef struct { /* 80 bytes */
    WORD  wMid;
    WORD  wPid;
    DWORD vDriverVersion;
    WCHAR szPname[32];
    WORD  wTechnology;
    WORD  wReserved1;
    DWORD dwSupport;
} AUXCAPSW;

typedef struct { /* 280 bytes */
    DWORD cbStruct;
    DWORD dwDestination;
    DWORD dwSource;
    DWORD dwLineID;
    DWORD fdwLine;
    DWORD dwUser;
    DWORD dwComponentType;
    DWORD cChannels;
    DWORD cConnections;
    DWORD cControls;
    WCHAR szShortName[16];
    WCHAR szName[64];
    struct {
        DWORD dwType;
        DWORD dwDeviceID;
        WORD  wMid;
        WORD  wPid;
        DWORD vDriverVersion;
        WCHAR szPname[32];
    } Target;
} MIXERLINEW;

typedef struct { /* 228 bytes */
    DWORD cbStruct;
    DWORD dwControlID;
    DWORD dwControlType;
    DWORD fdwControl;
    DWORD cMultipleItems;
    WCHAR szShortName[16];
    WCHAR szName[64];
    DWORD Bounds[6];
    DWORD Metrics[6];
} MIXERCONTROLW;

typedef struct { /* 24 bytes */
    DWORD          cbStruct;
    DWORD          dwLineID;
    DWORD          dwControlID; /* union with dwControlType */
    DWORD          cControls;
    DWORD          cbmxctrl;
    MIXERCONTROLW *pamxctrl;
} MIXERLINECONTROLSW;

typedef struct { /* 24 bytes */
    DWORD  cbStruct;
    DWORD  dwControlID;
    DWORD  cChannels;
    DWORD  cMultipleItems;
    DWORD  cbDetails;
    PVOID  paDetails;
} MIXERCONTROLDETAILS;

static void mem_copy(void *dst, const void *src, DWORD n)
{
    BYTE *d = (BYTE *)dst;
    const BYTE *s = (const BYTE *)src;
    for (DWORD i = 0u; i < n; ++i)
        d[i] = s[i];
}

static DWORD rd_u32(const void *p)
{
    const BYTE *b = (const BYTE *)p;
    return (DWORD)b[0] | ((DWORD)b[1] << 8) | ((DWORD)b[2] << 16) | ((DWORD)b[3] << 24);
}

static WORD rd_u16(const void *p)
{
    const BYTE *b = (const BYTE *)p;
    return (WORD)((WORD)b[0] | ((WORD)b[1] << 8));
}

static void wstr_set_ascii(WCHAR *dst, DWORD max_chars, const char *src)
{
    DWORD i = 0u;
    while (src[i] && (i + 1u) < max_chars) {
        dst[i] = (WCHAR)(BYTE)src[i];
        i++;
    }
    dst[i] = 0u;
}

static HANDLE open_ac_dev(void)
{
    return CreateFileA("\\\\.\\CS5536AC0", GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, 0,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
}
static BOOL query_kernel_mixer(CS5536_MIXER_STATE *out)
{
    HANDLE h = open_ac_dev();
    if (h == INVALID_HANDLE_VALUE) {
        out->master_vol  = 0xD800D800u;
        out->master_mute = 0u;
        out->wave_vol    = 0xFFFFFFFFu;
        out->wave_mute   = 0u;
        out->midi_vol    = 0xE600E600u;
        out->midi_mute   = 0u;
        out->mic_mon_vol = 0x80008000u;
        out->rec_vol     = 0xC000C000u;
        out->flags       = MIX_FLAG_MIC_MON_MUTE | MIX_FLAG_MIC_BOOST_20DB;
        return FALSE;
    }
    DWORD ret = 0u;
    BOOL ok = DeviceIoControl(h, IOCTL_CS5536_GET_MIXER, 0, 0, out, sizeof(*out), &ret, 0);
    CloseHandle(h);
    return ok;
}

static BOOL commit_kernel_mixer(const CS5536_MIXER_STATE *in)
{
    HANDLE h = open_ac_dev();
    if (h == INVALID_HANDLE_VALUE)
        return FALSE;
    DWORD ret = 0u;
    BOOL ok = DeviceIoControl(h, IOCTL_CS5536_SET_MIXER, (PVOID)in, sizeof(*in), 0, 0, &ret, 0);
    CloseHandle(h);
    return ok;
}

/* =========================================================================
 * 1. MIXER SUBSYSTEM (mxdMessage + auxMessage)
 * ========================================================================= */
#define MAX_MXD_CLIENTS 8u

typedef struct {
    BOOL  in_use;
    HDRVR hmx;
    DWORD_PTR dwCallback;
    DWORD_PTR dwInstance;
    DWORD dwFlags;
} MXD_CLIENT;

static MXD_CLIENT g_mxd_clients[MAX_MXD_CLIENTS];

/* Control IDs:
 *   1: Master Volume      2: Master Mute
 *   3: Wave Volume        4: Wave Mute
 *   5: SW Synth Volume    6: SW Synth Mute
 *   7: Mic Monitor Vol    8: Mic Monitor Mute
 *   9: Mic Record Vol    10: Mic Record Mute   11: Mic +20dB Boost
 *  12: Stereo Mix Vol    13: Stereo Mix Select
 */
typedef struct {
    DWORD dwLineID;
    DWORD dwDestination;
    DWORD dwSource;
    DWORD fdwLine;
    DWORD dwComponentType;
    DWORD cChannels;
    DWORD cConnections;
    DWORD cControls;
    DWORD firstCtrlID;
    DWORD targetType;
    const char *shortName;
    const char *fullName;
} STATIC_LINE_DEF;

static const STATIC_LINE_DEF g_lines[6] = {
    { 0x00000000u, 0u, 0u, MIXERLINE_LINEF_ACTIVE,
      MIXERLINE_COMPONENTTYPE_DST_SPEAKERS, 2u, 3u, 2u, 1u,
      MIXERLINE_TARGETTYPE_WAVEOUT, "Volume Control", "Volume Control" },
    { 0x00010000u, 0u, 0u, MIXERLINE_LINEF_ACTIVE | MIXERLINE_LINEF_SOURCE,
      MIXERLINE_COMPONENTTYPE_SRC_WAVEOUT, 2u, 0u, 2u, 3u,
      MIXERLINE_TARGETTYPE_WAVEOUT, "Wave", "Wave" },
    { 0x00020000u, 0u, 1u, MIXERLINE_LINEF_ACTIVE | MIXERLINE_LINEF_SOURCE,
      MIXERLINE_COMPONENTTYPE_SRC_SYNTHESIZER, 2u, 0u, 2u, 5u,
      MIXERLINE_TARGETTYPE_MIDIOUT, "SW Synth", "MIDI Synthesizer" },
    { 0x00030000u, 0u, 2u, MIXERLINE_LINEF_ACTIVE | MIXERLINE_LINEF_SOURCE,
      MIXERLINE_COMPONENTTYPE_SRC_MICROPHONE, 1u, 0u, 2u, 7u,
      MIXERLINE_TARGETTYPE_UNDEFINED, "Microphone", "Microphone Monitor" },
    { 0x00000001u, 1u, 0u, MIXERLINE_LINEF_ACTIVE,
      MIXERLINE_COMPONENTTYPE_DST_WAVEIN, 2u, 2u, 0u, 0u,
      MIXERLINE_TARGETTYPE_WAVEIN, "Recording", "Recording Control" },
    { 0x00010001u, 1u, 0u, MIXERLINE_LINEF_ACTIVE | MIXERLINE_LINEF_SOURCE,
      MIXERLINE_COMPONENTTYPE_SRC_MICROPHONE, 2u, 0u, 3u, 9u,
      MIXERLINE_TARGETTYPE_WAVEIN, "Mic Rec", "Microphone Input" },
};

static const STATIC_LINE_DEF g_line_stereomix = {
    0x00020001u, 1u, 1u, MIXERLINE_LINEF_ACTIVE | MIXERLINE_LINEF_SOURCE,
    MIXERLINE_COMPONENTTYPE_SRC_ANALOG, 2u, 0u, 2u, 12u,
    MIXERLINE_TARGETTYPE_WAVEIN, "Stereo Mix", "Stereo Mix"
};

typedef struct {
    DWORD ctrlID;
    DWORD lineID;
    DWORD ctrlType;
    const char *shortName;
    const char *fullName;
} STATIC_CTRL_DEF;

static const STATIC_CTRL_DEF g_ctrls[13] = {
    {  1u, 0x00000000u, MIXERCONTROL_CONTROLTYPE_VOLUME, "Volume",     "Master Volume" },
    {  2u, 0x00000000u, MIXERCONTROL_CONTROLTYPE_MUTE,   "Mute",       "Master Mute" },
    {  3u, 0x00010000u, MIXERCONTROL_CONTROLTYPE_VOLUME, "Wave",       "Wave Volume" },
    {  4u, 0x00010000u, MIXERCONTROL_CONTROLTYPE_MUTE,   "Mute",       "Wave Mute" },
    {  5u, 0x00020000u, MIXERCONTROL_CONTROLTYPE_VOLUME, "Synth",      "MIDI Synth Volume" },
    {  6u, 0x00020000u, MIXERCONTROL_CONTROLTYPE_MUTE,   "Mute",       "MIDI Synth Mute" },
    {  7u, 0x00030000u, MIXERCONTROL_CONTROLTYPE_VOLUME, "Mic",        "Mic Monitor Volume" },
    {  8u, 0x00030000u, MIXERCONTROL_CONTROLTYPE_MUTE,   "Mute",       "Mic Monitor Mute" },
    {  9u, 0x00010001u, MIXERCONTROL_CONTROLTYPE_VOLUME, "Rec Vol",    "Mic Record Level" },
    { 10u, 0x00010001u, MIXERCONTROL_CONTROLTYPE_MUTE,   "Mute",       "Record Mute" },
    { 11u, 0x00010001u, MIXERCONTROL_CONTROLTYPE_ONOFF,  "Mic Boost",  "+20dB Mic Boost" },
    { 12u, 0x00020001u, MIXERCONTROL_CONTROLTYPE_VOLUME, "Mix Vol",    "Stereo Mix Level" },
    { 13u, 0x00020001u, MIXERCONTROL_CONTROLTYPE_ONOFF,  "Use Mix",    "Record Stereo Mix" },
};

static const STATIC_LINE_DEF *get_line_by_idx(DWORD idx)
{
    if (idx < 6u) return &g_lines[idx];
    if (idx == 6u) return &g_line_stereomix;
    return 0;
}

static void fill_mixer_line(MIXERLINEW *ml, const STATIC_LINE_DEF *def)
{
    MIXERLINEW tmp;
    mem_zero(&tmp, sizeof(tmp));
    tmp.cbStruct = sizeof(MIXERLINEW);
    tmp.dwDestination = def->dwDestination;
    tmp.dwSource = def->dwSource;
    tmp.dwLineID = def->dwLineID;
    tmp.fdwLine = def->fdwLine;
    tmp.dwComponentType = def->dwComponentType;
    tmp.cChannels = def->cChannels;
    tmp.cConnections = def->cConnections;
    tmp.cControls = def->cControls;
    wstr_set_ascii(tmp.szShortName, 16u, def->shortName);
    wstr_set_ascii(tmp.szName, 64u, def->fullName);
    tmp.Target.dwType = def->targetType;
    tmp.Target.dwDeviceID = 0u;
    tmp.Target.wMid = 1u;
    tmp.Target.wPid = 104u;
    tmp.Target.vDriverVersion = 0x0351u;
    if (def->targetType == MIXERLINE_TARGETTYPE_MIDIOUT)
        wstr_set_ascii(tmp.Target.szPname, 32u, "CS5536 AC97 Synth (ALC203)");
    else if (def->targetType == MIXERLINE_TARGETTYPE_WAVEIN)
        wstr_set_ascii(tmp.Target.szPname, 32u, "CS5536 AC97 Mic/In (ALC203)");
    else
        wstr_set_ascii(tmp.Target.szPname, 32u, "CS5536 AC97 (ALC203)");
    mem_copy(ml, &tmp, sizeof(tmp));
}

static void fill_mixer_ctrl(MIXERCONTROLW *mc, const STATIC_CTRL_DEF *def)
{
    MIXERCONTROLW tmp;
    mem_zero(&tmp, sizeof(tmp));
    tmp.cbStruct = sizeof(MIXERCONTROLW);
    tmp.dwControlID = def->ctrlID;
    tmp.dwControlType = def->ctrlType;
    wstr_set_ascii(tmp.szShortName, 16u, def->shortName);
    wstr_set_ascii(tmp.szName, 64u, def->fullName);
    if (def->ctrlType == MIXERCONTROL_CONTROLTYPE_VOLUME) {
        tmp.fdwControl = (def->ctrlID == 7u) ? MIXERCONTROL_CONTROLF_UNIFORM : 0u;
        tmp.Bounds[0] = 0u;
        tmp.Bounds[1] = 65535u;
        tmp.Metrics[0] = 192u;
    } else {
        tmp.fdwControl = MIXERCONTROL_CONTROLF_UNIFORM;
        tmp.Bounds[0] = 0u;
        tmp.Bounds[1] = 1u;
        tmp.Metrics[0] = 0u;
    }
    mem_copy(mc, &tmp, sizeof(tmp));
}

static void notify_mixer_clients(DWORD ctrl_id)
{
    for (DWORD i = 0u; i < MAX_MXD_CLIENTS; ++i) {
        if (g_mxd_clients[i].in_use && g_mxd_clients[i].dwCallback) {
            DriverCallback((DWORD_PTR)g_mxd_clients[i].dwCallback,
                           g_mxd_clients[i].dwFlags >> 16,
                           g_mxd_clients[i].hmx,
                           MM_MIXM_CONTROL_CHANGE,
                           g_mxd_clients[i].dwInstance,
                           ctrl_id, 0u);
        }
    }
}

DWORD mxdMessage(UINT uDeviceID, UINT uMsg, DWORD_PTR dwUser, DWORD_PTR dwParam1, DWORD_PTR dwParam2)
{
    if (uMsg == DRVM_INIT)
        return MMSYSERR_NOERROR;
    if (uMsg == MXDM_GETNUMDEVS)
        return 1u;
    if (uDeviceID != 0u)
        return MMSYSERR_BADDEVICEID;

    switch (uMsg) {
    case MXDM_GETDEVCAPS: {
        if (!dwParam1 || dwParam2 < 16u)
            return MMSYSERR_INVALPARAM;
        MIXERCAPSW tmp;
        mem_zero(&tmp, sizeof(tmp));
        tmp.wMid = 1u;
        tmp.wPid = 104u;
        tmp.vDriverVersion = 0x0351u;
        wstr_set_ascii(tmp.szPname, 32u, "CS5536 AC97 Mixer (ALC203)");
        tmp.fdwSupport = 0u;
        tmp.cDestinations = 2u;
        DWORD n = (dwParam2 < sizeof(tmp)) ? dwParam2 : (DWORD)sizeof(tmp);
        mem_copy((PVOID)(uintptr_t)dwParam1, &tmp, n);
        return MMSYSERR_NOERROR;
    }

    case MXDM_OPEN: {
        if (!dwUser || !dwParam1)
            return MMSYSERR_INVALPARAM;
        const BYTE *desc = (const BYTE *)(uintptr_t)dwParam1;
        DWORD slot = MAX_MXD_CLIENTS;
        for (DWORD i = 0u; i < MAX_MXD_CLIENTS; ++i) {
            if (!g_mxd_clients[i].in_use) { slot = i; break; }
        }
        if (slot == MAX_MXD_CLIENTS)
            slot = 0u;
        g_mxd_clients[slot].in_use = TRUE;
        g_mxd_clients[slot].hmx = (HDRVR)(uintptr_t)*(const DWORD_PTR *)(desc + 0u);
        g_mxd_clients[slot].dwCallback = *(const DWORD_PTR *)(desc + 2u * sizeof(DWORD_PTR));
        g_mxd_clients[slot].dwInstance = *(const DWORD_PTR *)(desc + 3u * sizeof(DWORD_PTR));
        g_mxd_clients[slot].dwFlags = (DWORD)dwParam2;
        *(DWORD_PTR *)(uintptr_t)dwUser = (DWORD_PTR)(slot + 1u);
        return MMSYSERR_NOERROR;
    }

    case MXDM_CLOSE: {
        if (dwUser >= 1u && dwUser <= MAX_MXD_CLIENTS)
            g_mxd_clients[dwUser - 1u].in_use = FALSE;
        return MMSYSERR_NOERROR;
    }

    case MXDM_GETLINEINFO: {
        MIXERLINEW *ml = (MIXERLINEW *)(uintptr_t)dwParam1;
        if (!ml || ml->cbStruct < sizeof(MIXERLINEW))
            return MMSYSERR_INVALPARAM;
        DWORD q = dwParam2 & MIXER_GETLINEINFOF_QUERYMASK;
        const STATIC_LINE_DEF *found = 0;
        for (DWORD i = 0u; i < 7u; ++i) {
            const STATIC_LINE_DEF *cand = get_line_by_idx(i);
            if (q == MIXER_GETLINEINFOF_DESTINATION) {
                if (!(cand->fdwLine & MIXERLINE_LINEF_SOURCE) && cand->dwDestination == ml->dwDestination)
                    { found = cand; break; }
            } else if (q == MIXER_GETLINEINFOF_SOURCE) {
                if ((cand->fdwLine & MIXERLINE_LINEF_SOURCE) &&
                    cand->dwDestination == ml->dwDestination && cand->dwSource == ml->dwSource)
                    { found = cand; break; }
            } else if (q == MIXER_GETLINEINFOF_LINEID) {
                if (cand->dwLineID == ml->dwLineID)
                    { found = cand; break; }
            } else if (q == MIXER_GETLINEINFOF_COMPONENTTYPE) {
                if (cand->dwComponentType == ml->dwComponentType)
                    { found = cand; break; }
            } else if (q == MIXER_GETLINEINFOF_TARGETTYPE) {
                if (cand->targetType == ml->Target.dwType && cand->targetType != 0u)
                    { found = cand; break; }
            }
        }
        if (!found)
            return MIXERR_INVALLINE;
        fill_mixer_line(ml, found);
        return MMSYSERR_NOERROR;
    }

    case MXDM_GETLINECONTROLS: {
        MIXERLINECONTROLSW *mlc = (MIXERLINECONTROLSW *)(uintptr_t)dwParam1;
        if (!mlc || mlc->cbStruct < sizeof(MIXERLINECONTROLSW) || !mlc->pamxctrl ||
            mlc->cbmxctrl < sizeof(MIXERCONTROLW))
            return MMSYSERR_INVALPARAM;
        DWORD q = dwParam2 & MIXER_GETLINECONTROLSF_QUERYMASK;
        BYTE *dst = (BYTE *)mlc->pamxctrl;
        if (q == MIXER_GETLINECONTROLSF_ONEBYID) {
            for (DWORD i = 0u; i < 13u; ++i) {
                if (g_ctrls[i].ctrlID == mlc->dwControlID) {
                    fill_mixer_ctrl((MIXERCONTROLW *)dst, &g_ctrls[i]);
                    return MMSYSERR_NOERROR;
                }
            }
            return MIXERR_INVALCONTROL;
        } else if (q == MIXER_GETLINECONTROLSF_ONEBYTYPE) {
            for (DWORD i = 0u; i < 13u; ++i) {
                if (g_ctrls[i].lineID == mlc->dwLineID && g_ctrls[i].ctrlType == mlc->dwControlID) {
                    fill_mixer_ctrl((MIXERCONTROLW *)dst, &g_ctrls[i]);
                    return MMSYSERR_NOERROR;
                }
            }
            return MIXERR_INVALCONTROL;
        } else if (q == MIXER_GETLINECONTROLSF_ALL) {
            DWORD written = 0u;
            for (DWORD i = 0u; i < 13u && written < mlc->cControls; ++i) {
                if (g_ctrls[i].lineID == mlc->dwLineID) {
                    fill_mixer_ctrl((MIXERCONTROLW *)(dst + written * mlc->cbmxctrl), &g_ctrls[i]);
                    written++;
                }
            }
            return (written > 0u) ? MMSYSERR_NOERROR : MIXERR_INVALCONTROL;
        }
        return MMSYSERR_INVALFLAG;
    }

    case MXDM_GETCONTROLDETAILS: {
        MIXERCONTROLDETAILS *mcd = (MIXERCONTROLDETAILS *)(uintptr_t)dwParam1;
        if (!mcd || mcd->cbStruct < sizeof(MIXERCONTROLDETAILS) || !mcd->paDetails || mcd->cbDetails < 4u)
            return MMSYSERR_INVALPARAM;
        CS5536_MIXER_STATE ms;
        query_kernel_mixer(&ms);
        DWORD *vals = (DWORD *)mcd->paDetails;
        DWORD cid = mcd->dwControlID;
        if (cid == 1u || cid == 3u || cid == 5u || cid == 7u || cid == 9u || cid == 12u) {
            ULONG packed = ms.master_vol;
            if (cid == 3u) packed = ms.wave_vol;
            else if (cid == 5u) packed = ms.midi_vol;
            else if (cid == 7u) packed = ms.mic_mon_vol;
            else if (cid == 9u || cid == 12u) packed = ms.rec_vol;
            DWORD l = packed & 0xffffu;
            DWORD r = (packed >> 16) & 0xffffu;
            if (mcd->cChannels >= 2u) {
                vals[0] = l;
                vals[1] = r;
            } else {
                vals[0] = (l >= r) ? l : r;
            }
            return MMSYSERR_NOERROR;
        }
        if (cid == 2u)  { vals[0] = ms.master_mute ? 1u : 0u; return MMSYSERR_NOERROR; }
        if (cid == 4u)  { vals[0] = ms.wave_mute ? 1u : 0u; return MMSYSERR_NOERROR; }
        if (cid == 6u)  { vals[0] = ms.midi_mute ? 1u : 0u; return MMSYSERR_NOERROR; }
        if (cid == 8u)  { vals[0] = (ms.flags & MIX_FLAG_MIC_MON_MUTE) ? 1u : 0u; return MMSYSERR_NOERROR; }
        if (cid == 10u) { vals[0] = (ms.flags & MIX_FLAG_REC_MUTE) ? 1u : 0u; return MMSYSERR_NOERROR; }
        if (cid == 11u) { vals[0] = (ms.flags & MIX_FLAG_MIC_BOOST_20DB) ? 1u : 0u; return MMSYSERR_NOERROR; }
        if (cid == 13u) {
            DWORD src = (ms.flags & MIX_FLAG_REC_SRC_MASK) >> MIX_FLAG_REC_SRC_SHIFT;
            vals[0] = (src == 1u) ? 1u : 0u;
            return MMSYSERR_NOERROR;
        }
        return MIXERR_INVALCONTROL;
    }

    case MXDM_SETCONTROLDETAILS: {
        MIXERCONTROLDETAILS *mcd = (MIXERCONTROLDETAILS *)(uintptr_t)dwParam1;
        if (!mcd || mcd->cbStruct < sizeof(MIXERCONTROLDETAILS) || !mcd->paDetails || mcd->cbDetails < 4u)
            return MMSYSERR_INVALPARAM;
        CS5536_MIXER_STATE ms;
        query_kernel_mixer(&ms);
        const DWORD *vals = (const DWORD *)mcd->paDetails;
        DWORD cid = mcd->dwControlID;
        if (cid == 1u || cid == 3u || cid == 5u || cid == 7u || cid == 9u || cid == 12u) {
            DWORD l = vals[0];
            if (l > 65535u) l = 65535u;
            DWORD r = (mcd->cChannels >= 2u) ? vals[1] : l;
            if (r > 65535u) r = 65535u;
            ULONG packed = l | (r << 16);
            if (cid == 1u) ms.master_vol = packed;
            else if (cid == 3u) ms.wave_vol = packed;
            else if (cid == 5u) ms.midi_vol = packed;
            else if (cid == 7u) ms.mic_mon_vol = packed;
            else ms.rec_vol = packed;
            commit_kernel_mixer(&ms);
            notify_mixer_clients(cid);
            return MMSYSERR_NOERROR;
        }
        DWORD b = vals[0] ? 1u : 0u;
        if (cid == 2u) ms.master_mute = b;
        else if (cid == 4u) ms.wave_mute = b;
        else if (cid == 6u) ms.midi_mute = b;
        else if (cid == 8u) {
            if (b) ms.flags |= MIX_FLAG_MIC_MON_MUTE; else ms.flags &= ~MIX_FLAG_MIC_MON_MUTE;
        } else if (cid == 10u) {
            if (b) ms.flags |= MIX_FLAG_REC_MUTE; else ms.flags &= ~MIX_FLAG_REC_MUTE;
        } else if (cid == 11u) {
            if (b) ms.flags |= MIX_FLAG_MIC_BOOST_20DB; else ms.flags &= ~MIX_FLAG_MIC_BOOST_20DB;
        } else if (cid == 13u) {
            ms.flags &= ~MIX_FLAG_REC_SRC_MASK;
            if (b) ms.flags |= (1u << MIX_FLAG_REC_SRC_SHIFT);
        } else {
            return MIXERR_INVALCONTROL;
        }
        commit_kernel_mixer(&ms);
        notify_mixer_clients(cid);
        return MMSYSERR_NOERROR;
    }

    default:
        return MMSYSERR_NOTSUPPORTED;
    }
}

DWORD auxMessage(UINT uDeviceID, UINT uMsg, DWORD_PTR dwUser, DWORD_PTR dwParam1, DWORD_PTR dwParam2)
{
    (void)dwUser;
    if (uMsg == DRVM_INIT) return MMSYSERR_NOERROR;
    if (uMsg == AUXDM_GETNUMDEVS) return 1u;
    if (uDeviceID != 0u) return MMSYSERR_BADDEVICEID;
    if (uMsg == AUXDM_GETDEVCAPS) {
        if (!dwParam1 || dwParam2 < 16u) return MMSYSERR_INVALPARAM;
        AUXCAPSW tmp;
        mem_zero(&tmp, sizeof(tmp));
        tmp.wMid = 1u; tmp.wPid = 106u; tmp.vDriverVersion = 0x0351u;
        wstr_set_ascii(tmp.szPname, 32u, "CS5536 AC97 Master Aux");
        tmp.wTechnology = 2u;
        tmp.dwSupport = 3u;
        DWORD n = (dwParam2 < sizeof(tmp)) ? dwParam2 : (DWORD)sizeof(tmp);
        mem_copy((PVOID)(uintptr_t)dwParam1, &tmp, n);
        return MMSYSERR_NOERROR;
    }
    if (uMsg == AUXDM_GETVOLUME) {
        if (!dwParam1) return MMSYSERR_INVALPARAM;
        CS5536_MIXER_STATE ms;
        query_kernel_mixer(&ms);
        *(DWORD *)(uintptr_t)dwParam1 = ms.master_mute ? 0u : ms.master_vol;
        return MMSYSERR_NOERROR;
    }
    if (uMsg == AUXDM_SETVOLUME) {
        CS5536_MIXER_STATE ms;
        query_kernel_mixer(&ms);
        ms.master_vol = (DWORD)dwParam1;
        ms.master_mute = (dwParam1 == 0u) ? 1u : 0u;
        commit_kernel_mixer(&ms);
        notify_mixer_clients(1u);
        return MMSYSERR_NOERROR;
    }
    return MMSYSERR_NOTSUPPORTED;
}

/* =========================================================================
 * 3. WAVEIN SUBSYSTEM (widMessage — Microphone & Stereo Mix Recording)
 * ========================================================================= */
typedef struct {
    HANDLE          hDev;
    HANDLE          hWaveIn;
    HANDLE          hThread;
    DWORD           dwCallback;
    DWORD           dwInstance;
    DWORD           dwFlags;
    DWORD           rate;
    WORD            channels;
    WORD            bits;
    DWORD           bytes_recorded;
    WAVEHDR        *q_head;
    WAVEHDR        *q_tail;
    volatile BOOL   in_use;
    volatile BOOL   capturing;
    volatile BOOL   stop_thread;
    CRITICAL_SECTION_BUF cs;
} WID_INST;

static WID_INST g_wid;
static int16_t  g_rec_raw[1920]; /* 960 stereo frames = 3840 B (20 ms at 48 kHz) */

static void wid_notify(WID_INST *st, DWORD msg, DWORD_PTR p1, DWORD_PTR p2)
{
    if (st->dwCallback)
        DriverCallback((DWORD_PTR)st->dwCallback, st->dwFlags >> 16, st->hWaveIn, msg, st->dwInstance, p1, p2);
}

static DWORD wid_worker_thread(PVOID param)
{
    WID_INST *st = (WID_INST *)param;
    DWORD phase = 0u;
    DWORD step = (48000u << 12) / (st->rate ? st->rate : 48000u);
    if (step == 0u) step = 4096u;

    while (!st->stop_thread) {
        if (!st->capturing) {
            Sleep(15u);
            continue;
        }
        DWORD got_bytes = 0u;
        DeviceIoControl(st->hDev, IOCTL_CS5536_REC_READ, 0, 0, g_rec_raw, sizeof(g_rec_raw), &got_bytes, 0);
        if (got_bytes < 4u) {
            Sleep(15u);
            continue;
        }
        DWORD in_frames = got_bytes >> 2;
        DWORD in_limit = in_frames << 12;

        while (phase < in_limit && st->capturing && !st->stop_thread) {
            EnterCriticalSection(&st->cs);
            WAVEHDR *hdr = st->q_head;
            LeaveCriticalSection(&st->cs);
            if (!hdr) {
                phase = in_limit;
                break;
            }

            DWORD bps = (st->bits == 8u) ? 1u : 2u;
            DWORD frame_sz = bps * (DWORD)st->channels;
            while (phase < in_limit && (hdr->dwBytesRecorded + frame_sz) <= hdr->dwBufferLength) {
                DWORD idx = phase >> 12;
                int32_t l = g_rec_raw[idx * 2u];
                int32_t r = g_rec_raw[idx * 2u + 1u];
                BYTE *dst = hdr->lpData + hdr->dwBytesRecorded;
                if (st->channels == 1u) {
                    int32_t mono = (l + r) >> 1;
                    if (st->bits == 8u) {
                        dst[0] = (BYTE)((mono >> 8) + 128);
                    } else {
                        WORD u = (WORD)(int16_t)mono;
                        dst[0] = (BYTE)(u & 0xffu);
                        dst[1] = (BYTE)(u >> 8);
                    }
                } else {
                    if (st->bits == 8u) {
                        dst[0] = (BYTE)((l >> 8) + 128);
                        dst[1] = (BYTE)((r >> 8) + 128);
                    } else {
                        WORD ul = (WORD)(int16_t)l;
                        WORD ur = (WORD)(int16_t)r;
                        dst[0] = (BYTE)(ul & 0xffu); dst[1] = (BYTE)(ul >> 8);
                        dst[2] = (BYTE)(ur & 0xffu); dst[3] = (BYTE)(ur >> 8);
                    }
                }
                hdr->dwBytesRecorded += frame_sz;
                st->bytes_recorded += frame_sz;
                phase += step;
            }

            if ((hdr->dwBytesRecorded + frame_sz) > hdr->dwBufferLength) {
                EnterCriticalSection(&st->cs);
                if (st->q_head == hdr) {
                    st->q_head = (WAVEHDR *)hdr->lpNext;
                    if (!st->q_head) st->q_tail = 0;
                }
                hdr->lpNext = 0;
                hdr->dwFlags &= ~WHDR_INQUEUE;
                hdr->dwFlags |= WHDR_DONE;
                LeaveCriticalSection(&st->cs);
                wid_notify(st, WIM_DATA, (DWORD_PTR)hdr, 0u);
            }
        }
        if (phase >= in_limit)
            phase -= in_limit;
        Sleep(18u);
    }
    return 0u;
}

static void wid_flush_queue(WID_INST *st)
{
    for (;;) {
        EnterCriticalSection(&st->cs);
        WAVEHDR *hdr = st->q_head;
        if (hdr) {
            st->q_head = (WAVEHDR *)hdr->lpNext;
            if (!st->q_head) st->q_tail = 0;
            hdr->lpNext = 0;
            hdr->dwFlags &= ~WHDR_INQUEUE;
            hdr->dwFlags |= WHDR_DONE;
        }
        LeaveCriticalSection(&st->cs);
        if (!hdr)
            break;
        wid_notify(st, WIM_DATA, (DWORD_PTR)hdr, 0u);
    }
}

DWORD widMessage(UINT uDeviceID, UINT uMsg, DWORD_PTR dwUser, DWORD_PTR dwParam1, DWORD_PTR dwParam2)
{
    if (uMsg == DRVM_INIT) return MMSYSERR_NOERROR;
    if (uMsg == WIDM_GETNUMDEVS) return 1u;
    if (uDeviceID != 0u) return MMSYSERR_BADDEVICEID;

    switch (uMsg) {
    case WIDM_GETDEVCAPS: {
        if (!dwParam1 || dwParam2 < 16u) return MMSYSERR_INVALPARAM;
        WAVEINCAPSW tmp;
        mem_zero(&tmp, sizeof(tmp));
        tmp.wMid = 1u; tmp.wPid = 105u; tmp.vDriverVersion = 0x0351u;
        wstr_set_ascii(tmp.szPname, 32u, "CS5536 AC97 Mic/In (ALC203)");
        tmp.dwFormats = 0x00000FFFu;
        tmp.wChannels = 2u;
        DWORD n = (dwParam2 < sizeof(tmp)) ? dwParam2 : (DWORD)sizeof(tmp);
        mem_copy((PVOID)(uintptr_t)dwParam1, &tmp, n);
        return MMSYSERR_NOERROR;
    }

    case WIDM_OPEN: {
        if (!dwParam1) return MMSYSERR_INVALPARAM;
        const BYTE *desc = (const BYTE *)(uintptr_t)dwParam1;
        const BYTE *fmt = (const BYTE *)(uintptr_t)*(const DWORD_PTR *)(desc + sizeof(DWORD_PTR));
        if (!fmt) return MMSYSERR_INVALPARAM;
        WORD tag = rd_u16(fmt + 0u);
        WORD ch  = rd_u16(fmt + 2u);
        DWORD sr = rd_u32(fmt + 4u);
        WORD bps = rd_u16(fmt + 14u);
        if (tag != WAVE_FORMAT_PCM || (ch != 1u && ch != 2u) ||
            (bps != 8u && bps != 16u) || sr < 8000u || sr > 48000u)
            return WAVERR_BADFORMAT;
        if (dwParam2 & WAVE_FORMAT_QUERY)
            return MMSYSERR_NOERROR;
        if (g_wid.in_use)
            return MMSYSERR_ALLOCATED;

        HANDLE h = open_ac_dev();
        if (h == INVALID_HANDLE_VALUE)
            return MMSYSERR_ERROR;

        mem_zero(&g_wid, sizeof(g_wid));
        InitializeCriticalSection(&g_wid.cs);
        g_wid.hDev = h;
        g_wid.hWaveIn = (HANDLE)(uintptr_t)*(const DWORD_PTR *)(desc + 0u);
        g_wid.dwCallback = *(const DWORD_PTR *)(desc + 2u * sizeof(DWORD_PTR));
        g_wid.dwInstance = *(const DWORD_PTR *)(desc + 3u * sizeof(DWORD_PTR));
        g_wid.dwFlags = (DWORD)dwParam2;
        g_wid.rate = sr;
        g_wid.channels = ch;
        g_wid.bits = bps;
        g_wid.in_use = TRUE;
        DWORD tid = 0u;
        g_wid.hThread = CreateThread(0, 16384u, (PVOID)wid_worker_thread, &g_wid, 0u, &tid);

        *(DWORD_PTR *)(uintptr_t)dwUser = (DWORD_PTR)&g_wid;
        wid_notify(&g_wid, WIM_OPEN, 0u, 0u);
        return MMSYSERR_NOERROR;
    }

    case WIDM_CLOSE: {
        WID_INST *st = (WID_INST *)(uintptr_t)dwUser;
        if (!st || !st->in_use) return MMSYSERR_INVALHANDLE;
        if (st->q_head) return WAVERR_STILLPLAYING;
        st->capturing = FALSE;
        st->stop_thread = TRUE;
        DWORD ret = 0u;
        DeviceIoControl(st->hDev, IOCTL_CS5536_REC_STOP, 0, 0, 0, 0, &ret, 0);
        if (st->hThread) {
            WaitForSingleObject(st->hThread, 1000u);
            CloseHandle(st->hThread);
            st->hThread = 0;
        }
        CloseHandle(st->hDev);
        DeleteCriticalSection(&st->cs);
        st->in_use = FALSE;
        wid_notify(st, WIM_CLOSE, 0u, 0u);
        return MMSYSERR_NOERROR;
    }

    case WIDM_PREPARE:
    case WIDM_UNPREPARE:
        return MMSYSERR_NOTSUPPORTED;

    case WIDM_ADDBUFFER: {
        WID_INST *st = (WID_INST *)(uintptr_t)dwUser;
        WAVEHDR *hdr = (WAVEHDR *)(uintptr_t)dwParam1;
        if (!st || !st->in_use) return MMSYSERR_INVALHANDLE;
        if (!hdr || !hdr->lpData) return MMSYSERR_INVALPARAM;
        hdr->dwBytesRecorded = 0u;
        hdr->lpNext = 0;
        hdr->dwFlags &= ~WHDR_DONE;
        hdr->dwFlags |= WHDR_INQUEUE;
        EnterCriticalSection(&st->cs);
        if (st->q_tail) st->q_tail->lpNext = hdr;
        else st->q_head = hdr;
        st->q_tail = hdr;
        LeaveCriticalSection(&st->cs);
        return MMSYSERR_NOERROR;
    }

    case WIDM_START: {
        WID_INST *st = (WID_INST *)(uintptr_t)dwUser;
        if (!st || !st->in_use) return MMSYSERR_INVALHANDLE;
        DWORD ret = 0u;
        DeviceIoControl(st->hDev, IOCTL_CS5536_REC_START, 0, 0, 0, 0, &ret, 0);
        st->capturing = TRUE;
        return MMSYSERR_NOERROR;
    }

    case WIDM_STOP: {
        WID_INST *st = (WID_INST *)(uintptr_t)dwUser;
        if (!st || !st->in_use) return MMSYSERR_INVALHANDLE;
        st->capturing = FALSE;
        DWORD ret = 0u;
        DeviceIoControl(st->hDev, IOCTL_CS5536_REC_STOP, 0, 0, 0, 0, &ret, 0);
        /* Return current head buffer if partially filled */
        EnterCriticalSection(&st->cs);
        WAVEHDR *hdr = st->q_head;
        if (hdr && hdr->dwBytesRecorded > 0u) {
            st->q_head = (WAVEHDR *)hdr->lpNext;
            if (!st->q_head) st->q_tail = 0;
            hdr->lpNext = 0;
            hdr->dwFlags &= ~WHDR_INQUEUE;
            hdr->dwFlags |= WHDR_DONE;
        } else {
            hdr = 0;
        }
        LeaveCriticalSection(&st->cs);
        if (hdr)
            wid_notify(st, WIM_DATA, (DWORD_PTR)hdr, 0u);
        return MMSYSERR_NOERROR;
    }

    case WIDM_RESET: {
        WID_INST *st = (WID_INST *)(uintptr_t)dwUser;
        if (!st || !st->in_use) return MMSYSERR_INVALHANDLE;
        st->capturing = FALSE;
        DWORD ret = 0u;
        DeviceIoControl(st->hDev, IOCTL_CS5536_REC_STOP, 0, 0, 0, 0, &ret, 0);
        wid_flush_queue(st);
        st->bytes_recorded = 0u;
        return MMSYSERR_NOERROR;
    }

    case WIDM_GETPOS: {
        WID_INST *st = (WID_INST *)(uintptr_t)dwUser;
        MMTIME *mmt = (MMTIME *)(uintptr_t)dwParam1;
        if (!st || !st->in_use || !mmt) return MMSYSERR_INVALPARAM;
        mmt->wType = 0x0004u;
        mmt->u = st->bytes_recorded;
        return MMSYSERR_NOERROR;
    }

    default:
        return MMSYSERR_NOTSUPPORTED;
    }
}

/* =========================================================================
 * 4. 16-CHANNEL GENERAL MIDI SOFTWARE SYNTHESIZER (modMessage)
 * ========================================================================= */
#define MIDI_MAX_VOICES 24u
#define SYNTH_CHUNK_FRAMES 960u /* 20 ms at 48,000 Hz */

/* Quarter-wave 64-entry sine lookup -> 256-entry full cycle (-32767..+32767) */
static const int16_t g_sin_q64[65] = {
        0,   804,  1608,  2410,  3212,  4011,  4808,  5602,
     6393,  7179,  7962,  8739,  9512, 10278, 11039, 11793,
    12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530,
    18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594,
    23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790,
    27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
    30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971,
    32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757, 32767
};

/* 12-semitone 32-bit phase increments at 48,000 Hz for MIDI Octave 9 (notes 108..119, C8..B8):
 * step = round(freq * 2^32 / 48000). Lower octaves shift right by (9 - note/12)! */
static const DWORD g_oct9_step[12] = {
    374558285u, 396830688u, 420427481u, 445427423u,
    471913904u, 499975365u, 529705434u, 561203363u,
    594574252u, 629929493u, 667387049u, 707071923u
};

static int32_t fast_sin256(DWORD idx)
{
    idx &= 255u;
    if (idx < 64u)  return (int32_t)g_sin_q64[idx];
    if (idx < 128u) return (int32_t)g_sin_q64[128u - idx];
    if (idx < 192u) return -(int32_t)g_sin_q64[idx - 128u];
    return -(int32_t)g_sin_q64[256u - idx];
}

static DWORD midi_note_step(DWORD note, int32_t bend_14)
{
    if (note > 127u) note = 127u;
    DWORD oct = note / 12u;
    DWORD semi = note % 12u;
    DWORD base = g_oct9_step[semi];
    if (oct < 9u)
        base >>= (9u - oct);
    else if (oct > 9u)
        base <<= (oct - 9u);

    /* Pitch bend: 0..16383 (center 8192) -> ±2 semitones (~±12.2%) */
    int32_t delta = bend_14 - 8192;
    if (delta != 0) {
        int32_t adj = ((int32_t)(base >> 7) * delta) >> 9;
        base = (DWORD)((int32_t)base + adj);
    }
    return base;
}

typedef struct {
    BYTE  active;
    BYTE  releasing;
    BYTE  held_by_sustain;
    BYTE  ch;
    BYTE  note;
    BYTE  vel;
    BYTE  prog;
    BYTE  is_drum;
    DWORD phase;
    DWORD step;
    int32_t pitch_drop; /* for kick/tom percussion sweep */
    int32_t env;        /* 0 .. (1<<22) */
    int32_t env_atk;
    int32_t env_dec;
    int32_t env_sus;
    int32_t env_rel;
    DWORD age;
} SYNTH_VOICE;

typedef struct {
    BYTE  prog;
    BYTE  vol;      /* CC7  (default 100) */
    BYTE  pan;      /* CC10 (default 64)  */
    BYTE  expr;     /* CC11 (default 127) */
    BYTE  sustain;  /* CC64 */
    WORD  bend;     /* 0..16383, center 8192 */
} SYNTH_CHAN;

typedef struct {
    HANDLE          hDev;
    HANDLE          hMidi;
    HANDLE          hThread;
    DWORD           dwCallback;
    DWORD           dwInstance;
    DWORD           dwFlags;
    DWORD           lfsr;
    DWORD           age_seq;
    volatile BOOL   in_use;
    volatile BOOL   stop_thread;
    CRITICAL_SECTION_BUF cs;
    SYNTH_CHAN      ch[16];
    SYNTH_VOICE     voices[MIDI_MAX_VOICES];
} MIDI_INST;

static MIDI_INST g_midi;
static struct {
    ULONG   sid;
    int16_t pcm[SYNTH_CHUNK_FRAMES * 2u];
} g_midi_pkt;

static void midi_reset_controllers(MIDI_INST *m)
{
    for (DWORD c = 0u; c < 16u; ++c) {
        m->ch[c].prog = 0u;
        m->ch[c].vol  = 100u;
        m->ch[c].pan  = 64u;
        m->ch[c].expr = 127u;
        m->ch[c].sustain = 0u;
        m->ch[c].bend = 8192u;
    }
    for (DWORD v = 0u; v < MIDI_MAX_VOICES; ++v)
        m->voices[v].active = 0u;
}

static void midi_note_off_locked(MIDI_INST *m, BYTE ch, BYTE note)
{
    for (DWORD v = 0u; v < MIDI_MAX_VOICES; ++v) {
        SYNTH_VOICE *vp = &m->voices[v];
        if (vp->active && !vp->releasing && vp->ch == ch && vp->note == note) {
            if (m->ch[ch].sustain >= 64u && !vp->is_drum)
                vp->held_by_sustain = 1u;
            else
                vp->releasing = 1u;
        }
    }
}

static void midi_note_on_locked(MIDI_INST *m, BYTE ch, BYTE note, BYTE vel)
{
    if (vel == 0u) {
        midi_note_off_locked(m, ch, note);
        return;
    }

    /* Retrigger matching voice or steal quietest / oldest voice */
    DWORD best = 0u;
    for (DWORD v = 0u; v < MIDI_MAX_VOICES; ++v) {
        if (!m->voices[v].active) { best = v; goto found_slot; }
    }
    for (DWORD v = 0u; v < MIDI_MAX_VOICES; ++v) {
        if (m->voices[v].releasing && m->voices[v].env < m->voices[best].env)
            best = v;
    }
    if (!m->voices[best].releasing) {
        for (DWORD v = 1u; v < MIDI_MAX_VOICES; ++v) {
            if (m->voices[v].age < m->voices[best].age)
                best = v;
        }
    }

found_slot:;
    SYNTH_VOICE *vp = &m->voices[best];
    vp->active = 1u;
    vp->releasing = 0u;
    vp->held_by_sustain = 0u;
    vp->ch = ch;
    vp->note = note;
    vp->vel = vel;
    vp->prog = m->ch[ch].prog;
    vp->is_drum = (ch == 9u) ? 1u : 0u;
    vp->phase = 0u;
    vp->age = ++m->age_seq;

    if (vp->is_drum) {
        vp->env = 1 << 22;
        vp->env_atk = 1 << 22;
        vp->env_sus = 0;
        if (note == 35u || note == 36u) { /* Kick */
            vp->step = midi_note_step(50u, 8192);
            vp->pitch_drop = 2200;
            vp->env_dec = 850;
            vp->env_rel = 850;
        } else if (note == 38u || note == 40u || note == 39u) { /* Snare / Clap */
            vp->step = midi_note_step(57u, 8192);
            vp->pitch_drop = 400;
            vp->env_dec = 720;
            vp->env_rel = 720;
        } else if (note == 42u || note == 44u) { /* Closed Hi-Hat */
            vp->step = midi_note_step(84u, 8192);
            vp->pitch_drop = 0;
            vp->env_dec = 1900;
            vp->env_rel = 1900;
        } else if (note == 46u || note == 49u || note == 51u || note == 57u) { /* Open HH / Cymbal */
            vp->step = midi_note_step(80u, 8192);
            vp->pitch_drop = 0;
            vp->env_dec = 210;
            vp->env_rel = 260;
        } else { /* Toms / Percussion */
            vp->step = midi_note_step(note, 8192);
            vp->pitch_drop = 650;
            vp->env_dec = 520;
            vp->env_rel = 520;
        }
    } else {
        vp->step = midi_note_step(note, (int32_t)m->ch[ch].bend);
        vp->pitch_drop = 0;
        BYTE fam = vp->prog >> 3; /* 0..15 GM families */
        if (fam == 0u || fam == 1u || fam == 3u || fam == 4u) {
            /* Piano / Chromatic / Guitar / Bass: crisp attack + natural string decay */
            vp->env = 1 << 18;
            vp->env_atk = 1 << 17;
            vp->env_dec = 95;
            vp->env_sus = 1 << 19;
            vp->env_rel = 720;
        } else if (fam == 5u || fam == 6u || fam == 11u) {
            /* Strings / Ensemble / Pad: smooth bow attack + full sustain */
            vp->env = 0;
            vp->env_atk = 3600;
            vp->env_dec = 40;
            vp->env_sus = (1 << 22) - (1 << 19);
            vp->env_rel = 420;
        } else {
            /* Organ / Brass / Reed / Pipe / Synth Lead */
            vp->env = 1 << 16;
            vp->env_atk = 28000;
            vp->env_dec = 60;
            vp->env_sus = (1 << 22) - (1 << 18);
            vp->env_rel = 680;
        }
    }
}

static void midi_short_msg_locked(MIDI_INST *m, DWORD msg)
{
    BYTE st = (BYTE)(msg & 0xFFu);
    BYTE d1 = (BYTE)((msg >> 8) & 0x7Fu);
    BYTE d2 = (BYTE)((msg >> 16) & 0x7Fu);
    if (st < 0x80u || st >= 0xF0u)
        return;
    BYTE cmd = st & 0xF0u;
    BYTE ch  = st & 0x0Fu;

    if (cmd == 0x80u) {
        midi_note_off_locked(m, ch, d1);
    } else if (cmd == 0x90u) {
        midi_note_on_locked(m, ch, d1, d2);
    } else if (cmd == 0xB0u) {
        if (d1 == 7u) m->ch[ch].vol = d2;
        else if (d1 == 10u) m->ch[ch].pan = d2;
        else if (d1 == 11u) m->ch[ch].expr = d2;
        else if (d1 == 64u) {
            m->ch[ch].sustain = d2;
            if (d2 < 64u) {
                for (DWORD v = 0u; v < MIDI_MAX_VOICES; ++v) {
                    if (m->voices[v].active && m->voices[v].ch == ch && m->voices[v].held_by_sustain) {
                        m->voices[v].held_by_sustain = 0u;
                        m->voices[v].releasing = 1u;
                    }
                }
            }
        } else if (d1 == 120u) { /* All Sound Off */
            for (DWORD v = 0u; v < MIDI_MAX_VOICES; ++v)
                if (m->voices[v].ch == ch) m->voices[v].active = 0u;
        } else if (d1 == 121u) { /* Reset All Controllers */
            m->ch[ch].vol = 100u; m->ch[ch].pan = 64u; m->ch[ch].expr = 127u;
            m->ch[ch].sustain = 0u; m->ch[ch].bend = 8192u;
        } else if (d1 == 123u) { /* All Notes Off */
            for (DWORD v = 0u; v < MIDI_MAX_VOICES; ++v)
                if (m->voices[v].active && m->voices[v].ch == ch) m->voices[v].releasing = 1u;
        }
    } else if (cmd == 0xC0u) {
        m->ch[ch].prog = d1;
    } else if (cmd == 0xE0u) {
        WORD bend = (WORD)d1 | ((WORD)d2 << 7);
        m->ch[ch].bend = bend;
        for (DWORD v = 0u; v < MIDI_MAX_VOICES; ++v) {
            if (m->voices[v].active && !m->voices[v].is_drum && m->voices[v].ch == ch)
                m->voices[v].step = midi_note_step(m->voices[v].note, (int32_t)bend);
        }
    }
}

static void synth_render_chunk(MIDI_INST *m, int16_t *out_lr, DWORD frames, int32_t gl, int32_t gr)
{
    EnterCriticalSection(&m->cs);
    for (DWORD f = 0u; f < frames; ++f) {
        int32_t mix_l = 0;
        int32_t mix_r = 0;

        /* Advance LFSR white noise generator once per sample */
        m->lfsr = (m->lfsr >> 1) ^ (-(int32_t)(m->lfsr & 1u) & 0xD0000001u);
        int32_t noise = (int32_t)(int16_t)(m->lfsr & 0xFFFFu);

        for (DWORD v = 0u; v < MIDI_MAX_VOICES; ++v) {
            SYNTH_VOICE *vp = &m->voices[v];
            if (!vp->active)
                continue;

            /* Update envelope */
            if (vp->releasing) {
                vp->env -= vp->env_rel;
                if (vp->env <= 0) { vp->active = 0u; continue; }
            } else if (vp->env < (1 << 22) && vp->env_atk > 0 && vp->age != 0u) {
                vp->env += vp->env_atk;
                if (vp->env >= (1 << 22)) {
                    vp->env = 1 << 22;
                    vp->env_atk = 0; /* switch to decay->sustain */
                }
            } else {
                if (vp->env > vp->env_sus) {
                    vp->env -= vp->env_dec;
                    if (vp->env < vp->env_sus) vp->env = vp->env_sus;
                    if (vp->env <= 0 && vp->is_drum) { vp->active = 0u; continue; }
                }
            }

            DWORD idx = vp->phase >> 24;
            vp->phase += vp->step;
            if (vp->pitch_drop > 0 && vp->step > 300000u)
                vp->step -= (DWORD)vp->pitch_drop;

            int32_t wave = 0;
            if (vp->is_drum) {
                if (vp->note == 35u || vp->note == 36u) {
                    wave = fast_sin256(idx);
                } else if (vp->note == 38u || vp->note == 40u || vp->note == 39u) {
                    wave = (fast_sin256(idx) >> 1) + (noise >> 1);
                } else if (vp->note == 42u || vp->note == 44u || vp->note == 46u ||
                           vp->note == 49u || vp->note == 51u || vp->note == 57u) {
                    wave = (noise ^ fast_sin256(idx * 5u)) >> 1;
                } else {
                    wave = fast_sin256(idx) + (noise >> 3);
                }
            } else {
                BYTE fam = vp->prog >> 3;
                if (fam == 0u || fam == 1u) { /* Piano / Bell: fundamental + 2nd + 3rd harmonic */
                    wave = (fast_sin256(idx) >> 1) + (fast_sin256(idx << 1) >> 2) + (fast_sin256(idx * 3u) >> 3);
                } else if (fam == 2u) { /* Organ: 1x + 2x + 4x drawbars */
                    wave = (fast_sin256(idx) >> 1) + (fast_sin256(idx << 1) >> 2) + (fast_sin256(idx << 2) >> 2);
                } else if (fam == 3u || fam == 4u) { /* Guitar / Bass: warm plucked triangle+2nd */
                    int32_t tri = (idx < 128u) ? ((int32_t)(idx << 9) - 32768) : (32767 - (int32_t)((idx - 128u) << 9));
                    wave = (tri >> 1) + (fast_sin256(idx << 1) >> 2);
                } else if (fam == 5u || fam == 6u || fam == 7u) { /* Strings / Brass: rich saw-harmonic */
                    int32_t saw = ((int32_t)idx << 8) - 32768;
                    wave = (saw >> 2) + (fast_sin256(idx) >> 1);
                } else if (fam == 8u || fam == 9u) { /* Reed / Flute: odd harmonics / pure woodwind */
                    wave = (fast_sin256(idx) * 3 >> 2) + (fast_sin256(idx * 3u) >> 2);
                } else { /* Synth Lead / Pad / FX: square-saw hybrid */
                    int32_t sq = (idx < 128u) ? 18000 : -18000;
                    wave = (sq >> 1) + (fast_sin256(idx) >> 1);
                }
            }

            SYNTH_CHAN *chp = &m->ch[vp->ch];
            int32_t amp = ((vp->env >> 14) * (int32_t)vp->vel) >> 7; /* 0..256 */
            amp = (amp * (int32_t)chp->vol * (int32_t)chp->expr) >> 14; /* 0..256 */
            int32_t sample = (wave * amp) >> 10; /* headroom for polyphony */

            int32_t pan = (int32_t)chp->pan; /* 0=Left .. 64=Center .. 127=Right */
            mix_l += (sample * (128 - pan)) >> 6;
            mix_r += (sample * pan) >> 6;
        }

        mix_l = (mix_l * gl) >> 16;
        mix_r = (mix_r * gr) >> 16;
        if (mix_l > 32767) mix_l = 32767; else if (mix_l < -32768) mix_l = -32768;
        if (mix_r > 32767) mix_r = 32767; else if (mix_r < -32768) mix_r = -32768;
        out_lr[f * 2u]     = (int16_t)mix_l;
        out_lr[f * 2u + 1u] = (int16_t)mix_r;
    }
    LeaveCriticalSection(&m->cs);
}

static DWORD midi_worker_thread(PVOID param)
{
    MIDI_INST *m = (MIDI_INST *)param;
    DWORD start_tick = GetTickCount();
    DWORD bytes_sent = 0u;
    DWORD chunk_bytes = SYNTH_CHUNK_FRAMES * 4u; /* 3840 B = 20 ms */

    while (!m->stop_thread) {
        DWORD elapsed_ms = GetTickCount() - start_tick;
        DWORD played_est = elapsed_ms * 192u;
        /* Keep ~40 ms (7680 B) buffered ahead of real time for low latency & zero underruns */
        if (bytes_sent > played_est + 7680u) {
            Sleep(8u);
            continue;
        }

        CS5536_MIXER_STATE ms;
        mem_zero(&ms, sizeof(ms));
        DWORD ret = 0u;
        if (!DeviceIoControl(m->hDev, IOCTL_CS5536_GET_MIXER, 0, 0, &ms, sizeof(ms), &ret, 0))
            ms.midi_vol = 0xE600E600u;
        int32_t gl = (ms.midi_mute || ms.master_mute) ? 0 : (int32_t)(ms.midi_vol & 0xffffu);
        int32_t gr = (ms.midi_mute || ms.master_mute) ? 0 : (int32_t)((ms.midi_vol >> 16) & 0xffffu);

        g_midi_pkt.sid = 1u;
        synth_render_chunk(m, g_midi_pkt.pcm, SYNTH_CHUNK_FRAMES, gl, gr);
        DeviceIoControl(m->hDev, IOCTL_CS5536_WRITE_STREAM, &g_midi_pkt, 4u + chunk_bytes, 0, 0, &ret, 0);
        bytes_sent += chunk_bytes;
    }
    return 0u;
}

static void mod_notify(MIDI_INST *m, DWORD msg, DWORD p1, DWORD p2)
{
    if (m->dwCallback)
        DriverCallback(m->dwCallback, m->dwFlags >> 16, m->hMidi, msg, m->dwInstance, p1, p2);
}

DWORD modMessage(UINT uDeviceID, UINT uMsg, DWORD_PTR dwUser, DWORD_PTR dwParam1, DWORD_PTR dwParam2)
{
    if (uMsg == DRVM_INIT) return MMSYSERR_NOERROR;
    if (uMsg == MODM_GETNUMDEVS) return 1u;
    if (uDeviceID != 0u) return MMSYSERR_BADDEVICEID;

    switch (uMsg) {
    case MODM_GETDEVCAPS: {
        if (!dwParam1 || dwParam2 < 16u) return MMSYSERR_INVALPARAM;
        MIDIOUTCAPSW tmp;
        mem_zero(&tmp, sizeof(tmp));
        tmp.wMid = 1u;
        tmp.wPid = 9u;
        tmp.vDriverVersion = 0x0351u;
        wstr_set_ascii(tmp.szPname, 32u, "CS5536 AC97 Synth (ALC203)");
        tmp.wTechnology = 4u; /* MOD_FMSYNTH */
        tmp.wVoices = MIDI_MAX_VOICES;
        tmp.wNotes = MIDI_MAX_VOICES;
        tmp.wChannelMask = 0xFFFFu;
        tmp.dwSupport = 0x0003u; /* MIDICAPS_VOLUME | MIDICAPS_LRVOLUME */
        DWORD n = (dwParam2 < sizeof(tmp)) ? dwParam2 : (DWORD)sizeof(tmp);
        mem_copy((PVOID)(uintptr_t)dwParam1, &tmp, n);
        return MMSYSERR_NOERROR;
    }

    case MODM_OPEN: {
        if (!dwParam1 || !dwUser) return MMSYSERR_INVALPARAM;
        if (g_midi.in_use) return MMSYSERR_ALLOCATED;
        HANDLE h = open_ac_dev();
        if (h == INVALID_HANDLE_VALUE)
            return MMSYSERR_ERROR;

        DWORD fmt_in[3] = { 48000u, 2u, 16u };
        ULONG sid = 1u;
        DWORD ret = 0u;
        DeviceIoControl(h, IOCTL_CS5536_SET_FORMAT, fmt_in, sizeof(fmt_in), 0, 0, &ret, 0);
        DeviceIoControl(h, IOCTL_CS5536_PLAY_OPEN, &sid, 4u, 0, 0, &ret, 0);

        const BYTE *desc = (const BYTE *)(uintptr_t)dwParam1;
        mem_zero(&g_midi, sizeof(g_midi));
        InitializeCriticalSection(&g_midi.cs);
        g_midi.hDev = h;
        g_midi.hMidi = (HANDLE)(uintptr_t)*(const DWORD_PTR *)(desc + 0u);
        g_midi.dwCallback = *(const DWORD_PTR *)(desc + sizeof(DWORD_PTR));
        g_midi.dwInstance = *(const DWORD_PTR *)(desc + 2u * sizeof(DWORD_PTR));
        g_midi.dwFlags = (DWORD)dwParam2;
        g_midi.lfsr = 0xACE18089u;
        midi_reset_controllers(&g_midi);
        g_midi.in_use = TRUE;

        DWORD tid = 0u;
        g_midi.hThread = CreateThread(0, 16384u, (PVOID)midi_worker_thread, &g_midi, 0u, &tid);
        *(DWORD_PTR *)(uintptr_t)dwUser = (DWORD_PTR)&g_midi;
        mod_notify(&g_midi, MOM_OPEN, 0u, 0u);
        return MMSYSERR_NOERROR;
    }

    case MODM_CLOSE: {
        MIDI_INST *m = (MIDI_INST *)(uintptr_t)dwUser;
        if (!m || !m->in_use) return MMSYSERR_INVALHANDLE;
        m->stop_thread = TRUE;
        if (m->hThread) {
            WaitForSingleObject(m->hThread, 1000u);
            CloseHandle(m->hThread);
            m->hThread = 0;
        }
        ULONG sid = 1u;
        DWORD ret = 0u;
        DeviceIoControl(m->hDev, IOCTL_CS5536_PLAY_CLOSE, &sid, 4u, 0, 0, &ret, 0);
        CloseHandle(m->hDev);
        DeleteCriticalSection(&m->cs);
        m->in_use = FALSE;
        mod_notify(m, MOM_CLOSE, 0u, 0u);
        return MMSYSERR_NOERROR;
    }

    case MODM_PREPARE:
    case MODM_UNPREPARE:
        return MMSYSERR_NOTSUPPORTED;

    case MODM_CACHEPATCHES:
    case MODM_CACHEDRUMPATCHES:
        return MMSYSERR_NOERROR;

    case MODM_DATA: {
        MIDI_INST *m = (MIDI_INST *)(uintptr_t)dwUser;
        if (!m || !m->in_use) return MMSYSERR_INVALHANDLE;
        EnterCriticalSection(&m->cs);
        midi_short_msg_locked(m, dwParam1);
        LeaveCriticalSection(&m->cs);
        return MMSYSERR_NOERROR;
    }

    case MODM_LONGDATA: {
        MIDI_INST *m = (MIDI_INST *)(uintptr_t)dwUser;
        MIDIHDR *hdr = (MIDIHDR *)(uintptr_t)dwParam1;
        if (!m || !m->in_use) return MMSYSERR_INVALHANDLE;
        if (!hdr) return MMSYSERR_INVALPARAM;
        /* GM Reset SysEx (F0 7E 7F 09 01 F7) resets controllers */
        if (hdr->lpData && hdr->dwBufferLength >= 6u &&
            hdr->lpData[0] == 0xF0u && hdr->lpData[1] == 0x7Eu && hdr->lpData[3] == 0x09u) {
            EnterCriticalSection(&m->cs);
            midi_reset_controllers(m);
            LeaveCriticalSection(&m->cs);
        }
        hdr->dwFlags &= ~MHDR_INQUEUE;
        hdr->dwFlags |= MHDR_DONE;
        mod_notify(m, MOM_DONE, (DWORD_PTR)hdr, 0u);
        return MMSYSERR_NOERROR;
    }

    case MODM_RESET: {
        MIDI_INST *m = (MIDI_INST *)(uintptr_t)dwUser;
        if (!m || !m->in_use) return MMSYSERR_INVALHANDLE;
        EnterCriticalSection(&m->cs);
        for (DWORD v = 0u; v < MIDI_MAX_VOICES; ++v)
            m->voices[v].active = 0u;
        LeaveCriticalSection(&m->cs);
        return MMSYSERR_NOERROR;
    }

    case MODM_GETVOLUME: {
        if (!dwParam1) return MMSYSERR_INVALPARAM;
        CS5536_MIXER_STATE ms;
        query_kernel_mixer(&ms);
        *(DWORD *)(uintptr_t)dwParam1 = ms.midi_mute ? 0u : ms.midi_vol;
        return MMSYSERR_NOERROR;
    }

    case MODM_SETVOLUME: {
        CS5536_MIXER_STATE ms;
        query_kernel_mixer(&ms);
        ms.midi_vol = (DWORD)dwParam1;
        ms.midi_mute = (dwParam1 == 0u) ? 1u : 0u;
        commit_kernel_mixer(&ms);
        notify_mixer_clients(5u);
        return MMSYSERR_NOERROR;
    }

    default:
        return MMSYSERR_NOTSUPPORTED;
    }
}
