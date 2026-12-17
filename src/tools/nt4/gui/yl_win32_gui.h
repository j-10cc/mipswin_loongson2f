/* Shared Windows NT 4.0 MIPS Native Win32 GUI, 3D Bevel, Registry/SCM & DDE Helpers
 * Strict freestanding C (-mips3 -mabi=32, no libgcc, no struct assignment).
 */
#ifndef YL_WIN32_GUI_H
#define YL_WIN32_GUI_H

#include <stdint.h>

typedef uint8_t   BYTE, UCHAR;
typedef uint16_t  WORD, USHORT, WCHAR;
typedef uint32_t  DWORD, UINT, ULONG, BOOL, COLORREF;
typedef int32_t   LONG, INT;
typedef void     *HANDLE, *HWND, *HDC, *HGDIOBJ, *HFONT, *HBRUSH, *HPEN, *HICON, *HCURSOR, *HMENU, *PVOID, *HKEY, *SC_HANDLE;
typedef LONG (*WNDPROC)(HWND, UINT, UINT, LONG);

#define INVALID_HANDLE_VALUE     ((HANDLE)(uintptr_t)0xffffffffu)
#define HKEY_CURRENT_USER        ((HKEY)(uintptr_t)0x80000001u)
#define HKEY_LOCAL_MACHINE       ((HKEY)(uintptr_t)0x80000002u)
#define HWND_BROADCAST           ((HWND)(uintptr_t)0x0000ffffu)

#define GENERIC_READ             0x80000000u
#define GENERIC_WRITE            0x40000000u
#define FILE_SHARE_READ          0x00000001u
#define FILE_SHARE_WRITE         0x00000002u
#define CREATE_ALWAYS            2u
#define OPEN_EXISTING            3u
#define FILE_ATTRIBUTE_READONLY  0x00000001u
#define FILE_ATTRIBUTE_DIRECTORY 0x00000010u
#define FILE_ATTRIBUTE_NORMAL    0x00000080u

#define MEM_COMMIT               0x00001000u
#define MEM_RESERVE              0x00002000u
#define MEM_RELEASE              0x00008000u
#define PAGE_READWRITE           0x00000004u

#define KEY_READ                 0x00020019u
#define KEY_ALL_ACCESS           0x000f003fu
#define REG_SZ                   1u
#define REG_DWORD                4u
#define REG_MULTI_SZ             7u

#define SC_MANAGER_ALL_ACCESS    0x000f003fu
#define SERVICE_ALL_ACCESS       0x000f01ffu
#define SERVICE_KERNEL_DRIVER    0x00000001u
#define SERVICE_SYSTEM_START     0x00000001u
#define SERVICE_AUTO_START       0x00000002u
#define SERVICE_ERROR_IGNORE     0x00000000u
#define SERVICE_ERROR_NORMAL     0x00000001u

#define WS_OVERLAPPED            0x00000000u
#define WS_POPUP                 0x80000000u
#define WS_CHILD                 0x40000000u
#define WS_VISIBLE               0x10000000u
#define WS_DISABLED              0x08000000u
#define WS_CLIPSIBLINGS          0x04000000u
#define WS_CLIPCHILDREN          0x02000000u
#define WS_CAPTION               0x00C00000u
#define WS_BORDER                0x00800000u
#define WS_DLGFRAME              0x00400000u
#define WS_VSCROLL               0x00200000u
#define WS_SYSMENU               0x00080000u
#define WS_TABSTOP               0x00010000u
#define WS_MINIMIZEBOX           0x00020000u

#define WS_EX_DLGMODALFRAME      0x00000001u
#define WS_EX_WINDOWEDGE         0x00000100u
#define WS_EX_CLIENTEDGE         0x00000200u
#define WS_EX_STATICEDGE         0x00020000u

#define BS_PUSHBUTTON            0x00000000u
#define BS_DEFPUSHBUTTON         0x00000001u
#define BS_AUTOCHECKBOX          0x00000003u
#define BS_GROUPBOX              0x00000007u
#define SS_LEFT                  0x00000000u
#define SS_RIGHT                 0x00000002u
#define ES_AUTOHSCROLL           0x00000080u
#define ES_PASSWORD              0x00000020u
#define ES_READONLY              0x00000800u
#define ES_MULTILINE             0x00000004u
#define LBS_NOTIFY               0x00000001u
#define LBS_NOINTEGRALHEIGHT     0x00000100u
#define CBS_DROPDOWNLIST         0x00000003u

