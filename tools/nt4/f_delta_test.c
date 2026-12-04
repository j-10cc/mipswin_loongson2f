/* Incremental Verification Guest Suite for NT4 Re-Review Follow-up Items (F01..F12):
 * Runs in ONE single Windows NT 4.0 MIPS boot to verify all runtime state-machine,
 * concurrency, DMA reclamation, card-swap, write-cache, audio, Wi-Fi EAPOL, and
 * installer recovery edge cases identified in the 2026-12-03 code re-review.
 */
#include <stdint.h>

typedef uint8_t  BYTE, UCHAR;
typedef uint16_t WORD, USHORT;
typedef uint32_t DWORD, UINT, ULONG, BOOL;
typedef int32_t  LONG;
typedef void    *HANDLE, *PVOID;

#define TRUE                  1u
#define FALSE                 0u
#define INVALID_HANDLE_VALUE  ((HANDLE)(intptr_t)-1)
#define HKEY_LOCAL_MACHINE    ((HANDLE)(uintptr_t)0x80000002u)
#define KEY_ALL_ACCESS        0x000F003Fu
#define REG_SZ                1u
#define REG_DWORD             4u
#define REG_MULTI_SZ          7u

#define GENERIC_READ          0x80000000u
#define GENERIC_WRITE         0x40000000u
#define FILE_SHARE_READ       1u
#define FILE_SHARE_WRITE      2u
#define CREATE_ALWAYS         2u
#define OPEN_EXISTING         3u
#define FILE_ATTRIBUTE_NORMAL 0x00000080u

#define MEM_COMMIT            0x00001000u
#define MEM_RESERVE           0x00002000u
#define MEM_RELEASE           0x00008000u
#define PAGE_READWRITE        0x00000004u

#define SC_MANAGER_ALL_ACCESS 0x000F003Fu
#define SERVICE_ALL_ACCESS    0x000F01FFu
#define SERVICE_KERNEL_DRIVER 0x00000001u
#define SERVICE_DEMAND_START  0x00000003u
#define SERVICE_ERROR_NORMAL  0x00000001u
#define SERVICE_CONTROL_STOP  0x00000001u
#define SERVICE_STOPPED       0x00000001u

#define CALLBACK_FUNCTION     0x00030000u
#define WOM_DONE              0x03BDu
#define WIM_DATA              0x03C0u
#define MMSYSERR_NOERROR      0u
#define WHDR_DONE             0x00000001u
#define TIME_BYTES            0x0004u

/* USB8089 IOCTLs */
#define IOCTL_USB8089_SET_MODE        0x80002408u
#define IOCTL_USB8089_RESCAN          0x8000240Cu
#define IOCTL_USB8089_EJECT_SLOT      0x80002410u
#define IOCTL_USB8089_RAW_READ        0x80002414u
#define IOCTL_USB8089_RAW_WRITE       0x80002418u
#define IOCTL_USB8089_GET_SLOTS       0x8000241Cu
#define IOCTL_USB8089_DIAG_CTRL       0x80002424u
#define IOCTL_USB8089_FLUSH_SLOT      0x8000242Cu
#define IOCTL_USB8089_VOL_LOCK        0x80002430u
#define IOCTL_USB8089_VOL_UNLOCK      0x80002434u
#define IOCTL_USB8089_MSC_INJECT      0x80002438u
#define IOCTL_USB8089_GET_COUNTERS    0x8000243Cu

/* YLPOWER & WIFI & AUDIO IOCTLs */
#define IOCTL_YLPWR_GET_INFO          0x80002108u
#define IOCTL_YLPWR_SET_BRIGHT        0x8000210Cu
#define IOCTL_YLPWR_EC_DIAG           0x8000211Cu

#define IOCTL_WIFI_GET_STATUS         0x80002500u
#define IOCTL_WIFI_CONNECT            0x80002508u
#define IOCTL_WIFI_RF_CTRL            0x80002510u
#define IOCTL_WIFI_GET_SEC_DIAG       0x80002518u

#define IOCTL_CS5536_PLAY_CTRL        0x80002048u

typedef struct {
    DWORD dwServiceType, dwCurrentState, dwControlsAccepted;
    DWORD dwWin32ExitCode, dwServiceSpecificExitCode, dwCheckPoint, dwWaitHint;
} SERVICE_STATUS_NT4;

typedef struct {
    DWORD cb;
    char *lpReserved, *lpDesktop, *lpTitle;
    DWORD dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags;
    WORD  wShowWindow, cbReserved2;
    BYTE *lpReserved2;
    HANDLE hStdInput, hStdOutput, hStdError;
} STARTUPINFOA_NT4;

typedef struct {
    HANDLE hProcess, hThread;
    DWORD  dwProcessId, dwThreadId;
} PROCESS_INFORMATION_NT4;

typedef struct {
    WORD  wFormatTag, nChannels;
    DWORD nSamplesPerSec, nAvgBytesPerSec;
    WORD  nBlockAlign, wBitsPerSample, cbSize;
} WAVEFORMATEX;

typedef struct {
    BYTE  *lpData;
    DWORD  dwBufferLength, dwBytesRecorded, dwUser, dwFlags, dwLoops;
    void  *lpNext;
    DWORD  reserved;
} WAVEHDR;

typedef struct {
    DWORD wType, u, pad;
} MMTIME;

typedef struct {
    ULONG slot_index, dev_present, media_present, write_protected, removable;
    ULONG total_sectors, part_start_lba, part_sectors, part_type, vid_pid;
    ULONG media_id;
    char  vendor_prod[28];
} USB8089_SLOT_INFO;

typedef struct {
    ULONG slot_index, use_raw_disk, start_lba, sector_count, media_id;
} USB8089_RAW_IO_HDR;

typedef struct {
    ULONG cmd, mode, param, count;
    ULONG msc_sync_count, iaa_reclaim_count, iaa_fallback_count, periodic_reclaim_count;
} USB8089_INJECT_IO;

typedef struct {
    ULONG msc_sync_count, iaa_reclaim_count, iaa_fallback_count, periodic_reclaim_count;
    ULONG dpc_barrier_count, set_mode_quiesce_count, dma_pinned_count, unit_attn_abort_count;
} USB8089_COUNTERS_OUT;

typedef struct {
    ULONG cmd, stall_us, ylpwr_tx_count, wifi_tx_count;
    ULONG reentrancy_violations, pair_mismatch_count, irql_reject_count;
    ULONG last_addr, last_val, sim_enable;
} YLPWR_EC_DIAG_IO;

typedef struct {
    ULONG   version, usb_present, is_sim, ec_present, rf_on, state;
    ULONG   sec_mode, group_cipher, cur_channel;
    LONG    rssi_dbm;
    ULONG   eapol_step, last_reason, saved_valid;
    UCHAR   mac[6], bssid[6];
    char    ssid[36];
    ULONG   tx_pkts, rx_pkts, tx_err, rx_err, rx_beacons, rx_decrypt_err;
} WIFI_STATUS_OUT;

typedef struct {
    char    ssid[36];
    UCHAR   bssid_hint[6];
    UCHAR   sec_mode;      /* 0=OPEN 1=WEP 2=WPA2_PSK 0xff=AUTO */
    UCHAR   wep_key_idx;
    ULONG   key_len;       /* 32 = WPA2 PMK */
    UCHAR   key[32];
} WIFI_CONNECT_REQ;        /* Must match rtl8187b.c exactly (84 bytes) */

typedef struct {
    ULONG   rx_ccmp_ok, rx_tkip_grp_ok, rx_replay_drop, rx_mic_err;
    ULONG   eapol_replay_drop, eapol_rekey_cnt, ptk_install_cnt, gtk_install_cnt;
    ULONG   tx_pn_lo, tx_pn_hi;
} WIFI_SEC_DIAG;

