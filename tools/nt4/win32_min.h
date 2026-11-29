/* NT4 Win32 declarations for the project's freestanding MIPS o32 PE builder. */
#ifndef WIN32_MIN_H
#define WIN32_MIN_H
typedef unsigned int DWORD;
typedef unsigned short WORD;
typedef unsigned char BYTE;
typedef unsigned short WCHAR;
typedef int BOOL;
typedef void *HANDLE;
typedef HANDLE HWND;
typedef HANDLE HDC;
typedef HANDLE HKEY;
typedef int LONG;
#define NULL ((void *)0)
#define INVALID_HANDLE ((HANDLE)-1)
#define HKLM ((HKEY)0x80000002u)
typedef struct { DWORD size,major,minor,build,platform; char service[128]; } OSVERSION;
extern HANDLE GetStdHandle(DWORD);
extern BOOL WriteFile(HANDLE,const void *,DWORD,DWORD *,void *);
extern BOOL ReadFile(HANDLE,void *,DWORD,DWORD *,void *);
extern HANDLE CreateFileA(const char *,DWORD,DWORD,void *,DWORD,DWORD,HANDLE);
extern BOOL CloseHandle(HANDLE);
extern BOOL FlushFileBuffers(HANDLE);
extern DWORD GetLastError(void);
extern BOOL GetVersionExA(OSVERSION *);
extern DWORD GetWindowsDirectoryA(char *,DWORD);
extern DWORD GetSystemDirectoryA(char *,DWORD);
extern DWORD GetModuleFileNameA(HANDLE,char *,DWORD);
extern HANDLE GetModuleHandleA(const char *);
extern char *GetCommandLineA(void);
extern void ExitProcess(DWORD);
extern DWORD GetFileAttributesA(const char *);
extern BOOL SetFileAttributesA(const char *,DWORD);
extern BOOL CopyFileA(const char *,const char *,BOOL);
extern BOOL DeleteFileA(const char *);
extern BOOL MoveFileExA(const char *,const char *,DWORD);
extern HANDLE CreateMutexA(void *,BOOL,const char *);
extern DWORD GetACP(void);
extern BOOL IsValidCodePage(DWORD);
extern int MultiByteToWideChar(DWORD,DWORD,const char *,int,WCHAR *,int);
extern int WideCharToMultiByte(DWORD,DWORD,const WCHAR *,int,char *,int,const char *,BOOL *);
extern LONG RegOpenKeyExA(HKEY,const char *,DWORD,DWORD,HKEY *);
extern LONG RegCloseKey(HKEY);
extern LONG RegQueryValueExA(HKEY,const char *,DWORD *,DWORD *,BYTE *,DWORD *);
extern LONG RegSetValueExA(HKEY,const char *,DWORD,DWORD,const BYTE *,DWORD);
extern LONG RegDeleteValueA(HKEY,const char *);
extern LONG RegFlushKey(HKEY);
extern int AddFontResourceA(const char *);
extern BOOL RemoveFontResourceA(const char *);
extern BOOL PostMessageA(HWND,DWORD,DWORD,LONG);
static inline DWORD slen(const char *s) { DWORD n=0; while(s[n])n++; return n; }
static inline int equal(const char *a,const char *b) { while(*a && *a==*b){a++;b++;} return *a==*b; }
static inline void zero(void *p,DWORD n) { BYTE *q=p; while(n--)*q++=0; }
static inline int join(char *out,const char *dir,const char *name) {
    DWORD a=slen(dir),b=slen(name),i;
    if(a+b+2>=260)return 0;
    for(i=0;i<a;i++)out[i]=dir[i];
    if(a && out[a-1]!='\\')out[a++]='\\';
    for(i=0;i<=b;i++)out[a+i]=name[i];
    return 1;
}
#endif