#define WM_CREATE                0x0001u
#define WM_DESTROY               0x0002u
#define WM_SETREDRAW             0x000Bu
#define WM_SETTEXT               0x000Cu
#define WM_PAINT                 0x000Fu
#define WM_CLOSE                 0x0010u
#define WM_ERASEBKGND            0x0014u
#define WM_FONTCHANGE            0x001Du
#define WM_SETFONT               0x0030u
#define WM_NOTIFY                0x004Eu
#define WM_SETICON               0x0080u
#define WM_KEYDOWN               0x0100u
#define WM_SYSKEYDOWN            0x0104u
#define WM_COMMAND               0x0111u
#define WM_TIMER                 0x0113u
#define WM_CTLCOLOREDIT          0x0133u
#define WM_CTLCOLORLISTBOX       0x0134u
#define WM_CTLCOLORBTN           0x0135u
#define WM_CTLCOLORSTATIC        0x0138u
#define WM_LBUTTONDOWN           0x0201u
#define WM_USER                  0x0400u

#define BM_GETCHECK              0x00F0u
#define BM_SETCHECK              0x00F1u
#define BST_CHECKED              0x0001u
#define LB_ADDSTRING             0x0180u
#define LB_RESETCONTENT          0x0184u
#define LB_SETCURSEL             0x0186u
#define LB_GETCURSEL             0x0188u
#define LBN_SELCHANGE            1u
#define LBN_DBLCLK               2u
#define CB_ADDSTRING             0x0143u
#define CB_GETCURSEL             0x0147u
#define CB_RESETCONTENT          0x014Bu
#define CB_SETCURSEL             0x014Eu
#define CBN_SELCHANGE            1u
#define EM_SETPASSWORDCHAR       0x00CCu

#define SW_HIDE                  0
#define SW_SHOWNORMAL            1
#define SW_SHOW                  5

#define SWP_NOSIZE               0x0001u
#define SWP_NOMOVE               0x0002u
#define SWP_NOACTIVATE           0x0010u

#define ICON_SMALL               0u
#define ICON_BIG                 1u
#define IMAGE_ICON               1u

#define EDGE_RAISED              5u
#define EDGE_ETCHED              6u
#define EDGE_BUMP                9u
#define EDGE_SUNKEN              10u
#define BF_RECT                  0x000Fu

#define COLOR_WINDOW             5
#define COLOR_WINDOWTEXT         8
#define COLOR_3DFACE             15
#define COLOR_BTNTEXT            18

#define WC_TABCONTROLW           u"SysTabControl32"
#define TCIF_TEXT                0x0001u
#define TCM_GETCURSEL            0x130Bu
#define TCM_SETCURSEL            0x130Cu
#define TCM_SETITEMW             0x133Du
#define TCM_INSERTITEMW          0x133Eu
#define TCN_SELCHANGE            0xFFFFFDD9u

#define PROGRESS_CLASSW          u"msctls_progress32"
#define PBM_SETRANGE             0x0401u
#define PBM_SETPOS               0x0402u

#define STATUSCLASSNAMEW         u"msctls_statusbar32"
#define SB_SETPARTS              0x0404u
#define SB_SETTEXTW              0x040Bu

#define SM_CXSCREEN              0
#define SM_CYSCREEN              1
#define IDC_ARROW                ((const WCHAR *)(uintptr_t)32512u)
#define IDC_WAIT                 ((const WCHAR *)(uintptr_t)32514u)
#define TRANSPARENT              1
#define OPAQUE                   2
#define PS_SOLID                 0

#define ANSI_CHARSET             0u
#define DEFAULT_CHARSET          1u
#define GB2312_CHARSET           134u

#define MB_OK                    0x00000000u
#define MB_YESNO                 0x00000004u
#define MB_ICONERROR             0x00000010u
#define MB_ICONQUESTION          0x00000020u
#define MB_ICONWARNING           0x00000030u
#define MB_ICONINFORMATION       0x00000040u
#define IDYES                    6

#define OFN_OVERWRITEPROMPT      0x00000002u
#define OFN_HIDEREADONLY         0x00000004u
#define OFN_NOCHANGEDIR          0x00000008u
#define OFN_PATHMUSTEXIST        0x00000800u
#define OFN_FILEMUSTEXIST        0x00001000u

#define EWX_REBOOT               0x00000002u

