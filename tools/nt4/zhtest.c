/* Native MIPS Unicode/CP936 display acceptance application. */
#include "win32_min.h"
#include "sample.h"
typedef struct { LONG left,top,right,bottom; } RECT;
typedef struct { HDC dc; BOOL erase; RECT rect; BOOL restore,update; BYTE reserved[32]; } PAINT;
typedef struct { HWND hwnd;DWORD message,wparam;LONG lparam;DWORD time;LONG x,y; } MSG;
typedef LONG (*WNDPROC)(HWND,DWORD,DWORD,LONG);
typedef struct { DWORD style;WNDPROC proc;int cls,extra;HANDLE instance,icon,cursor,background;const char *menu,*name; } CLASS;
extern WORD RegisterClassA(const CLASS *);
extern HWND CreateWindowExA(DWORD,const char *,const char *,DWORD,int,int,int,int,HWND,HANDLE,HANDLE,void *);
extern LONG DefWindowProcA(HWND,DWORD,DWORD,LONG);
extern BOOL ShowWindow(HWND,int);
extern BOOL UpdateWindow(HWND);
extern BOOL GetMessageA(MSG *,HWND,DWORD,DWORD);
extern BOOL TranslateMessage(const MSG *);
extern LONG DispatchMessageA(const MSG *);
extern void PostQuitMessage(int);
extern HDC BeginPaint(HWND,PAINT *);
extern BOOL EndPaint(HWND,const PAINT *);
extern HANDLE LoadCursorA(HANDLE,const char *);
extern HANDLE CreateFontW(int,int,int,int,int,DWORD,DWORD,DWORD,DWORD,DWORD,DWORD,DWORD,DWORD,const WCHAR *);
extern HANDLE SelectObject(HDC,HANDLE);
extern BOOL DeleteObject(HANDLE);
extern BOOL TextOutW(HDC,int,int,const WCHAR *,int);
extern BOOL TextOutA(HDC,int,int,const char *,int);
extern int GetTextFaceW(HDC,int,WCHAR *);
extern int SetBkMode(HDC,int);
extern DWORD GetTempPathA(DWORD,char *);
static const WCHAR simsun[]={'S','i','m','S','u','n',0};
static const WCHAR nsimsun[]={'N','S','i','m','S','u','n',0};
static WCHAR converted[128];
static int conversion_ok,draw_ok,face_ok;
static char logpath[260];
static DWORD ansi;
static int wequal(const WCHAR *a,const WCHAR *b) {while(*a && *a==*b){a++;b++;}return *a==*b;}
static void logline(HANDLE h,const char *s) {DWORD n;WriteFile(h,s,slen(s),&n,NULL);}
static void writelog(void) {
    HANDLE h=CreateFileA(logpath,0x40000000,1,NULL,2,0,NULL);char n[12];DWORD i=10,v=ansi;
    if(h==INVALID_HANDLE)return;
    n[11]=0;do{n[i--]=(char)('0'+v%10);v/=10;}while(v);
    logline(h,"NT4 Chinese Display 0.1 / native MIPS\r\nACP=");logline(h,n+i+1);logline(h,"\r\n");
    logline(h,conversion_ok?"CP936 roundtrip: PASS\r\n":"CP936 roundtrip: FAIL\r\n");
    logline(h,face_ok?"SimSun/NSimSun selected: PASS\r\n":"SimSun/NSimSun selected: FAIL\r\n");
    logline(h,draw_ok?"TextOutW calls: PASS\r\n":"TextOutW calls: FAIL\r\n");
    logline(h,"Inspect the displayed Chinese glyphs visually; API success alone is insufficient.\r\n");
    FlushFileBuffers(h);CloseHandle(h);
}
static void label(HDC dc,int y,const char *s) {TextOutA(dc,20,y,s,(int)slen(s));}
static int render(HDC dc,const WCHAR *face,int y,const WCHAR *s,int len,int height) {
    HANDLE font,old;WCHAR actual[64];int ok;
    font=CreateFontW(-height,0,0,0,400,0,0,0,134,0,0,0,0,face);
    if(!font){face_ok=0;return 0;}
    old=SelectObject(dc,font);zero(actual,sizeof(actual));
    if(!GetTextFaceW(dc,64,actual) || !wequal(face,actual))face_ok=0;
    ok=TextOutW(dc,20,y,s,len);SelectObject(dc,old);DeleteObject(font);return ok;
}
static LONG window_proc(HWND hwnd,DWORD msg,DWORD wp,LONG lp) {
    PAINT p;HDC dc;
    if(msg==2){PostQuitMessage(conversion_ok && draw_ok && face_ok?0:1);return 0;}
    if(msg!=15)return DefWindowProcA(hwnd,msg,wp,lp);
    dc=BeginPaint(hwnd,&p);SetBkMode(dc,1);face_ok=1;draw_ok=1;
    label(dc,16,"NT4 MIPS Chinese Display 0.1 - original English system UI");
    label(dc,48,"Unicode / SimSun:");
    draw_ok &= render(dc,simsun,72,sample,SAMPLE_LEN,26);
    label(dc,124,"Unicode / NSimSun:");
    draw_ok &= render(dc,nsimsun,148,sample,SAMPLE_LEN,24);
    label(dc,200,"GBK explicitly decoded using CP936 / SimSun:");
    if(conversion_ok)draw_ok &= render(dc,simsun,224,converted,SAMPLE_LEN,26);
    else label(dc,224,"CP936 conversion failed. Install package, restart Windows, and retry.");
    label(dc,282,conversion_ok?"CP936 byte-for-byte roundtrip: PASS":"CP936 byte-for-byte roundtrip: FAIL");
    label(dc,306,face_ok?"Both requested font faces selected: PASS":"Font selection: FAIL (fallback font)");
    label(dc,330,"Result log:");TextOutA(dc,108,330,logpath,(int)slen(logpath));
    label(dc,360,"No IME, translated UI, or system ANSI-code-page changes are included.");
    EndPaint(hwnd,&p);writelog();return 0;
}
void mainCRTStartup(void) {
    CLASS cls;HWND window;MSG msg;char back[256],tmp[260];BOOL used=0;int n,i;DWORD len;
    ansi=GetACP();
    n=MultiByteToWideChar(936,0,gbk,GBK_LEN,converted,128);
    conversion_ok=(n==SAMPLE_LEN);
    for(i=0;i<SAMPLE_LEN && conversion_ok;i++)if(sample[i]!=converted[i])conversion_ok=0;
    n=WideCharToMultiByte(936,0,converted,SAMPLE_LEN,back,sizeof(back),NULL,&used);
    if(n!=GBK_LEN || used)conversion_ok=0;
    for(i=0;i<GBK_LEN && conversion_ok;i++)if(back[i]!=gbk[i])conversion_ok=0;
    len=GetTempPathA(sizeof(tmp),tmp);if(!len || len>=sizeof(tmp) || !join(logpath,tmp,"NT4ZH-TEST.TXT"))ExitProcess(2);
    zero(&cls,sizeof(cls));cls.proc=window_proc;cls.instance=GetModuleHandleA(NULL);
    cls.cursor=LoadCursorA(NULL,(const char *)32512);cls.background=(HANDLE)6;cls.name="NT4ChineseDisplayTest01";
    if(!RegisterClassA(&cls))ExitProcess(2);
    window=CreateWindowExA(0,cls.name,"NT4 MIPS Chinese Display Test",0x00cf0000,20,20,760,440,NULL,NULL,cls.instance,NULL);
    if(!window)ExitProcess(2);
    ShowWindow(window,5);UpdateWindow(window);
    while((n=GetMessageA(&msg,NULL,0,0))>0){TranslateMessage(&msg);DispatchMessageA(&msg);}
    ExitProcess(n<0?2:msg.wparam);
}
