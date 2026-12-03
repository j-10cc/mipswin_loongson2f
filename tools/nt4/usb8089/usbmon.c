/* USBMON.EXE — Zero-Window NT 4.0 Explorer Dynamic USB Drive Notifier (U: / V:)
 *
 * Waits passively on USB8089.SYS (IOCTL_USB8089_WAIT_VOL_CHANGE, 0% CPU when idle),
 * pumps Win32 messages + SHUTDOWN_NORETRY so Windows NT Logoff/Shutdown is instant,
 * and broadcasts WM_DEVICECHANGE + SHELL32!SHChangeNotify whenever U: or V: arrives
 * or is removed/ejected so open "My Computer" windows update icons without F5.
 */
#include <stdint.h>

typedef uint8_t  BYTE;
typedef uint16_t WORD;
typedef uint32_t DWORD, ULONG, BOOL;
typedef int32_t  LONG;
typedef void    *HANDLE, *PVOID;

#define INVALID_HANDLE_VALUE            ((HANDLE)(uintptr_t)0xffffffffu)
#define GENERIC_READ                    0x80000000u
#define GENERIC_WRITE                   0x40000000u
#define FILE_SHARE_READ                 1u
#define FILE_SHARE_WRITE                2u
#define OPEN_EXISTING                   3u
#define ERROR_ALREADY_EXISTS            183u
#define SHUTDOWN_NORETRY                0x00000001u

#define IOCTL_USB8089_WAIT_VOL_CHANGE   0x80002428u

#define HWND_BROADCAST_NT4              ((PVOID)(uintptr_t)0xffffu)
#define WM_QUIT                         0x0012u
#define WM_ENDSESSION                   0x0016u
#define WM_DEVICECHANGE                 0x0219u
#define DBT_DEVICEARRIVAL               0x8000u
#define DBT_DEVICEREMOVECOMPLETE        0x8004u
#define DBT_DEVTYP_VOLUME               0x00000002u
#define SMTO_ABORTIFHUNG                0x0002u
#define PM_REMOVE                       0x0001u

#define SHCNE_DRIVEREMOVED              0x00000080L
#define SHCNE_DRIVEADD                  0x00000100L
#define SHCNF_PATHA                     0x0001u
#define SHCNF_FLUSHNOWAIT               0x2000u

typedef struct {
    ULONG seq;
    ULONG mounted_mask;
} USB8089_VOL_STATE;

typedef struct {
    DWORD dbcv_size;
    DWORD dbcv_devicetype;
    DWORD dbcv_reserved;
    DWORD dbcv_unitmask;
    WORD  dbcv_flags;
    WORD  dbcv_pad;
} DEV_BROADCAST_VOLUME_NT4; /* 20 bytes */

typedef struct {
    PVOID hwnd;
    DWORD message;
    DWORD wParam;
    LONG  lParam;
    DWORD time;
    LONG  pt_x;
    LONG  pt_y;
} MSG_NT4; /* 28 bytes */

extern BOOL   SetProcessShutdownParameters(DWORD dwLevel, DWORD dwFlags);
extern HANDLE CreateMutexA(PVOID lpMutexAttributes, BOOL bInitialOwner, const char *lpName);
extern DWORD  GetLastError(void);
extern HANDLE CreateFileA(const char *lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode,
                          PVOID lpSecurityAttributes, DWORD dwCreationDisposition,
                          DWORD dwFlagsAndAttributes, HANDLE hTemplateFile);
extern BOOL   DeviceIoControl(HANDLE hDevice, DWORD dwIoControlCode, PVOID lpInBuffer,
                              DWORD nInBufferSize, PVOID lpOutBuffer, DWORD nOutBufferSize,
                              DWORD *lpBytesReturned, PVOID lpOverlapped);
extern BOOL   CloseHandle(HANDLE hObject);
extern void   Sleep(DWORD dwMilliseconds);
extern void   ExitProcess(DWORD uExitCode);

extern BOOL   PeekMessageA(MSG_NT4 *lpMsg, PVOID hWnd, DWORD wMsgFilterMin,
                           DWORD wMsgFilterMax, DWORD wRemoveMsg);
extern LONG   DispatchMessageA(const MSG_NT4 *lpMsg);
extern LONG   SendMessageTimeoutA(PVOID hWnd, DWORD Msg, DWORD wParam, PVOID lParam,
                                  DWORD fuFlags, DWORD uTimeout, DWORD *lpdwResult);