#define YL_RGB(r, g, b) ((COLORREF)(((BYTE)(r)) | ((WORD)((BYTE)(g)) << 8) | (((DWORD)(BYTE)(b)) << 16)))

#define YL_CLR_FACE     YL_RGB(192, 192, 192)
#define YL_CLR_HILIGHT  YL_RGB(255, 255, 255)
#define YL_CLR_SHADOW   YL_RGB(128, 128, 128)
#define YL_CLR_DKSHADOW YL_RGB(0, 0, 0)
#define YL_CLR_NAVY     YL_RGB(0, 0, 128)
#define YL_CLR_NAVY2    YL_RGB(0, 64, 128)
#define YL_CLR_YELLOW   YL_RGB(255, 255, 0)
#define YL_CLR_LIGHTBG  YL_RGB(232, 232, 232)
#define YL_CLR_GREEN    YL_RGB(0, 112, 0)
#define YL_CLR_WHITE    YL_RGB(255, 255, 255)

typedef struct { LONG left, top, right, bottom; } RECT;

typedef struct {
    UINT         style;
    WNDPROC      lpfnWndProc;
    INT          cbClsExtra;
    INT          cbWndExtra;
    HANDLE       hInstance;
    HICON        hIcon;
    HCURSOR      hCursor;
    HBRUSH       hbrBackground;
    const WCHAR *lpszMenuName;
    const WCHAR *lpszClassName;
} WNDCLASSW;

typedef struct {
    HWND  hwnd;
    UINT  message;
    UINT  wParam;
    LONG  lParam;
    DWORD time;
    LONG  pt_x;
    LONG  pt_y;
} MSG;

typedef struct {
    HDC  hdc;
    BOOL fErase;
    RECT rcPaint;
    BOOL fRestore;
    BOOL fIncUpdate;
    BYTE rgbReserved[32];
} PAINTSTRUCT;

typedef struct {
    DWORD        lStructSize;
    HWND         hwndOwner;
    HANDLE       hInstance;
    const WCHAR *lpstrFilter;
    WCHAR       *lpstrCustomFilter;
    DWORD        nMaxCustFilter;
    DWORD        nFilterIndex;
    WCHAR       *lpstrFile;
    DWORD        nMaxFile;
    WCHAR       *lpstrFileTitle;
    DWORD        nMaxFileTitle;
    const WCHAR *lpstrInitialDir;
    const WCHAR *lpstrTitle;
    DWORD        Flags;
    WORD         nFileOffset;
    WORD         nFileExtension;
    const WCHAR *lpstrDefExt;
    DWORD        lCustData;
    PVOID        lpfnHook;
    const WCHAR *lpTemplateName;
} OPENFILENAMEW;

typedef struct {
    DWORD dwFileAttributes;
    DWORD ftCreationTime[2];
    DWORD ftLastAccessTime[2];
    DWORD ftLastWriteTime[2];
    DWORD nFileSizeHigh;
    DWORD nFileSizeLow;
    DWORD dwReserved0;
    DWORD dwReserved1;
    WCHAR cFileName[260];
    WCHAR cAlternateFileName[14];
} WIN32_FIND_DATAW;

typedef struct {
    DWORD LowPart;
    LONG  HighPart;
} YL_LUID;

typedef struct {
    DWORD PrivilegeCount;
    DWORD LuidLow;
    LONG  LuidHigh;
    DWORD Attributes;
} YL_TOKEN_PRIVILEGES;