/* Win32 Imports */
extern HANDLE CreateFileA(const char *, DWORD, DWORD, PVOID, DWORD, DWORD, HANDLE);
extern BOOL   ReadFile(HANDLE, PVOID, DWORD, DWORD *, PVOID);
extern BOOL   WriteFile(HANDLE, const void *, DWORD, DWORD *, PVOID);
extern BOOL   FlushFileBuffers(HANDLE);
extern BOOL   CloseHandle(HANDLE);
extern BOOL   DeleteFileA(const char *);
extern DWORD  GetFileAttributesA(const char *);
extern DWORD  GetFileSize(HANDLE, DWORD *);
extern BOOL   DeviceIoControl(HANDLE, DWORD, PVOID, DWORD, PVOID, DWORD, DWORD *, PVOID);
extern PVOID  VirtualAlloc(PVOID, DWORD, DWORD, DWORD);
extern BOOL   VirtualFree(PVOID, DWORD, DWORD);
extern HANDLE LoadLibraryA(const char *);
extern PVOID  GetProcAddress(HANDLE, const char *);
extern BOOL   FreeLibrary(HANDLE);
extern HANDLE CreateThread(PVOID, DWORD, PVOID, PVOID, DWORD, DWORD *);
extern DWORD  WaitForSingleObject(HANDLE, DWORD);
extern BOOL   CreateProcessA(const char *, char *, PVOID, PVOID, BOOL, DWORD, PVOID, const char *,
                             STARTUPINFOA_NT4 *, PROCESS_INFORMATION_NT4 *);
extern BOOL   GetExitCodeProcess(HANDLE, DWORD *);
extern DWORD  GetLastError(void);
extern void   Sleep(DWORD);
extern char  *GetCommandLineA(void);
extern void   ExitProcess(UINT);

extern HANDLE OpenSCManagerA(const char *, const char *, DWORD);
extern HANDLE CreateServiceA(HANDLE, const char *, const char *, DWORD, DWORD, DWORD, DWORD,
                             const char *, const char *, DWORD *, const char *, const char *, const char *);
extern HANDLE OpenServiceA(HANDLE, const char *, DWORD);
extern BOOL   StartServiceA(HANDLE, DWORD, const char **);
extern BOOL   ControlService(HANDLE, DWORD, SERVICE_STATUS_NT4 *);
extern BOOL   QueryServiceStatus(HANDLE, SERVICE_STATUS_NT4 *);
extern BOOL   CloseServiceHandle(HANDLE);
extern LONG   RegCreateKeyExA(HANDLE, const char *, DWORD, char *, DWORD, DWORD, PVOID, HANDLE *, DWORD *);
extern LONG   RegOpenKeyExA(HANDLE, const char *, DWORD, DWORD, HANDLE *);
extern LONG   RegSetValueExA(HANDLE, const char *, DWORD, DWORD, const void *, DWORD);
extern LONG   RegQueryValueExA(HANDLE, const char *, DWORD *, DWORD *, BYTE *, DWORD *);
extern LONG   RegCloseKey(HANDLE);

extern UINT   waveOutOpen(HANDLE *, UINT, const WAVEFORMATEX *, DWORD, DWORD, DWORD);
extern UINT   waveOutClose(HANDLE);
extern UINT   waveOutPrepareHeader(HANDLE, WAVEHDR *, UINT);
extern UINT   waveOutUnprepareHeader(HANDLE, WAVEHDR *, UINT);
extern UINT   waveOutWrite(HANDLE, WAVEHDR *, UINT);
extern UINT   waveOutReset(HANDLE);
extern UINT   waveOutGetPosition(HANDLE, MMTIME *, UINT);
extern UINT   midiOutOpen(HANDLE *, UINT, DWORD, DWORD, DWORD);
extern UINT   midiOutClose(HANDLE);
extern UINT   midiOutShortMsg(HANDLE, DWORD);
extern UINT   waveInOpen(HANDLE *, UINT, const WAVEFORMATEX *, DWORD, DWORD, DWORD);
extern UINT   waveInClose(HANDLE);
extern UINT   waveInPrepareHeader(HANDLE, WAVEHDR *, UINT);
extern UINT   waveInUnprepareHeader(HANDLE, WAVEHDR *, UINT);
extern UINT   waveInAddBuffer(HANDLE, WAVEHDR *, UINT);
extern UINT   waveInStart(HANDLE);
extern UINT   waveInReset(HANDLE);

static char  g_out[4096];
static DWORD g_out_len;

static void mzero(void *p, DWORD n) { BYTE *d = (BYTE *)p; while (n--) *d++ = 0u; }
static void mcopy(void *d, const void *s, DWORD n)
{
    BYTE *dp = (BYTE *)d; const BYTE *sp = (const BYTE *)s;
    while (n--) *dp++ = *sp++;
}

static void out_str(const char *s)
{
    while (*s && g_out_len + 1u < sizeof(g_out))
        g_out[g_out_len++] = *s++;
}

static void out_u32(const char *k, DWORD v)
{
    char tmp[16];
    int n = 0;
    out_str(k); out_str("=");
    if (v == 0u) tmp[n++] = '0';
    else while (v > 0u) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    while (n > 0 && g_out_len + 1u < sizeof(g_out))
        g_out[g_out_len++] = tmp[--n];
    out_str("\r\n");
}

