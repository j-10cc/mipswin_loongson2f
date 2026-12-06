/* Toggle the Explorer desktop icon label background on Windows NT 4.0. */
#include "yl_win32_gui.h"

#define LVM_GETTEXTBKCOLOR 0x1025u
#define LVM_SETTEXTBKCOLOR 0x1026u
#define CLR_NONE 0xffffffffu
#define COLOR_BACKGROUND 1
#define SMTO_ABORTIFHUNG 0x0002u
#define RDW_INVALIDATE 0x0001u
#define RDW_ERASE 0x0004u
#define DESKTOP_WAIT_MS 30000u
#define RETRY_DELAY_MS 250u

extern DWORD GetTickCount(void);

extern HWND FindWindowExW(HWND parent, HWND after, const WCHAR *class_name,
                          const WCHAR *title);
extern LONG SendMessageTimeoutW(HWND hwnd, UINT message, UINT wparam, LONG lparam,
                                 UINT flags, UINT milliseconds, DWORD *result);
extern HANDLE GetPropW(HWND hwnd, const WCHAR *name);
extern BOOL SetPropW(HWND hwnd, const WCHAR *name, HANDLE value);
extern HANDLE RemovePropW(HWND hwnd, const WCHAR *name);
extern BOOL RedrawWindow(HWND hwnd, const RECT *rect, HANDLE region, UINT flags);

static const WCHAR saved_color[] = u"Yeeloong.DeskText.TextBkColor";

enum background_mode {
    TOGGLE,
    ENABLE,
    RESTORE
};

static HWND desktop_icons(void)
{
    HWND desktop = FindWindowExW(0, 0, u"Progman", 0);
    if (!desktop)
        return 0;

    HWND view = FindWindowExW(desktop, 0, u"SHELLDLL_DefView", 0);
    if (!view)
        return 0;

    return FindWindowExW(view, 0, u"SysListView32", 0);
}

static BOOL set_background(HWND icons, enum background_mode *mode)
{
    DWORD current;
    DWORD result;
    DWORD next;

    if (!SendMessageTimeoutW(icons, LVM_GETTEXTBKCOLOR, 0, 0,
                             SMTO_ABORTIFHUNG, 2000, &current))
        return 0;

    /* Keep the same target if a message times out and we retry. */
    if (*mode == TOGGLE)
        *mode = current == CLR_NONE ? RESTORE : ENABLE;
    if ((*mode == ENABLE) == (current == CLR_NONE))
        return 1;

    if (*mode == RESTORE) {
        uintptr_t value = (uintptr_t)GetPropW(icons, saved_color);
        next = value ? (DWORD)(value - 1) : GetSysColor(COLOR_BACKGROUND);
    } else {
        /* Keep the original color on this view, including black (COLORREF 0). */
        if (!SetPropW(icons, saved_color, (HANDLE)((uintptr_t)current + 1)))
            return 0;
        next = CLR_NONE;
    }

    if (!SendMessageTimeoutW(icons, LVM_SETTEXTBKCOLOR, 0, (LONG)next,
                             SMTO_ABORTIFHUNG, 2000, &result) || !result)
        return 0;

    if (next != CLR_NONE)
        RemovePropW(icons, saved_color);
    RedrawWindow(icons, 0, 0, RDW_INVALIDATE | RDW_ERASE);
    return 1;
}

static BOOL is_space(WCHAR ch)
{
    return ch == ' ' || ch == '\t';
}

static const WCHAR *arguments(void)
{
    const WCHAR *arg = GetCommandLineW();
    if (*arg == '"') {
        ++arg;
        while (*arg && *arg != '"')
            ++arg;
        if (*arg)
            ++arg;
    } else {
        while (*arg && !is_space(*arg))
            ++arg;
    }

    while (is_space(*arg))
        ++arg;
    return arg;
}

void mainCRTStartup(void)
{
    const WCHAR *arg = arguments();
    BOOL enable_only = 0;
    if (arg[0] == '/' && (arg[1] == 'o' || arg[1] == 'O') &&
        (arg[2] == 'n' || arg[2] == 'N')) {
        arg += 3;
        while (is_space(*arg))
            ++arg;
        enable_only = !*arg;
    }
    if (*arg) {
        MessageBoxW(0, u"Usage: DESKTEXT.EXE [/on]",
                    u"Desktop Icon Labels", MB_OK | MB_ICONERROR);
        ExitProcess(2);
        return;
    }

    enum background_mode mode = enable_only ? ENABLE : TOGGLE;
    DWORD started = GetTickCount();
    HWND icons;
    do {
        icons = desktop_icons();
        if (icons && set_background(icons, &mode)) {
            ExitProcess(0);
            return;
        }
        Sleep(RETRY_DELAY_MS);
    } while (GetTickCount() - started < DESKTOP_WAIT_MS);

    if (!enable_only) {
        MessageBoxW(0, icons ? u"Could not change the desktop icon label background."
                            : u"The Explorer desktop icon view was not found.",
                    u"Desktop Icon Labels", MB_OK | MB_ICONERROR);
    }
    ExitProcess(1);
}