/* KERNEL32 imports */
extern HANDLE GetModuleHandleW(const WCHAR *name);
extern DWORD  GetModuleFileNameW(HANDLE hMod, WCHAR *buf, DWORD size);
extern WCHAR *GetCommandLineW(void);
extern UINT   GetWindowsDirectoryW(WCHAR *buf, UINT size);
extern DWORD  GetCurrentDirectoryW(DWORD len, WCHAR *buf);
extern BOOL   SetCurrentDirectoryW(const WCHAR *path);
extern BOOL   CreateDirectoryW(const WCHAR *path, PVOID sa);
extern BOOL   CopyFileW(const WCHAR *src, const WCHAR *dst, BOOL fail_if_exists);
extern DWORD  GetFileAttributesW(const WCHAR *path);
extern BOOL   SetFileAttributesW(const WCHAR *path, DWORD attr);
extern HANDLE CreateFileA(const char *name, DWORD acc, DWORD share, PVOID sa, DWORD disp, DWORD flags, HANDLE tmpl);
extern HANDLE CreateFileW(const WCHAR *name, DWORD acc, DWORD share, PVOID sa, DWORD disp, DWORD flags, HANDLE tmpl);
extern BOOL   ReadFile(HANDLE h, PVOID buf, DWORD len, DWORD *rd, PVOID ovl);
extern BOOL   WriteFile(HANDLE h, const void *buf, DWORD len, DWORD *wr, PVOID ovl);
extern DWORD  SetFilePointer(HANDLE h, LONG dist, LONG *hi, DWORD method);
extern DWORD  GetFileSize(HANDLE h, DWORD *hi);
extern BOOL   FlushFileBuffers(HANDLE h);
extern BOOL   DeleteFileA(const char *name);
extern BOOL   DeleteFileW(const WCHAR *name);
extern BOOL   MoveFileW(const WCHAR *existing_name, const WCHAR *new_name);
extern BOOL   MoveFileExW(const WCHAR *existing_name, const WCHAR *new_name, DWORD flags);
extern BOOL   CloseHandle(HANDLE h);
extern BOOL   DeviceIoControl(HANDLE h, DWORD code, PVOID inb, DWORD inl, PVOID outb, DWORD outl, DWORD *ret, PVOID ovl);
extern PVOID  VirtualAlloc(PVOID addr, DWORD size, DWORD type, DWORD protect);
extern BOOL   VirtualFree(PVOID addr, DWORD size, DWORD type);
extern BOOL   IsValidCodePage(UINT cp);
extern DWORD  SetErrorMode(DWORD mode);
extern DWORD  GetLastError(void);
extern void   Sleep(DWORD ms);
extern UINT   WinExec(const char *cmd, UINT show);
extern HANDLE CreateThread(PVOID sa, DWORD stack, DWORD (*fn)(PVOID), PVOID param, DWORD flags, DWORD *tid);
extern HANDLE GetCurrentProcess(void);
extern HANDLE FindFirstFileW(const WCHAR *pat, WIN32_FIND_DATAW *fd);
extern BOOL   FindNextFileW(HANDLE h, WIN32_FIND_DATAW *fd);
extern BOOL   FindClose(HANDLE h);
extern INT    MultiByteToWideChar(UINT cp, DWORD flags, const char *mb, INT mblen, WCHAR *wc, INT wclen);
extern INT    WideCharToMultiByte(UINT cp, DWORD flags, const WCHAR *wc, INT wclen, char *mb, INT mblen, const char *def, BOOL *used);
extern void   ExitProcess(UINT code);

typedef struct {
    HWND hwndFrom;
    UINT idFrom;
    UINT code;
} NMHDR;

typedef struct {
    UINT   mask;
    UINT   lpReserved1;
    UINT   lpReserved2;
    WCHAR *pszText;
    INT    cchTextMax;
    INT    iImage;
    LONG   lParam;
} TC_ITEMW;

/* COMCTL32 imports */
extern void    InitCommonControls(void);

/* USER32 imports */
extern WORD    RegisterClassW(const WNDCLASSW *wc);
extern HWND    CreateWindowExW(DWORD ex, const WCHAR *cls, const WCHAR *title, DWORD style,
                               INT x, INT y, INT w, INT h, HWND parent, HMENU id, HANDLE inst, PVOID param);