extern void   SHChangeNotify(LONG wEventId, DWORD uFlags, const void *dwItem1, const void *dwItem2);

static BOOL pump_messages(void)
{
    MSG_NT4 msg;
    while (PeekMessageA(&msg, 0, 0u, 0u, PM_REMOVE)) {
        if (msg.message == WM_QUIT || msg.message == WM_ENDSESSION)
            return 0u;
        DispatchMessageA(&msg);
    }
    return 1u;
}

static void notify_drive_change(DWORD drv_bit, BOOL added)
{
    char root_path[4];
    root_path[0] = (char)('A' + drv_bit);
    root_path[1] = ':';
    root_path[2] = '\\';
    root_path[3] = 0;

    DEV_BROADCAST_VOLUME_NT4 dbv;
    dbv.dbcv_size       = sizeof(dbv);
    dbv.dbcv_devicetype = DBT_DEVTYP_VOLUME;
    dbv.dbcv_reserved   = 0u;
    dbv.dbcv_unitmask   = (1u << drv_bit);
    dbv.dbcv_flags      = 0u;
    dbv.dbcv_pad        = 0u;

    DWORD msg_res = 0u;
    SendMessageTimeoutA(HWND_BROADCAST_NT4, WM_DEVICECHANGE,
                        added ? DBT_DEVICEARRIVAL : DBT_DEVICEREMOVECOMPLETE,
                        &dbv, SMTO_ABORTIFHUNG, 1000u, &msg_res);

    SHChangeNotify(added ? SHCNE_DRIVEADD : SHCNE_DRIVEREMOVED,
                   SHCNF_PATHA | SHCNF_FLUSHNOWAIT, root_path, 0);
}

void WinMainCRTStartup(void)
{
    /* Never block Windows NT Logoff / Shutdown */
    SetProcessShutdownParameters(0x3FFu, SHUTDOWN_NORETRY);

    HANDLE h_mtx = CreateMutexA(0, 1u, "Yeeloong8089B_UsbMon");
    if (h_mtx && GetLastError() == ERROR_ALREADY_EXISTS)
        ExitProcess(0u);

    /* USB8089.SYS loads at Start=1 (System boot); if not loaded yet (pre-reboot), exit cleanly */
    HANDLE h_drv = CreateFileA("\\\\.\\USB8089", GENERIC_READ | GENERIC_WRITE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0u, 0);
    if (h_drv == INVALID_HANDLE_VALUE)
        ExitProcess(0u);

    const ULONG watch_bits = (1u << 20) | (1u << 21); /* U: (20) and V: (21) */
    USB8089_VOL_STATE st;
    st.seq          = 0u;
    st.mounted_mask = 0u;

    ULONG cur_seq = 0xffffffffu;
    DWORD ret = 0u;
    ULONG prev_mask = 0u;

    if (DeviceIoControl(h_drv, IOCTL_USB8089_WAIT_VOL_CHANGE,
                        &cur_seq, 4u, &st, sizeof(st), &ret, 0)) {
        cur_seq   = st.seq;
        prev_mask = st.mounted_mask & watch_bits;
        if (prev_mask != 0u) {
            Sleep(600u);
            for (DWORD b = 20u; b <= 21u; ++b) {
                if (prev_mask & (1u << b))
                    notify_drive_change(b, 1u);
            }
        }
    }

    while (pump_messages()) {
        ret = 0u;
        if (!DeviceIoControl(h_drv, IOCTL_USB8089_WAIT_VOL_CHANGE,
                             &cur_seq, 4u, &st, sizeof(st), &ret, 0)) {
            if (!pump_messages())
                break;
            Sleep(500u);
            continue;
        }
        if (st.seq != cur_seq) {
            cur_seq = st.seq;
            ULONG now_mask = st.mounted_mask & watch_bits;
            ULONG diff     = now_mask ^ prev_mask;
            for (DWORD b = 20u; b <= 21u; ++b) {
                if (diff & (1u << b))
                    notify_drive_change(b, (now_mask & (1u << b)) ? 1u : 0u);
            }
            prev_mask = now_mask;
        }
    }

    CloseHandle(h_drv);
    ExitProcess(0u);
}