static void flush_out(void)
{
    HANDLE hf = CreateFileA("C:\\FDELTA.TXT", GENERIC_WRITE, FILE_SHARE_READ,
                            0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (hf != INVALID_HANDLE_VALUE) {
        DWORD wr = 0u;
        WriteFile(hf, g_out, g_out_len, &wr, 0);
        FlushFileBuffers(hf);
        CloseHandle(hf);
    }
}

static HANDLE open_dev(const char *p)
{
    return CreateFileA(p, GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0u, 0);
}

static BOOL usb_inject(HANDLE h, ULONG cmd, ULONG mode, ULONG param, ULONG count, USB8089_INJECT_IO *out)
{
    USB8089_INJECT_IO req;
    mzero(&req, sizeof(req));
    req.cmd = cmd; req.mode = mode; req.param = param; req.count = count;
    DWORD ret = 0u;
    BOOL ok = DeviceIoControl(h, IOCTL_USB8089_MSC_INJECT, &req, sizeof(req), &req, sizeof(req), &ret, 0);
    if (out) *out = req;
    return ok;
}

static BOOL run_cmd_sync(const char *cmdline, DWORD *exit_out)
{
    char buf[256];
    DWORD i = 0u;
    while (cmdline[i] && i < 254u) { buf[i] = cmdline[i]; i++; }
    buf[i] = 0;
    STARTUPINFOA_NT4 si;
    PROCESS_INFORMATION_NT4 pi;
    mzero(&si, sizeof(si));
    mzero(&pi, sizeof(pi));
    si.cb = sizeof(si);
    if (!CreateProcessA(0, buf, 0, 0, 0, 0u, 0, 0, &si, &pi))
        return 0u;
    WaitForSingleObject(pi.hProcess, 30000u);
    DWORD ec = 999u;
    GetExitCodeProcess(pi.hProcess, &ec);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (exit_out) *exit_out = ec;
    return 1u;
}

static BYTE              g_orig_sec[512];
static BYTE              g_check_sec[512];
static BYTE              g_io_buf[sizeof(USB8089_RAW_IO_HDR) + 512u];
static BYTE              g_f01_rbuf[1024];
static USB8089_SLOT_INFO g_slots[3];

/* ==================== 1. NT4-F02: Halt-Timeout DMA Pin + Thread Ref Failure + DPC Barrier ==================== */
static __attribute__((noinline)) DWORD test_f02(void)
{
    DWORD errs = 0u;
    HANDLE scm = OpenSCManagerA(0, 0, SC_MANAGER_ALL_ACCESS);
    if (!scm) return 100u;

    HANDLE svc = OpenServiceA(scm, "usb8089", SERVICE_ALL_ACCESS);
    if (!svc) {
        svc = CreateServiceA(scm, "usb8089", "Yeeloong 8089B USB Stack",
                             SERVICE_ALL_ACCESS, SERVICE_KERNEL_DRIVER, SERVICE_DEMAND_START,
                             SERVICE_ERROR_NORMAL, "System32\\drivers\\USB8089.SYS",
                             0, 0, 0, 0, 0);
    }
    if (!svc) { CloseServiceHandle(scm); return 101u; }

    /* Start #1 -> arm halt-timeout (mode=7 on HC 0) + next-boot thread-ref fail (cmd=5, 0xF0200001) -> STOP */
    if (!StartServiceA(svc, 0u, 0) && GetLastError() != 1056u) errs += 1u;
    Sleep(900u);
    HANDLE h = open_dev("\\\\.\\USB8089");
    if (h == INVALID_HANDLE_VALUE) {
        errs += 2u;
    } else {
        usb_inject(h, 5u, 0xF0200001u, 0u, 0u, 0);
        usb_inject(h, 1u, 7u, 0u, 1u, 0);
        CloseHandle(h);
    }

    SERVICE_STATUS_NT4 ss;
    mzero(&ss, sizeof(ss));
    if (!ControlService(svc, SERVICE_CONTROL_STOP, &ss)) {
        errs += 10u;
    } else {
        for (DWORD w = 0u; w < 40u; ++w) {
            if (QueryServiceStatus(svc, &ss) && ss.dwCurrentState == SERVICE_STOPPED)
                break;
            Sleep(50u);
        }
        if (ss.dwCurrentState != SERVICE_STOPPED) errs += 11u;
    }

    /* Start #2: simulated ObReferenceObjectByHandle failure MUST abort DriverEntry cleanly! */
    if (StartServiceA(svc, 0u, 0)) {
        errs += 20u; /* Should have failed! */
        ControlService(svc, SERVICE_CONTROL_STOP, &ss);
        Sleep(400u);
    }

    /* Start #3: normal start succeeds & leaves USB8089 operational for remaining tests */
    if (!StartServiceA(svc, 0u, 0)) {
        errs += 30u;
    } else {
        Sleep(1100u);
        h = open_dev("\\\\.\\USB8089");
        if (h == INVALID_HANDLE_VALUE) {
            errs += 31u;
        } else {
            USB8089_INJECT_IO f02_res;
            mzero(&f02_res, sizeof(f02_res));
            if (!usb_inject(h, 5u, 0u, 0u, 0u, &f02_res)) {
                errs += 32u;
            } else {
                ULONG pinned_det = f02_res.param & 0xffffu;
                ULONG ref_abort  = (f02_res.param >> 16) & 1u;
                out_u32("F02_PINNED_DET", pinned_det);
                out_u32("F02_THREAD_REF_ABORT", ref_abort);
                if (pinned_det < 1u || ref_abort != 1u) errs += 33u;
            }
            /* Wait up to 4.5s for U: (slot 1) & V: (slot 2) enumeration before test_f01..f06 */
            DWORD ret = 0u;
            for (DWORD w = 0u; w < 15u; ++w) {
                mzero(g_slots, sizeof(g_slots));
                DeviceIoControl(h, IOCTL_USB8089_GET_SLOTS, 0, 0u, g_slots, sizeof(g_slots), &ret, 0);
                if (g_slots[1].media_present && g_slots[2].media_present)
                    break;
                Sleep(300u);
            }
            out_u32("F02_SLOT_MASK", (g_slots[1].media_present ? 2u : 0u) | (g_slots[2].media_present ? 4u : 0u) |
                                     (g_slots[1].dev_present ? 0x20u : 0u) | (g_slots[2].dev_present ? 0x40u : 0u));
            CloseHandle(h);
        }
    }

    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return errs;
}

/* ==================== 2. NT4-F04: Output Zero-Initialization on Short Input ==================== */
static __attribute__((noinline)) DWORD test_f04(HANDLE husb)
{
    DWORD errs = 0u;
    BYTE raw[sizeof(USB8089_INJECT_IO)];
    for (DWORD i = 0u; i < sizeof(raw); ++i) raw[i] = 0xAAu;
    *(ULONG *)raw = 0u; /* cmd=0, only 4 bytes input! */
    DWORD ret = 0u;
    if (!DeviceIoControl(husb, IOCTL_USB8089_MSC_INJECT, raw, 4u, raw, sizeof(raw), &ret, 0) ||
        ret != sizeof(raw)) {
        return 10u;
    }
    const USB8089_INJECT_IO *io = (const USB8089_INJECT_IO *)raw;
    if (io->cmd != 0u || io->mode != 0u || io->param != 0u || io->count != 0u)
        errs += 1u;

    BYTE cbuf[sizeof(USB8089_COUNTERS_OUT)];
    for (DWORD i = 0u; i < sizeof(cbuf); ++i) cbuf[i] = 0xCCu;
    if (!DeviceIoControl(husb, IOCTL_USB8089_GET_COUNTERS, 0, 0u, cbuf, sizeof(cbuf), &ret, 0) ||
        ret != sizeof(cbuf))
        errs += 2u;
    return errs;
}

/* ==================== 3. NT4-F01: 2-Gen EHCI IAA, Frozen OHCI Frame, Concurrent Mode Switch ==================== */
static ULONG slot_mask(HANDLE husb)
{
    DWORD ret = 0u;
    mzero(g_slots, sizeof(g_slots));
    DeviceIoControl(husb, IOCTL_USB8089_GET_SLOTS, 0, 0u, g_slots, sizeof(g_slots), &ret, 0);
    return (g_slots[0].media_present ? 1u : 0u) | (g_slots[1].media_present ? 2u : 0u) |
           (g_slots[2].media_present ? 4u : 0u) | (g_slots[1].dev_present ? 0x20u : 0u) |
           (g_slots[2].dev_present ? 0x40u : 0u);
}
static volatile ULONG g_f01_stop_reader = 0u;

static DWORD f01_sync_reader_thread(PVOID ctx)
{
    (void)ctx;
    HANDLE h = open_dev("\\\\.\\USB8089");
    if (h == INVALID_HANDLE_VALUE) return 1u;
    while (!g_f01_stop_reader) {
        mzero(g_f01_rbuf, sizeof(g_f01_rbuf));
        USB8089_RAW_IO_HDR *hdr = (USB8089_RAW_IO_HDR *)g_f01_rbuf;
        hdr->slot_index = 2u;
        hdr->sector_count = 1u;
        DWORD ret = 0u;
        DeviceIoControl(h, IOCTL_USB8089_RAW_READ, g_f01_rbuf, sizeof(USB8089_RAW_IO_HDR), g_f01_rbuf, 512u, &ret, 0);
        Sleep(4u);
    }
    CloseHandle(h);
    return 0u;
}

static __attribute__((noinline)) DWORD test_f01(HANDLE husb)
{
    DWORD errs = 0u;
    USB8089_INJECT_IO out;

    /* A. Interleaved EHCI unlinks across 2 Doorbell generations (HC 0 = EHCI) */
    mzero(&out, sizeof(out));
    if (!usb_inject(husb, 4u, 1u, 0u, 0u, &out)) errs += 1u;
    if ((out.param & 0xffu) != 0x22u || !(out.param & 0x100u)) errs += 2u;

    /* Deliver 1st IAA: slot 10 MUST become FREE (0), slot 11 MUST stay RECLAIMING (2) & re-arm IAA! */
    if (!usb_inject(husb, 4u, 2u, 0u, 0u, &out)) errs += 3u;
    out_u32("F01_AFTER_IAA1", out.param);
    if ((out.param & 0x0fu) != 0u || ((out.param >> 4) & 0x0fu) != 2u || !(out.param & 0x100u))
        errs += 4u;

    /* Release suppression & wait 20 ms for 2nd IAA: slot 11 MUST now become FREE (0) */
    usb_inject(husb, 4u, 3u, 0u, 0u, &out);
    Sleep(20u);
    usb_inject(husb, 4u, 3u, 0u, 0u, &out);
    out_u32("F01_AFTER_IAA2", out.param);
    if ((out.param & 0xffu) != 0x00u) errs += 5u;

    /* B. OHCI frozen frame counter (HC 1 = OHCI): must NOT free after 2 reaper ticks (22 ms)! */
    if (!usb_inject(husb, 4u, 4u, 1u, 5u /* freeze_fn */, &out)) errs += 10u;
    Sleep(22u);
    usb_inject(husb, 4u, 5u, 1u, 1u /* query only */, &out);
    out_u32("F01_OHCI_AT_22MS", out.param & 0xfu);
    if ((out.param & 0x0fu) != 2u) errs += 11u;
    Sleep(35u);
    usb_inject(husb, 4u, 5u, 1u, 1u, &out);
    out_u32("F01_OHCI_AFTER_PLE_STOP", out.param & 0xfu);
    if ((out.param & 0x0fu) != 0u) errs += 12u;

    /* OHCI with BOTH frame counter AND PLE stuck (mode=6): must remain pinned in RECLAIMING (2)! */
    usb_inject(husb, 4u, 4u, 1u, 6u, &out);
    Sleep(55u);
    usb_inject(husb, 4u, 5u, 1u, 1u, &out);
    out_u32("F01_OHCI_STUCK_PINNED", out.param & 0xfu);
    if ((out.param & 0x0fu) != 2u) errs += 13u;
    usb_inject(husb, 4u, 5u, 1u, 0u /* cleanup */, &out);
    out_u32("F01_PRE_C_SLOT_MASK", slot_mask(husb));
    flush_out();

    /* C. Concurrent synchronous RAW_READ + live SET_MODE(1 -> 0) serialized by xfer_lock */
    g_f01_stop_reader = 0u;
    DWORD tid = 0u;
    HANDLE rth = CreateThread(0, 0u, (PVOID)f01_sync_reader_thread, 0, 0u, &tid);
    out_u32("F01_C_TID", tid);
    flush_out();
    Sleep(15u);
    ULONG m1 = 1u, m0 = 0u;
    DWORD ret = 0u;
    if (!DeviceIoControl(husb, IOCTL_USB8089_SET_MODE, &m1, 4u, 0, 0u, &ret, 0)) errs += 20u;
    out_u32("F01_C_M1_DONE", 1u);
    flush_out();
    if (!DeviceIoControl(husb, IOCTL_USB8089_SET_MODE, &m0, 4u, 0, 0u, &ret, 0)) errs += 21u;
    out_u32("F01_C_M0_DONE", 1u);
    flush_out();
    g_f01_stop_reader = 1u;
    if (rth) {
        WaitForSingleObject(rth, 5000u);
        CloseHandle(rth);
    }
    out_u32("F01_C_JOIN_DONE", 1u);
    flush_out();
    USB8089_COUNTERS_OUT cnts;
    mzero(&cnts, sizeof(cnts));
    DeviceIoControl(husb, IOCTL_USB8089_GET_COUNTERS, 0, 0u, &cnts, sizeof(cnts), &ret, 0);
    out_u32("F01_QUIESCE_CNT", cnts.set_mode_quiesce_count);
    out_u32("F01_PINNED_CNT", cnts.dma_pinned_count);
    {
        USB8089_INJECT_IO ql;
        mzero(&ql, sizeof(ql));
        usb_inject(husb, 6u, 0u, 0u, 0u, &ql);
        out_u32("F01_QFAIL_LOG_CNT", ql.mode);
        out_u32("F01_QFAIL_HC_CTRL", ql.param);
        out_u32("F01_QFAIL_STS", ql.count);
    }
    if (cnts.set_mode_quiesce_count < 4u || cnts.dma_pinned_count != 0u) errs += 22u;

    /* Wait for asynchronous PollThread re-enumeration of U:, V:, and YL8187SIM after SET_MODE(0) */
    for (DWORD w = 0u; w < 15u; ++w) {
        mzero(g_slots, sizeof(g_slots));
        DeviceIoControl(husb, IOCTL_USB8089_GET_SLOTS, 0, 0u, g_slots, sizeof(g_slots), &ret, 0);
        if (g_slots[1].media_present && g_slots[2].media_present)
            break;
        Sleep(300u);
    }
    out_u32("F01_POST_SLOT_MASK", slot_mask(husb));
    if ((slot_mask(husb) & 6u) != 6u) {
        DeviceIoControl(husb, IOCTL_USB8089_RESCAN, 0, 0u, 0, 0u, &ret, 0);
        for (DWORD w = 0u; w < 20u && (slot_mask(husb) & 6u) != 6u; ++w)
            Sleep(300u);
        out_u32("F01_POST2_SLOT_MASK", slot_mask(husb));
    }
    return errs;
}

/* ==================== 4. NT4-F05: Card Reader Swap UNIT ATTENTION Without USB Unplug ==================== */
static __attribute__((noinline)) DWORD test_f05(HANDLE husb)
{
    DWORD errs = 0u;
    DWORD ret = 0u;
    DeviceIoControl(husb, IOCTL_USB8089_RESCAN, 0, 0u, 0, 0u, &ret, 0);
    if (!(slot_mask(husb) & 4u))
        return 900u; /* V: media absent: skip instead of stalling on BOT timeouts */

    mzero(g_orig_sec, sizeof(g_orig_sec));
    mzero(g_io_buf, sizeof(g_io_buf));
    USB8089_RAW_IO_HDR *hdr = (USB8089_RAW_IO_HDR *)g_io_buf;
    hdr->slot_index = 2u;
    hdr->start_lba  = 200u;
    hdr->sector_count = 1u;
    if (!DeviceIoControl(husb, IOCTL_USB8089_RAW_READ, g_io_buf, sizeof(*hdr), g_orig_sec, 512u, &ret, 0))
        return 10u;

    ULONG lock_in[2] = { 2u, 5000u };
    ULONG old_mid = 0u;
    if (!DeviceIoControl(husb, IOCTL_USB8089_VOL_LOCK, lock_in, sizeof(lock_in), &old_mid, 4u, &ret, 0) ||
        old_mid == 0u)
        return 11u;

    /* Arm 1-shot SK=06 UNIT ATTENTION on WRITE(10): if driver retried, 2nd attempt would overwrite sec 200! */
    usb_inject(husb, 1u, 25u, 0u, 1u, 0);
    mzero(g_io_buf, sizeof(g_io_buf));
    hdr->slot_index   = 2u;
    hdr->start_lba    = 200u;
    hdr->sector_count = 1u;
    hdr->media_id     = old_mid;
    for (DWORD i = 0u; i < 512u; ++i)
        g_io_buf[sizeof(*hdr) + i] = 0xDEu;

    if (DeviceIoControl(husb, IOCTL_USB8089_RAW_WRITE, g_io_buf, sizeof(g_io_buf), 0, 0u, &ret, 0))
        errs += 1u;
    if (GetLastError() != 34u /* ERROR_WRONG_DISK */)
        errs += 2u;

    /* Follow-up rollback attempt with old_mid MUST also be rejected at RAW_WRITE gate! */
    if (DeviceIoControl(husb, IOCTL_USB8089_RAW_WRITE, g_io_buf, sizeof(g_io_buf), 0, 0u, &ret, 0))
        errs += 3u;
    if (GetLastError() != 34u)
        errs += 4u;

    ULONG sl = 2u;
    DeviceIoControl(husb, IOCTL_USB8089_VOL_UNLOCK, &sl, 4u, 0, 0u, &ret, 0);
    usb_inject(husb, 2u, 0u, 0u, 0u, 0);
    DeviceIoControl(husb, IOCTL_USB8089_RESCAN, 0, 0u, 0, 0u, &ret, 0);

    /* Verify sector 200 has ZERO bytes overwritten */
    mzero(g_check_sec, sizeof(g_check_sec));
    mzero(g_io_buf, sizeof(g_io_buf));
    hdr->slot_index = 2u;
    hdr->start_lba  = 200u;
    hdr->sector_count = 1u;
    if (!DeviceIoControl(husb, IOCTL_USB8089_RAW_READ, g_io_buf, sizeof(*hdr), g_check_sec, 512u, &ret, 0)) {
        errs += 5u;
    } else {
        for (DWORD i = 0u; i < 512u; ++i) {
            if (g_check_sec[i] != g_orig_sec[i]) { errs += 6u; break; }
        }
    }

    USB8089_COUNTERS_OUT cnts;
    mzero(&cnts, sizeof(cnts));
    DeviceIoControl(husb, IOCTL_USB8089_GET_COUNTERS, 0, 0u, &cnts, sizeof(cnts), &ret, 0);
    out_u32("F05_UNIT_ATTN_ABORTS", cnts.unit_attn_abort_count);
    if (cnts.unit_attn_abort_count < 1u) errs += 7u;
    return errs;
}

/* ==================== 5. NT4-F06: SYNCHRONIZE CACHE Rejected vs WCE=0 / WCE=1 / WCE=UNKNOWN ==================== */
static __attribute__((noinline)) DWORD run_f06_subcase(HANDLE husb, ULONG wce_param, BOOL expect_ok)
{
    DWORD errs = 0u, ret = 0u;
    ULONG sl = 2u;
    /* Force fresh media probe with injected MODE SENSE(6) Page 0x08 (0=unknown, 1=WCE=0, 2=WCE=1) */
    DeviceIoControl(husb, IOCTL_USB8089_EJECT_SLOT, &sl, 4u, 0, 0u, &ret, 0);
    usb_inject(husb, 1u, 26u, wce_param, 4u, 0);
    DeviceIoControl(husb, IOCTL_USB8089_RESCAN, 0, 0u, 0, 0u, &ret, 0);
    usb_inject(husb, 2u, 0u, 0u, 0u, 0);

    /* Read & write back sector 201 to set s->dirty_writes = 1 */
    mzero(g_io_buf, sizeof(g_io_buf));
    USB8089_RAW_IO_HDR *hdr = (USB8089_RAW_IO_HDR *)g_io_buf;
    hdr->slot_index = 2u; hdr->start_lba = 201u; hdr->sector_count = 1u;
    if (!DeviceIoControl(husb, IOCTL_USB8089_RAW_READ, g_io_buf, sizeof(*hdr), g_orig_sec, 512u, &ret, 0))
        return 10u;

    ULONG lock_in[2] = { 2u, 5000u };
    ULONG mid = 0u;
    if (!DeviceIoControl(husb, IOCTL_USB8089_VOL_LOCK, lock_in, sizeof(lock_in), &mid, 4u, &ret, 0))
        return 11u;
    hdr->media_id = mid;
    mcopy(g_io_buf + sizeof(*hdr), g_orig_sec, 512u);
    if (!DeviceIoControl(husb, IOCTL_USB8089_RAW_WRITE, g_io_buf, sizeof(g_io_buf), 0, 0u, &ret, 0))
        errs += 1u;
    DeviceIoControl(husb, IOCTL_USB8089_VOL_UNLOCK, &sl, 4u, 0, 0u, &ret, 0);

    /* Reject SYNCHRONIZE CACHE(10) with SK=05/ASC=20 and attempt EJECT_SLOT */
    usb_inject(husb, 1u, 20u, 0u, 1u, 0);
    BOOL ej_ok = DeviceIoControl(husb, IOCTL_USB8089_EJECT_SLOT, &sl, 4u, 0, 0u, &ret, 0);
    usb_inject(husb, 2u, 0u, 0u, 0u, 0);

    mzero(g_slots, sizeof(g_slots));
    DeviceIoControl(husb, IOCTL_USB8089_GET_SLOTS, 0, 0u, g_slots, sizeof(g_slots), &ret, 0);

    if (expect_ok) {
        if (!ej_ok || g_slots[2].media_present != 0u) errs += 2u;
    } else {
        /* Must REFUSE safe eject and keep volume mounted when WCE=1 or WCE=UNKNOWN! */
        if (ej_ok || g_slots[2].media_present != 1u) errs += 3u;
    }
    DeviceIoControl(husb, IOCTL_USB8089_RESCAN, 0, 0u, 0, 0u, &ret, 0);
    return errs;
}

static __attribute__((noinline)) DWORD test_f06(HANDLE husb)
{
    if (!(slot_mask(husb) & 4u))
        return 900u;
    DWORD e0 = run_f06_subcase(husb, 1u /* WCE=0 */, TRUE);
    DWORD e1 = run_f06_subcase(husb, 2u /* WCE=1 */, FALSE);
    DWORD eu = run_f06_subcase(husb, 0u /* WCE=UNKNOWN */, FALSE);
    out_u32("F06_WCE0_OK", (e0 == 0u) ? 1u : 0u);
    out_u32("F06_WCE1_BLOCKED", (e1 == 0u) ? 1u : 0u);
    out_u32("F06_WCEUNK_BLOCKED", (eu == 0u) ? 1u : 0u);
    return e0 + e1 + eu;
}

/* ==================== 6. NT4-F03 & NT4-F11: EC Non-Overlap & WPA2 EAPOL TX Failure ==================== */
static void setup_ndis_wifi_registry(void)
{
    HANDLE hk = 0;
    DWORD disp = 0u;
    if (RegCreateKeyExA(HKEY_LOCAL_MACHINE,
                        "SYSTEM\\CurrentControlSet\\Services\\Rtl8187b\\Linkage",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        static const char exp_msz[] = "\\Device\\Rtl8187b1\0";
        static const char rte_msz[] = "\"Rtl8187b1\"\0";
        RegSetValueExA(hk, "Export", 0u, REG_MULTI_SZ, exp_msz, sizeof(exp_msz));
        RegSetValueExA(hk, "Bind",   0u, REG_MULTI_SZ, exp_msz, sizeof(exp_msz));
        RegSetValueExA(hk, "Route",  0u, REG_MULTI_SZ, rte_msz, sizeof(rte_msz));
        RegCloseKey(hk);
    }
    if (RegCreateKeyExA(HKEY_LOCAL_MACHINE,
                        "SYSTEM\\CurrentControlSet\\Services\\Rtl8187b1\\Parameters",
                        0u, 0, 0u, KEY_ALL_ACCESS, 0, &hk, &disp) == 0) {
        DWORD mtype = 1u, btype = 5u, bnum = 0u, atype = 2u;
        RegSetValueExA(hk, "MediaType",   0u, REG_DWORD, &mtype, 4u);
        RegSetValueExA(hk, "BusType",     0u, REG_DWORD, &btype, 4u);
        RegSetValueExA(hk, "BusNumber",   0u, REG_DWORD, &bnum,  4u);
        RegSetValueExA(hk, "AdapterType", 0u, REG_DWORD, &atype, 4u);
        RegCloseKey(hk);
    }
}

static volatile ULONG g_f03_errs = 0u;
static DWORD f03_wifi_worker(PVOID ctx)
{
    (void)ctx;
    HANDLE hw = open_dev("\\\\.\\RTL8187B");
    if (hw == INVALID_HANDLE_VALUE) { g_f03_errs += 10u; return 1u; }
    for (DWORD i = 0u; i < 80u; ++i) {
        ULONG on = 1u;
        DWORD ret = 0u;
        if (!DeviceIoControl(hw, IOCTL_WIFI_RF_CTRL, &on, 4u, 0, 0u, &ret, 0))
            g_f03_errs++;
    }
    CloseHandle(hw);
    return 0u;
}

static __attribute__((noinline)) DWORD test_f03_and_f11(void)
{
    DWORD errs = 0u;
    setup_ndis_wifi_registry();
    HANDLE scm = OpenSCManagerA(0, 0, SC_MANAGER_ALL_ACCESS);
    if (!scm) return 100u;

    HANDLE spwr = OpenServiceA(scm, "ylpower", SERVICE_ALL_ACCESS);
    if (!spwr)
        spwr = CreateServiceA(scm, "ylpower", "Yeeloong Power", SERVICE_ALL_ACCESS,
                              SERVICE_KERNEL_DRIVER, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
                              "System32\\drivers\\YLPOWER.SYS", 0, 0, 0, 0, 0);
    if (spwr) StartServiceA(spwr, 0u, 0);

    HANDLE swifi = OpenServiceA(scm, "Rtl8187b", SERVICE_ALL_ACCESS);
    if (!swifi)
        swifi = CreateServiceA(scm, "Rtl8187b", "RTL8187B WLAN", SERVICE_ALL_ACCESS,
                               SERVICE_KERNEL_DRIVER, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
                               "System32\\drivers\\RTL8187B.SYS", "NDIS", 0, 0, 0, 0);
    if (swifi) StartServiceA(swifi, 0u, 0);
    Sleep(500u);

    HANDLE hp = open_dev("\\\\.\\YLPOWER0");
    HANDLE hw = open_dev("\\\\.\\RTL8187B");
    if (hp == INVALID_HANDLE_VALUE || hw == INVALID_HANDLE_VALUE) {
        if (hp != INVALID_HANDLE_VALUE) CloseHandle(hp);
        if (hw != INVALID_HANDLE_VALUE) CloseHandle(hw);
        if (swifi) CloseServiceHandle(swifi);
        if (spwr) CloseServiceHandle(spwr);
        CloseServiceHandle(scm);
        return 101u;
    }

    /* F03: Enable EC sim (zeroes sim_regs[0x400] under spinlock!) + concurrent transactions */
    YLPWR_EC_DIAG_IO ed;
    mzero(&ed, sizeof(ed));
    ed.cmd = 1u; ed.stall_us = 15u;
    DWORD ret = 0u;
    DeviceIoControl(hp, IOCTL_YLPWR_EC_DIAG, &ed, 8u, &ed, sizeof(ed), &ret, 0);

    DWORD tid = 0u;
    HANDLE th = CreateThread(0, 0u, (PVOID)f03_wifi_worker, 0, 0u, &tid);
    for (DWORD i = 0u; i < 120u; ++i) {
        ULONG br = 2u + (i % 7u);
        DeviceIoControl(hp, IOCTL_YLPWR_SET_BRIGHT, &br, 4u, 0, 0u, &ret, 0);
        ULONG info[16];
        DeviceIoControl(hp, IOCTL_YLPWR_GET_INFO, 0, 0u, info, sizeof(info), &ret, 0);
    }
    if (th) { WaitForSingleObject(th, 5000u); CloseHandle(th); }

    mzero(&ed, sizeof(ed));
    DeviceIoControl(hp, IOCTL_YLPWR_EC_DIAG, &ed, 4u, &ed, sizeof(ed), &ret, 0);
    out_u32("F03_REENT_ERRS", ed.reentrancy_violations);
    out_u32("F03_PAIR_ERRS", ed.pair_mismatch_count);
    if (g_f03_errs || ed.reentrancy_violations || ed.pair_mismatch_count)
        errs += 10u;

    /* F11: Arm 1-shot EAPOL Msg 4/4 TX failure (cmd=3, count=1) BEFORE connecting */
    ULONG arm_tx[2] = { 3u, 1u };
    DeviceIoControl(hp, IOCTL_YLPWR_EC_DIAG, arm_tx, 8u, &ed, sizeof(ed), &ret, 0);

    static const UCHAR pmk[32] = {
        0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88, 0x99,0xaa,0xbb,0xcc,0xdd,0xee,0xff,0x01,
        0x12,0x23,0x34,0x45,0x56,0x67,0x78,0x89, 0x9a,0xab,0xbc,0xcd,0xde,0xef,0xf0,0x02
    };
    WIFI_CONNECT_REQ creq;
    mzero(&creq, sizeof(creq));
    const char *ssid = "YL8089_F11";
    for (DWORD i = 0u; ssid[i]; ++i) creq.ssid[i] = ssid[i];
    creq.sec_mode = 2u; /* WPA2-PSK */
    creq.key_len  = 32u;
    mcopy(creq.key, pmk, 32u);
    DeviceIoControl(hw, IOCTL_WIFI_CONNECT, &creq, sizeof(creq), 0, 0u, &ret, 0);

    /* Wait until 1st Msg 4/4 TX failure occurs; verify driver did NOT enter CONNECTED (5)! */
    ULONG saw_mid_fail_not_conn = 0u;
    WIFI_STATUS_OUT ws_last;
    WIFI_SEC_DIAG sd_last;
    mzero(&ws_last, sizeof(ws_last));
    mzero(&sd_last, sizeof(sd_last));
    for (DWORD w = 0u; w < 400u; ++w) {
        WIFI_SEC_DIAG sd;
        WIFI_STATUS_OUT ws;
        mzero(&sd, sizeof(sd));
        mzero(&ws, sizeof(ws));
        DeviceIoControl(hw, IOCTL_WIFI_GET_SEC_DIAG, 0, 0u, &sd, sizeof(sd), &ret, 0);
        DeviceIoControl(hw, IOCTL_WIFI_GET_STATUS, 0, 0u, &ws, sizeof(ws), &ret, 0);
        ws_last = ws;
        sd_last = sd;
        ULONG tx_fails = sd.tx_pn_hi >> 16;
        if (tx_fails >= 1u) {
            if (ws.state != 5u && sd.ptk_install_cnt == 0u)
                saw_mid_fail_not_conn = 1u;
            break;
        }
        Sleep(25u);
    }
    out_u32("F11_HOLD_BEFORE_RETRY_OK", saw_mid_fail_not_conn);
    if (!saw_mid_fail_not_conn) {
        errs += 20u;
        out_u32("F11_DBG_STATE", ws_last.state);
        out_u32("F11_DBG_REASON", ws_last.last_reason);
        out_u32("F11_DBG_USB", ws_last.usb_present | (ws_last.is_sim << 4) | (ws_last.rf_on << 8));
        out_u32("F11_DBG_BEACONS", ws_last.rx_beacons);
        out_u32("F11_DBG_TX_RX", (ws_last.tx_pkts << 16) | (ws_last.rx_pkts & 0xffffu));
        out_u32("F11_DBG_EAPOL_STEP", ws_last.eapol_step);
    }

    /* Wait for F11VirtualAp's SAME-RC Msg 3/4 retransmission (~450 ms) -> CONNECTED! */
    ULONG conn_ok = 0u;
    for (DWORD w = 0u; w < 100u; ++w) {
        WIFI_STATUS_OUT ws;
        WIFI_SEC_DIAG sd;
        mzero(&ws, sizeof(ws));
        mzero(&sd, sizeof(sd));
        DeviceIoControl(hw, IOCTL_WIFI_GET_STATUS, 0, 0u, &ws, sizeof(ws), &ret, 0);
        DeviceIoControl(hw, IOCTL_WIFI_GET_SEC_DIAG, 0, 0u, &sd, sizeof(sd), &ret, 0);
        if (ws.state == 5u && sd.ptk_install_cnt == 1u) {
            conn_ok = 1u;
            break;
        }
        Sleep(30u);
    }
    out_u32("F11_SAME_RC_MSG3_RECOVER_OK", conn_ok);
    if (!conn_ok) errs += 21u;

    /* Arm 1-shot EAPOL TX failure for Group Msg 2/2; F11VirtualAp sends Group Msg 1/2 + same-RC retry */
    DeviceIoControl(hp, IOCTL_YLPWR_EC_DIAG, arm_tx, 8u, &ed, sizeof(ed), &ret, 0);
    ULONG grp_rekey_ok = 0u;
    for (DWORD w = 0u; w < 100u; ++w) {
        WIFI_SEC_DIAG sd;
        mzero(&sd, sizeof(sd));
        DeviceIoControl(hw, IOCTL_WIFI_GET_SEC_DIAG, 0, 0u, &sd, sizeof(sd), &ret, 0);
        if ((sd.tx_pn_hi >> 16) >= 2u && sd.eapol_rekey_cnt >= 1u && sd.ptk_install_cnt == 1u) {
            grp_rekey_ok = 1u;
            break;
        }
        Sleep(30u);
    }
    out_u32("F11_SAME_RC_GRP_RECOVER_OK", grp_rekey_ok);
    if (!grp_rekey_ok) errs += 22u;

    /* Disable EC sim */
    ULONG dis_sim[2] = { 2u, 0u };
    DeviceIoControl(hp, IOCTL_YLPWR_EC_DIAG, dis_sim, 8u, &ed, sizeof(ed), &ret, 0);
    CloseHandle(hw);
    CloseHandle(hp);
    if (swifi) CloseServiceHandle(swifi);
    if (spwr) CloseServiceHandle(spwr);
    CloseServiceHandle(scm);
    return errs;
}

/* ==================== 7. NT4-F09 & NT4-F12: Audio Write-Fail, Stall, Mix-Reset & Capture Gen ==================== */
static volatile DWORD g_wom_done = 0u;
static void wod_cb(HANDLE h, UINT msg, DWORD inst, DWORD p1, DWORD p2)
{
    (void)h; (void)inst; (void)p1; (void)p2;
    if (msg == WOM_DONE) g_wom_done++;
}

static volatile DWORD g_wim_done = 0u;
static void wid_cb(HANDLE h, UINT msg, DWORD inst, DWORD p1, DWORD p2)
{
    (void)h; (void)inst; (void)p1; (void)p2;
    if (msg == WIM_DATA) g_wim_done++;
}

/* Runs inside a FRESH child process (FDELTA.EXE /av) so WINMM enumerates the just-installed
 * test CS5536AC.DLL instead of the driver set it cached when the parent process started. */
static __attribute__((noinline)) DWORD test_f09_and_f12_child(void)
{
    DWORD errs = 0u;

    /* --- F09a: Write failure & hardware consumption stall --- */
    WAVEFORMATEX wfx;
    mzero(&wfx, sizeof(wfx));
    wfx.wFormatTag = 1u; wfx.nChannels = 2u; wfx.nSamplesPerSec = 22050u;
    wfx.wBitsPerSample = 16u; wfx.nBlockAlign = 4u; wfx.nAvgBytesPerSec = 88200u;

    HANDLE hwo = 0;
    if (waveOutOpen(&hwo, 0u, &wfx, (DWORD)(uintptr_t)wod_cb, 0u, CALLBACK_FUNCTION) != MMSYSERR_NOERROR)
        return 101u;

    HANDLE hac = open_dev("\\\\.\\CS5536AC0");
    if (hac == INVALID_HANDLE_VALUE) { waveOutClose(hwo); return 102u; }

    DWORD pcm_len = 17640u; /* 200 ms */
    int16_t *pcm = (int16_t *)VirtualAlloc(0, pcm_len, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    for (DWORD i = 0u; i < (pcm_len >> 1); ++i) pcm[i] = 24000;

    WAVEHDR wh;
    mzero(&wh, sizeof(wh));
    wh.lpData = (BYTE *)pcm;
    wh.dwBufferLength = pcm_len;
    waveOutPrepareHeader(hwo, &wh, sizeof(wh));

    /* Inject WRITE_STREAM failure (cmd=102): position MUST stay 0 and WOM_DONE MUST NOT fire! */
    g_wom_done = 0u;
    ULONG ctrl = 102u; DWORD ret = 0u;
    DeviceIoControl(hac, IOCTL_CS5536_PLAY_CTRL, &ctrl, 4u, 0, 0u, &ret, 0);
    waveOutWrite(hwo, &wh, sizeof(wh));
    Sleep(80u);
    MMTIME mmt = { TIME_BYTES, 0u, 0u };
    waveOutGetPosition(hwo, &mmt, sizeof(mmt));
    out_u32("F09_POS_ON_WRITE_ERR", mmt.u);
    if (mmt.u != 0u || (wh.dwFlags & WHDR_DONE) || g_wom_done != 0u)
        errs += 1u;

    /* Clear write error (cmd=103), let 30 ms play, then stall hardware cursor (cmd=100) */
    ctrl = 103u; DeviceIoControl(hac, IOCTL_CS5536_PLAY_CTRL, &ctrl, 4u, 0, 0u, &ret, 0);
    Sleep(35u);
    ctrl = 100u; DeviceIoControl(hac, IOCTL_CS5536_PLAY_CTRL, &ctrl, 4u, 0, 0u, &ret, 0);
    Sleep(15u);
    MMTIME p1 = { TIME_BYTES, 0u, 0u }, p2 = { TIME_BYTES, 0u, 0u };
    waveOutGetPosition(hwo, &p1, sizeof(p1));
    Sleep(90u);
    waveOutGetPosition(hwo, &p2, sizeof(p2));
    out_u32("F09_STALL_FREEZE_OK", (p1.u == p2.u && p2.u < pcm_len && !(wh.dwFlags & WHDR_DONE)) ? 1u : 0u);
    if (p1.u != p2.u || p2.u >= pcm_len || (wh.dwFlags & WHDR_DONE))
        errs += 2u;

    /* Resume hardware cursor (cmd=101) and verify completion at exact 17640 */
    ctrl = 101u; DeviceIoControl(hac, IOCTL_CS5536_PLAY_CTRL, &ctrl, 4u, 0, 0u, &ret, 0);
    for (DWORD w = 0u; w < 40u && !(wh.dwFlags & WHDR_DONE); ++w) Sleep(15u);
    MMTIME pf = { TIME_BYTES, 0u, 0u };
    waveOutGetPosition(hwo, &pf, sizeof(pf));
    if (!(wh.dwFlags & WHDR_DONE) || pf.u != pcm_len) errs += 3u;
    waveOutUnprepareHeader(hwo, &wh, sizeof(wh));

    /* --- F09b: Concurrent MIDI + WaveOut RESET scrubs unplayed WaveOut samples from shared ring --- */
    HANDLE hmo = 0;
    if (midiOutOpen(&hmo, 0u, 0u, 0u, 0u) != MMSYSERR_NOERROR) {
        errs += 4u;
    } else {
        WAVEHDR wh2;
        mzero(&wh2, sizeof(wh2));
        wh2.lpData = (BYTE *)pcm;
        wh2.dwBufferLength = pcm_len;
        waveOutPrepareHeader(hwo, &wh2, sizeof(wh2));
        waveOutWrite(hwo, &wh2, sizeof(wh2));
        Sleep(35u);
        ULONG peak_before = 0u, peak_after = 99999u;
        ctrl = 104u;
        DeviceIoControl(hac, IOCTL_CS5536_PLAY_CTRL, &ctrl, 4u, &peak_before, 4u, &ret, 0);
        waveOutReset(hwo);
        ctrl = 104u;
        DeviceIoControl(hac, IOCTL_CS5536_PLAY_CTRL, &ctrl, 4u, &peak_after, 4u, &ret, 0);
        out_u32("F09_RING_PEAK_BEFORE_RST", peak_before);
        out_u32("F09_RING_PEAK_AFTER_RST", peak_after);
        if (peak_before < 10000u || peak_after != 0u)
            errs += 5u;
        waveOutUnprepareHeader(hwo, &wh2, sizeof(wh2));
        midiOutClose(hmo);
    }

    CloseHandle(hac);
    waveOutReset(hwo);
    waveOutClose(hwo);
    VirtualFree(pcm, 0u, MEM_RELEASE);

    /* --- F12: WaveIn rapid RESET -> START session boundary isolation --- */
    WAVEFORMATEX rfx;
    mzero(&rfx, sizeof(rfx));
    rfx.wFormatTag = 1u; rfx.nChannels = 2u; rfx.nSamplesPerSec = 48000u;
    rfx.wBitsPerSample = 16u; rfx.nBlockAlign = 4u; rfx.nAvgBytesPerSec = 192000u;

    HANDLE hwi = 0;
    if (waveInOpen(&hwi, 0u, &rfx, (DWORD)(uintptr_t)wid_cb, 0u, CALLBACK_FUNCTION) != MMSYSERR_NOERROR)
        return errs + 20u;

    typedef DWORD (*WID_MSG_FN)(UINT, UINT, DWORD, DWORD, DWORD);
    WID_MSG_FN pWidMsg = 0;
    HANDLE hdrv_dll = LoadLibraryA("CS5536AC.DLL");
    if (hdrv_dll)
        pWidMsg = (WID_MSG_FN)GetProcAddress(hdrv_dll, "widMessage");

    DWORD rbuf_sz = 3840u;
    int16_t *rb1 = (int16_t *)VirtualAlloc(0, rbuf_sz, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    int16_t *rb2 = (int16_t *)VirtualAlloc(0, rbuf_sz, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    WAVEHDR rh1, rh2;
    mzero(&rh1, sizeof(rh1)); rh1.lpData = (BYTE *)rb1; rh1.dwBufferLength = rbuf_sz;
    mzero(&rh2, sizeof(rh2)); rh2.lpData = (BYTE *)rb2; rh2.dwBufferLength = rbuf_sz;
    waveInPrepareHeader(hwi, &rh1, sizeof(rh1));
    waveInPrepareHeader(hwi, &rh2, sizeof(rh2));

    g_wim_done = 0u;
    waveInAddBuffer(hwi, &rh1, sizeof(rh1));
    waveInStart(hwi); /* Session 1: synthetic amplitude ~ 4096 (scaled by rec_vol ~ 3072) */
    for (DWORD w = 0u; w < 30u && !(rh1.dwFlags & WHDR_DONE); ++w) Sleep(10u);

    /* Arm 90 ms post-REC_READ delay in worker thread so it holds a stale Session 1 chunk across RESET+START! */
    if (pWidMsg)
        pWidMsg(0u, 0x7FF0u, 0u, 90u, 0u);
    Sleep(25u);

    waveInReset(hwi);
    mzero(rb2, rbuf_sz);
    waveInAddBuffer(hwi, &rh2, sizeof(rh2));
    waveInStart(hwi); /* Session 2: synthetic amplitude ~ 16384 (scaled by rec_vol ~ 12288) */

    for (DWORD w = 0u; w < 40u && !(rh2.dwFlags & WHDR_DONE); ++w) Sleep(10u);

    ULONG old_bleed = 0u;
    if (!(rh2.dwFlags & WHDR_DONE) || rh2.dwBytesRecorded != rbuf_sz) {
        errs += 21u;
    } else {
        for (DWORD i = 0u; i < (rbuf_sz >> 1); ++i) {
            int16_t v = rb2[i];
            if (v < 8000) { old_bleed++; }
        }
    }
    out_u32("F12_OLD_SESSION_BLEED", old_bleed);
    if (old_bleed != 0u) errs += 22u;

    waveInReset(hwi);
    waveInUnprepareHeader(hwi, &rh1, sizeof(rh1));
    waveInUnprepareHeader(hwi, &rh2, sizeof(rh2));
    waveInClose(hwi);
    if (hdrv_dll) FreeLibrary(hdrv_dll);
    VirtualFree(rb1, 0u, MEM_RELEASE);
    VirtualFree(rb2, 0u, MEM_RELEASE);
    return errs;
}

static __attribute__((noinline)) DWORD test_f09_and_f12(void)
{
    DWORD ec_init = 99u;
    if (!run_cmd_sync("C:\\YLSETTST.EXE /silent /only:audio", &ec_init) || ec_init != 0u)
        return 100u;
    DeleteFileA("C:\\FDAV.TXT");
    DWORD ec_av = 999u;
    if (!run_cmd_sync("C:\\FDELTA.EXE /av", &ec_av))
        return 110u;
    /* Merge child's key=value report into the parent report */
    HANDLE h = CreateFileA("C:\\FDAV.TXT", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           0, OPEN_EXISTING, 0u, 0);
    if (h != INVALID_HANDLE_VALUE) {
        char tmp[1024];
        DWORD rd = 0u;
        if (ReadFile(h, tmp, sizeof(tmp) - 1u, &rd, 0)) {
            tmp[rd] = 0;
            out_str(tmp);
        }
        CloseHandle(h);
    } else {
        return 111u;
    }
    return ec_av;
}

/* ==================== 8. NT4-F10: Installer Mid-Rename Crash Recovery & Rollback-Fail Report ==================== */
static DWORD read_file_first_u32(const char *path, DWORD *sz_out)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           0, OPEN_EXISTING, 0u, 0);
    if (h == INVALID_HANDLE_VALUE) return 0u;
    if (sz_out) *sz_out = GetFileSize(h, 0);
    DWORD v = 0u, rd = 0u;
    ReadFile(h, &v, 4u, &rd, 0);
    CloseHandle(h);
    return v;
}

static BOOL pending_rename_empty(void)
{
    HANDLE hk = 0;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE,
                      "SYSTEM\\CurrentControlSet\\Control\\Session Manager",
                      0u, KEY_ALL_ACCESS, &hk) != 0)
        return TRUE;
    BYTE buf[256];
    DWORD sz = sizeof(buf), tp = 0u;
    LONG rc = RegQueryValueExA(hk, "PendingFileRenameOperations", 0, &tp, buf, &sz);
    RegCloseKey(hk);
    return (rc != 0 || sz <= 2u) ? TRUE : FALSE;
}

static __attribute__((noinline)) DWORD test_f10(void)
{
    DWORD errs = 0u;
    const char *dst = "C:\\WINNT\\SYSTEM32\\cs5536ac.dll";
    const char *bak = "C:\\WINNT\\SYSTEM32\\cs5536ac.dll.old";
    const char *logp = "C:\\DRV8089\\ROLLBACK.TXT";

    /* Write a distinct sentinel file at target path */
    DeleteFileA(bak);
    DeleteFileA(logp);
    HANDLE hf = CreateFileA(dst, GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (hf == INVALID_HANDLE_VALUE) return 50u;
    DWORD sent = 0x5A5AF100u, wr = 0u;
    WriteFile(hf, &sent, 4u, &wr, 0);
    CloseHandle(hf);

    /* A. Crash right between MoveFile(dst -> .old) and MoveFile(.new -> dst) */
    DWORD ec1 = 0u;
    run_cmd_sync("C:\\YLSETTST.EXE /silent /only:audio /fail:midrename", &ec1);
    BOOL dst_gone = (GetFileAttributesA(dst) == 0xFFFFFFFFu);
    BOOL bak_here = (GetFileAttributesA(bak) != 0xFFFFFFFFu);
    out_u32("F10_MIDRENAME_EXIT", ec1);
    if (ec1 != 3u || !dst_gone || !bak_here) errs += 1u;

    /* Next run (`/recover`) MUST automatically restore `.old` back to `dst`! */
    DWORD ec_rec = 99u;
    run_cmd_sync("C:\\YLSETTST.EXE /recover", &ec_rec);
    DWORD sz = 0u;
    DWORD got = read_file_first_u32(dst, &sz);
    out_u32("F10_RECOVER_OK", (ec_rec == 0u && sz == 4u && got == sent) ? 1u : 0u);
    if (ec_rec != 0u || sz != 4u || got != sent) errs += 2u;

    /* B. Replacement AND rollback rename both fail: must exit=2, preserve `.old`, and write ROLLBACK.TXT */
    DWORD ec_rb = 0u;
    run_cmd_sync("C:\\YLSETTST.EXE /silent /only:audio /fail:rollback", &ec_rb);
    DWORD bsz = 0u;
    DWORD bgot = read_file_first_u32(bak, &bsz);
    DWORD lsz = 0u;
    (void)read_file_first_u32(logp, &lsz);
    BOOL pend_clean = pending_rename_empty();
    out_u32("F10_ROLLBACK_FAIL_EXIT", ec_rb);
    out_u32("F10_BACKUP_REPORTED_OK", (ec_rb == 2u && bsz == 4u && bgot == sent && lsz > 20u && pend_clean) ? 1u : 0u);
    if (ec_rb != 2u || bsz != 4u || bgot != sent || lsz <= 20u || !pend_clean)
        errs += 4u;

    /* C. Normal run recovers orphan `.old` and completes live upgrade cleanly */
    DWORD ec_ok = 99u;
    run_cmd_sync("C:\\YLSETTST.EXE /silent /only:audio", &ec_ok);
    DWORD final_sz = 0u;
    (void)read_file_first_u32(dst, &final_sz);
    DeleteFileA(logp);
    if (ec_ok != 0u || final_sz < 20000u) errs += 8u;
    return errs;
}

void mainCRTStartup(void)
{
    g_out_len = 0u;
    {
        const char *cl = GetCommandLineA();
        for (DWORD i = 0u; cl && cl[i]; ++i) {
            if (cl[i] == '/' && cl[i + 1] == 'a' && cl[i + 2] == 'v') {
                DWORD av = test_f09_and_f12_child();
                HANDLE hf = CreateFileA("C:\\FDAV.TXT", GENERIC_WRITE, FILE_SHARE_READ,
                                        0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
                if (hf != INVALID_HANDLE_VALUE) {
                    DWORD wr = 0u;
                    WriteFile(hf, g_out, g_out_len, &wr, 0);
                    FlushFileBuffers(hf);
                    CloseHandle(hf);
                }
                ExitProcess(av);
            }
        }
    }
    out_u32("STARTED", 1u);
    flush_out();

    DWORD f02_errs = test_f02();
    out_u32("F02_ERRS", f02_errs);
    flush_out();

    DWORD f04_errs = 99u, f01_errs = 99u, f05_errs = 99u, f06_errs = 99u;
    HANDLE husb = open_dev("\\\\.\\USB8089");
    if (husb != INVALID_HANDLE_VALUE) {
        f04_errs = test_f04(husb);
        out_u32("F04_ERRS", f04_errs);
        flush_out();

        f01_errs = test_f01(husb);
        out_u32("F01_ERRS", f01_errs);
        flush_out();

        f05_errs = test_f05(husb);
        out_u32("F05_ERRS", f05_errs);
        flush_out();

        f06_errs = test_f06(husb);
        out_u32("F06_ERRS", f06_errs);
        flush_out();
        CloseHandle(husb);
    } else {
        out_u32("F04_ERRS", f04_errs);
        out_u32("F01_ERRS", f01_errs);
        out_u32("F05_ERRS", f05_errs);
        out_u32("F06_ERRS", f06_errs);
        flush_out();
    }

    DWORD f03_11_errs = test_f03_and_f11();
    out_u32("F03_F11_ERRS", f03_11_errs);
    flush_out();

    DWORD f09_12_errs = test_f09_and_f12();
    out_u32("F09_F12_ERRS", f09_12_errs);
    flush_out();

    DWORD f10_errs = test_f10();
    out_u32("F10_ERRS", f10_errs);

    DWORD total = f02_errs + f04_errs + f01_errs + f05_errs + f06_errs +
                  f03_11_errs + f09_12_errs + f10_errs;
    out_u32("ALL_PASS", (total == 0u) ? 1u : 0u);
    flush_out();
    ExitProcess((total == 0u) ? 0u : 1u);
}