extern BOOL    ShowWindow(HWND hwnd, INT cmd);
extern BOOL    UpdateWindow(HWND hwnd);
extern BOOL    DestroyWindow(HWND hwnd);
extern BOOL    EnableWindow(HWND hwnd, BOOL enable);
extern BOOL    MoveWindow(HWND hwnd, INT x, INT y, INT w, INT h, BOOL repaint);
extern BOOL    SetWindowPos(HWND hwnd, HWND after, INT x, INT y, INT cx, INT cy, UINT flags);
extern BOOL    GetMessageW(MSG *msg, HWND hwnd, UINT minf, UINT maxf);
extern BOOL    IsWindowEnabled(HWND hwnd);
extern BOOL    TranslateMessage(const MSG *msg);
extern LONG    DispatchMessageW(const MSG *msg);
extern void    PostQuitMessage(INT code);
extern BOOL    PostMessageW(HWND hwnd, UINT msg, UINT wp, LONG lp);
extern LONG    SendMessageW(HWND hwnd, UINT msg, UINT wp, LONG lp);
extern LONG    DefWindowProcW(HWND hwnd, UINT msg, UINT wp, LONG lp);
extern HDC     BeginPaint(HWND hwnd, PAINTSTRUCT *ps);
extern BOOL    EndPaint(HWND hwnd, const PAINTSTRUCT *ps);
extern HDC     GetDC(HWND hwnd);
extern INT     ReleaseDC(HWND hwnd, HDC hdc);
extern BOOL    InvalidateRect(HWND hwnd, const RECT *rc, BOOL erase);
extern BOOL    GetClientRect(HWND hwnd, RECT *rc);
extern INT     GetSystemMetrics(INT idx);
extern DWORD   GetSysColor(INT idx);
extern HBRUSH  GetSysColorBrush(INT idx);
extern BOOL    DrawEdge(HDC hdc, RECT *qrc, UINT edge, UINT grfFlags);
extern HICON   LoadIconW(HANDLE inst, const WCHAR *name);
extern HANDLE  LoadImageW(HANDLE inst, const WCHAR *name, UINT type, INT cx, INT cy, UINT load);
extern HCURSOR LoadCursorW(HANDLE inst, const WCHAR *name);
extern HCURSOR SetCursor(HCURSOR cur);
extern BOOL    SetWindowTextW(HWND hwnd, const WCHAR *text);
extern BOOL    SetForegroundWindow(HWND hwnd);
extern INT     GetWindowTextW(HWND hwnd, WCHAR *buf, INT max_cnt);
extern INT     MessageBoxW(HWND hwnd, const WCHAR *text, const WCHAR *cap, UINT type);
extern INT     FillRect(HDC hdc, const RECT *rc, HBRUSH br);
extern UINT    SetTimer(HWND hwnd, UINT id, UINT ms, PVOID fn);
extern BOOL    KillTimer(HWND hwnd, UINT id);
extern BOOL    ExitWindowsEx(UINT flags, DWORD rsvd);
extern UINT    DdeInitializeW(DWORD *inst, PVOID cb, DWORD cmd, DWORD res);
extern BOOL    DdeUninitialize(DWORD inst);
extern HANDLE  DdeCreateStringHandleW(DWORD inst, const WCHAR *str, INT cp);
extern BOOL    DdeFreeStringHandle(DWORD inst, HANDLE hsz);
extern HANDLE  DdeConnect(DWORD inst, HANDLE svc, HANDLE topic, PVOID cc);
extern BOOL    DdeDisconnect(HANDLE conv);
extern HANDLE  DdeClientTransaction(BYTE *data, DWORD cb, HANDLE conv, HANDLE item, UINT fmt, UINT type, DWORD timeout, DWORD *res);

/* GDI32 imports */
extern INT     AddFontResourceW(const WCHAR *path);
extern HDC     CreateCompatibleDC(HDC hdc);
extern HFONT   CreateFontW(INT h, INT w, INT esc, INT ori, INT wt, DWORD it, DWORD ul, DWORD so,
                           DWORD cs, DWORD op, DWORD cp, DWORD q, DWORD pf, const WCHAR *face);
extern INT     GetTextFaceW(HDC hdc, INT count, WCHAR *face_out);
extern HBRUSH  CreateSolidBrush(COLORREF color);
extern HPEN    CreatePen(INT style, INT width, COLORREF color);
extern HGDIOBJ SelectObject(HDC hdc, HGDIOBJ obj);
extern BOOL    DeleteObject(HGDIOBJ obj);
extern INT     SetBkMode(HDC hdc, INT mode);
extern COLORREF SetBkColor(HDC hdc, COLORREF color);
extern COLORREF SetTextColor(HDC hdc, COLORREF color);
extern BOOL    TextOutW(HDC hdc, INT x, INT y, const WCHAR *str, INT len);
extern BOOL    SetViewportOrgEx(HDC hdc, INT x, INT y, PVOID pt);
extern BOOL    MoveToEx(HDC hdc, INT x, INT y, PVOID pt);
extern BOOL    LineTo(HDC hdc, INT x, INT y);

/* ADVAPI32 imports */
extern LONG      RegCreateKeyExW(HKEY hk, const WCHAR *sub, DWORD res, WCHAR *cls, DWORD opt,
                                 DWORD sam, PVOID sa, HKEY *out, DWORD *disp);
extern LONG      RegOpenKeyExW(HKEY hk, const WCHAR *sub, DWORD opt, DWORD sam, HKEY *out);
extern LONG      RegQueryValueExW(HKEY hk, const WCHAR *name, DWORD *res, DWORD *type, BYTE *data, DWORD *cb);
extern LONG      RegSetValueExW(HKEY hk, const WCHAR *name, DWORD res, DWORD type, const BYTE *data, DWORD cb);
extern LONG      RegFlushKey(HKEY hk);
extern LONG      RegCloseKey(HKEY hk);
extern SC_HANDLE OpenSCManagerW(const WCHAR *mach, const WCHAR *db, DWORD acc);
extern SC_HANDLE CreateServiceW(SC_HANDLE scm, const WCHAR *name, const WCHAR *disp, DWORD acc,
                                DWORD type, DWORD start, DWORD err, const WCHAR *bin,
                                const WCHAR *grp, DWORD *tag, const WCHAR *dep, const WCHAR *obj, const WCHAR *pwd);
extern SC_HANDLE OpenServiceW(SC_HANDLE scm, const WCHAR *name, DWORD acc);
extern BOOL      ChangeServiceConfigW(SC_HANDLE svc, DWORD type, DWORD start, DWORD err,
                                      const WCHAR *bin, const WCHAR *grp, DWORD *tag,
                                      const WCHAR *dep, const WCHAR *obj, const WCHAR *pwd, const WCHAR *disp);
extern BOOL      StartServiceW(SC_HANDLE svc, DWORD argc, const WCHAR **argv);
extern BOOL      CloseServiceHandle(SC_HANDLE h);
extern BOOL      OpenProcessToken(HANDLE proc, DWORD acc, HANDLE *tok);
extern BOOL      LookupPrivilegeValueW(const WCHAR *sys, const WCHAR *name, YL_LUID *luid);
extern BOOL      AdjustTokenPrivileges(HANDLE tok, BOOL dis_all, YL_TOKEN_PRIVILEGES *new_st, DWORD len, PVOID prev, PVOID ret);

#define YL_HELPER static __attribute__((unused))

/* Basic freestanding memory & wide-string helpers */
YL_HELPER void yl_zero(void *p, DWORD n)
{
    volatile BYTE *b = (volatile BYTE *)p;
    while (n--) *b++ = 0u;
}

YL_HELPER void yl_copy(void *d, const void *s, DWORD n)
{
    BYTE *db = (BYTE *)d;
    const BYTE *sb = (const BYTE *)s;
    while (n--) *db++ = *sb++;
}

YL_HELPER DWORD yl_wlen(const WCHAR *s)
{
    DWORD n = 0u;
    if (!s) return 0u;
    while (s[n]) n++;
    return n;
}

YL_HELPER BOOL yl_weq_ci(const WCHAR *a, const WCHAR *b)
{
    if (!a || !b) return 0u;
    for (DWORD i = 0u; ; ++i) {
        WCHAR ca = a[i], cb = b[i];
        if (ca >= 'a' && ca <= 'z') ca = (WCHAR)(ca - 32u);
        if (cb >= 'a' && cb <= 'z') cb = (WCHAR)(cb - 32u);
        if (ca != cb) return 0u;
        if (ca == 0u) return 1u;
    }
}

/* ZH-03: Parse Windows command-line tokens honoring embedded quotes (argv[0] skipped)
 * and match standalone unquoted/quoted /flag or -flag tokens exactly. */
YL_HELPER BOOL yl_whas_flag_ci(const WCHAR *cmd, const char *flag_ascii)
{
    if (!cmd || !flag_ascii) return 0u;
    DWORD i = 0u;
    BOOL first_tok = 1u;
    while (cmd[i]) {
        while (cmd[i] == ' ' || cmd[i] == '\t') ++i;
        if (!cmd[i]) break;

        WCHAR tok[64];
        DWORD tlen = 0u;
        BOOL overflow = 0u;
        BOOL in_quote = 0u;
        while (cmd[i]) {
            WCHAR c = cmd[i];
            if (c == '"') {
                in_quote = !in_quote;
                ++i;
                continue;
            }
            if (!in_quote && (c == ' ' || c == '\t'))
                break;
            if (tlen + 1u < 64u) tok[tlen++] = c;
            else overflow = 1u;
            ++i;
        }
        tok[tlen] = 0u;
        if (first_tok) {
            first_tok = 0u;
            continue;
        }
        if (!overflow && tlen >= 2u && (tok[0] == '/' || tok[0] == '-')) {
            DWORD k = 0u;
            BOOL match = 1u;
            while (flag_ascii[k]) {
                WCHAR ca = tok[1u + k];
                WCHAR cb = (WCHAR)(BYTE)flag_ascii[k];
                if (ca >= 'a' && ca <= 'z') ca = (WCHAR)(ca - 32u);
                if (cb >= 'a' && cb <= 'z') cb = (WCHAR)(cb - 32u);
                if (ca != cb) { match = 0u; break; }
                ++k;
            }
            if (match && tok[1u + k] == 0u)
                return 1u;
        }
    }
    return 0u;
}

YL_HELPER void yl_wcpy(WCHAR *dst, const WCHAR *src, DWORD max_chars)
{
    DWORD i = 0u;
    if (!max_chars) return;
    while (src && src[i] && i + 1u < max_chars) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = 0u;
}

YL_HELPER void yl_wcat(WCHAR *dst, const WCHAR *src, DWORD max_chars)
{
    DWORD d = yl_wlen(dst);
    DWORD i = 0u;
    while (src && src[i] && d + 1u < max_chars)
        dst[d++] = src[i++];
    if (d < max_chars)
        dst[d] = 0u;
}

YL_HELPER void yl_wcat_ascii(WCHAR *dst, const char *src, DWORD max_chars)
{
    DWORD d = yl_wlen(dst);
    DWORD i = 0u;
    while (src && src[i] && d + 1u < max_chars)
        dst[d++] = (WCHAR)(BYTE)src[i++];
    if (d < max_chars)
        dst[d] = 0u;
}

YL_HELPER void yl_wcat_u32(WCHAR *dst, DWORD v, DWORD max_chars)
{
    char tmp[16];
    DWORD n = 0u;
    if (v == 0u) {
        yl_wcat_ascii(dst, "0", max_chars);
        return;
    }
    while (v > 0u && n < 15u) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    DWORD d = yl_wlen(dst);
    while (n > 0u && d + 1u < max_chars)
        dst[d++] = (WCHAR)(BYTE)tmp[--n];
    if (d < max_chars)
        dst[d] = 0u;
}

YL_HELPER void yl_wcat_s32(WCHAR *dst, LONG v, DWORD max_chars)
{
    if (v < 0) {
        yl_wcat_ascii(dst, "-", max_chars);
        yl_wcat_u32(dst, (DWORD)(-(v + 1)) + 1u, max_chars);
    } else {
        yl_wcat_u32(dst, (DWORD)v, max_chars);
    }
}

YL_HELPER void yl_wcat_hex(WCHAR *dst, DWORD v, DWORD digits, DWORD max_chars)
{
    static const char hx[] = "0123456789ABCDEF";
    char buf[12];
    if (digits > 8u) digits = 8u;
    for (DWORD i = 0u; i < digits; ++i)
        buf[i] = hx[(v >> ((digits - 1u - i) * 4u)) & 15u];
    buf[digits] = 0;
    yl_wcat_ascii(dst, buf, max_chars);
}

/* Classic Windows NT 4.0 3D drawing primitives */
YL_HELPER void yl_text_out(HDC hdc, INT x, INT y, const WCHAR *s)
{
    if (s && s[0])
        TextOutW(hdc, x, y, s, (INT)yl_wlen(s));
}

YL_HELPER void yl_fill_rect_clr(HDC hdc, INT x, INT y, INT w, INT h, COLORREF clr)
{
    RECT rc;
    rc.left = x; rc.top = y; rc.right = x + w; rc.bottom = y + h;
    HBRUSH br = CreateSolidBrush(clr);
    FillRect(hdc, &rc, br);
    DeleteObject(br);
}

YL_HELPER void yl_draw_bevel(HDC hdc, INT x, INT y, INT w, INT h, BOOL sunken, BOOL deep)
{
    RECT rc;
    rc.left = x; rc.top = y; rc.right = x + w; rc.bottom = y + h;
    if (deep) {
        DrawEdge(hdc, &rc, sunken ? EDGE_SUNKEN : EDGE_RAISED, BF_RECT);
    } else {
        DrawEdge(hdc, &rc, sunken ? EDGE_ETCHED : EDGE_BUMP, BF_RECT);
    }
}

YL_HELPER void yl_draw_group(HDC hdc, INT x, INT y, INT w, INT h, const WCHAR *title, HFONT font)
{
    RECT rc;
    rc.left = x; rc.top = y + 6; rc.right = x + w; rc.bottom = y + h;
    DrawEdge(hdc, &rc, EDGE_ETCHED, BF_RECT);

    if (title && title[0]) {
        HGDIOBJ oldf = SelectObject(hdc, font);
        DWORD face = GetSysColor(COLOR_3DFACE);
        SetBkMode(hdc, OPAQUE);
        SetBkColor(hdc, face);
        SetTextColor(hdc, GetSysColor(COLOR_BTNTEXT));
        WCHAR pad_t[96];
        yl_wcpy(pad_t, u" ", 96u);
        yl_wcat(pad_t, title, 92u);
        yl_wcat_ascii(pad_t, " ", 96u);
        TextOutW(hdc, x + 8, y, pad_t, (INT)yl_wlen(pad_t));
        SelectObject(hdc, oldf);
    }
}

YL_HELPER void yl_bind_window_icons(HWND hwnd, HANDLE inst)
{
    HANDLE hi32 = LoadImageW(inst, (const WCHAR *)(uintptr_t)1u, IMAGE_ICON, 32, 32, 0u);
    HANDLE hi16 = LoadImageW(inst, (const WCHAR *)(uintptr_t)1u, IMAGE_ICON, 16, 16, 0u);
    if (hi32) SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LONG)(uintptr_t)hi32);
    if (hi16) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LONG)(uintptr_t)hi16);
}

YL_HELPER void yl_draw_seg_bar(HDC hdc, INT x, INT y, INT w, INT h, DWORD filled, DWORD total)
{
    yl_fill_rect_clr(hdc, x, y, w, h, YL_CLR_WHITE);
    yl_draw_bevel(hdc, x, y, w, h, 1, 1);
    if (total == 0u || filled == 0u) return;
    if (filled > total) filled = total;
    INT inner_w = w - 6;
    INT seg_step = 11;
    INT max_segs = inner_w / seg_step;
    if (max_segs < 1) max_segs = 1;
    INT active_segs = (INT)((filled * (DWORD)max_segs + total / 2u) / total);
    HBRUSH br = CreateSolidBrush(YL_CLR_NAVY);
    for (INT i = 0; i < active_segs; ++i) {
        RECT r;
        r.left   = x + 3 + i * seg_step;
        r.top    = y + 3;
        r.right  = r.left + 9;
        r.bottom = y + h - 3;
        if (r.right > x + w - 3) r.right = x + w - 3;
        FillRect(hdc, &r, br);
    }
    DeleteObject(br);
}

YL_HELPER void yl_draw_status_bar(HDC hdc, INT win_w, INT y, const WCHAR *left_txt, const WCHAR *right_txt, HFONT font)
{
    INT rw = 136;
    INT lw = win_w - 16 - rw - 4;
    yl_fill_rect_clr(hdc, 8, y, lw, 20, YL_CLR_FACE);
    yl_draw_bevel(hdc, 8, y, lw, 20, 1, 0);
    yl_fill_rect_clr(hdc, 8 + lw + 4, y, rw, 20, YL_CLR_FACE);
    yl_draw_bevel(hdc, 8 + lw + 4, y, rw, 20, 1, 0);

    HGDIOBJ oldf = SelectObject(hdc, font);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, YL_CLR_DKSHADOW);
    if (left_txt)
        TextOutW(hdc, 14, y + 4, left_txt, (INT)yl_wlen(left_txt));
    if (right_txt)
        TextOutW(hdc, 8 + lw + 12, y + 4, right_txt, (INT)yl_wlen(right_txt));
    SelectObject(hdc, oldf);
}

YL_HELPER BOOL yl_reboot_windows(void)
{
    HANDLE tok = 0;
    if (OpenProcessToken(GetCurrentProcess(), 0x28u, &tok)) {
        YL_LUID luid;
        yl_zero(&luid, sizeof(luid));
        if (LookupPrivilegeValueW(0, u"SeShutdownPrivilege", &luid)) {
            YL_TOKEN_PRIVILEGES tp;
            tp.PrivilegeCount = 1u;
            tp.LuidLow        = luid.LowPart;
            tp.LuidHigh       = luid.HighPart;
            tp.Attributes     = 0x00000002u;
            AdjustTokenPrivileges(tok, 0, &tp, sizeof(tp), 0, 0);
        }
        CloseHandle(tok);
    }
    return ExitWindowsEx(EWX_REBOOT, 0u);
}

#endif /* YL_WIN32_GUI_H */
