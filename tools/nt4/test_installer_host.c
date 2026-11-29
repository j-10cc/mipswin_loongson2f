/* Host-side fault/ownership tests for the real installer source.
 * These mocks exercise transaction policy, NOT MIPS ABI or NT4 compatibility.
 */
#include "zhsetup.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>
#include <setjmp.h>
#include <assert.h>

static char root[260],command[300],regdata[3][260];
static DWORD last_error,exit_code;
static int fail_font,deny_owned,fail_copy,locked_font;
static jmp_buf exited;
static void native_path(char *out,const char *in) {
    while(*in){*out++=*in=='\\'?'/':*in;in++;}*out=0;
}
static void seterr(void){last_error=errno==ENOENT?2:errno==EACCES?5:errno==EEXIST?80:1;}
static int fdof(HANDLE h){return (int)(intptr_t)h-1;}
HANDLE GetStdHandle(DWORD n){(void)n;return (HANDLE)(intptr_t)2;}
BOOL WriteFile(HANDLE h,const void *p,DWORD n,DWORD *done,void *o){
    ssize_t r;(void)o;r=write(fdof(h),p,n);*done=r<0?0:(DWORD)r;if(r<0)seterr();return r>=0;
}
BOOL ReadFile(HANDLE h,void *p,DWORD n,DWORD *done,void *o){
    ssize_t r;(void)o;r=read(fdof(h),p,n);*done=r<0?0:(DWORD)r;if(r<0)seterr();return r>=0;
}
HANDLE CreateFileA(const char *p,DWORD access,DWORD share,void *sa,DWORD mode,DWORD attrs,HANDLE t){
    char path[520];int f;(void)share;(void)sa;(void)attrs;(void)t;native_path(path,p);
    f=open(path,access==0x80000000u?O_RDONLY:O_WRONLY|(mode==2?O_CREAT|O_TRUNC:0),0600);
    if(f<0){seterr();return INVALID_HANDLE;}return (HANDLE)(intptr_t)(f+1);
}
BOOL CloseHandle(HANDLE h){if(h==(HANDLE)1000)return 1;return close(fdof(h))==0;}
BOOL FlushFileBuffers(HANDLE h){return fsync(fdof(h))==0;}
DWORD GetLastError(void){return last_error;}
BOOL GetVersionExA(OSVERSION *v){v->major=4;v->minor=0;v->platform=2;return 1;}
DWORD GetWindowsDirectoryA(char *p,DWORD n){(void)n;strcpy(p,root);strcat(p,"/win");return strlen(p);}
DWORD GetSystemDirectoryA(char *p,DWORD n){(void)n;strcpy(p,root);strcat(p,"/sys");return strlen(p);}
DWORD GetModuleFileNameA(HANDLE h,char *p,DWORD n){(void)h;(void)n;strcpy(p,root);strcat(p,"/pkg\\ZHSETUP.EXE");return strlen(p);}
char *GetCommandLineA(void){return command;}
void ExitProcess(DWORD code){exit_code=code;longjmp(exited,1);}
DWORD GetFileAttributesA(const char *p){
    char path[520];struct stat s;native_path(path,p);
    if(deny_owned && strstr(path,"YLCHS01.TTF")){last_error=5;return ~0u;}
    if(stat(path,&s)){seterr();return ~0u;}return (s.st_mode&S_IWUSR)?0:1;
}
BOOL SetFileAttributesA(const char *p,DWORD a){char s[520];native_path(s,p);return chmod(s,(a&1)?0400:0600)==0;}
BOOL CopyFileA(const char *from,const char *to,BOOL exclusive){
    char a[520],b[520],buf[32768];int in,out;ssize_t n;native_path(a,from);native_path(b,to);
    in=open(a,O_RDONLY);if(in<0){seterr();return 0;}
    out=open(b,O_WRONLY|O_CREAT|(exclusive?O_EXCL:O_TRUNC),0600);
    if(out<0){seterr();close(in);return 0;}
    if(fail_copy){assert(write(out,"partial",7)==7);close(in);close(out);last_error=112;return 0;}
    while((n=read(in,buf,sizeof(buf)))>0)assert(write(out,buf,n)==n);
    close(in);close(out);return n==0;
}
BOOL DeleteFileA(const char *p){char s[520];native_path(s,p);if(locked_font && strstr(s,"YLCHS01.TTF")){last_error=32;return 0;}if(GetFileAttributesA(p)==1){last_error=5;return 0;}if(unlink(s)){seterr();return 0;}return 1;}
BOOL MoveFileExA(const char *a,const char *b,DWORD f){char x[520],y[520];(void)f;native_path(x,a);native_path(y,b);if(rename(x,y)){seterr();return 0;}return 1;}
HANDLE CreateMutexA(void *sa,BOOL owned,const char *name){(void)sa;(void)owned;(void)name;last_error=0;return (HANDLE)1000;}
DWORD GetACP(void){return 1252;}
LONG RegOpenKeyExA(HKEY key,const char *s,DWORD opt,DWORD access,HKEY *out){
    (void)key;(void)opt;(void)access;*out=(HKEY)(intptr_t)(strstr(s,"CodePage")?2:1);return 0;
}
LONG RegCloseKey(HKEY key){(void)key;return 0;}
static int regindex(HKEY key,const char *name){return key==(HKEY)2?2:(strstr(name,"NSimSun")?1:0);}
LONG RegQueryValueExA(HKEY key,const char *name,DWORD *r,DWORD *type,BYTE *b,DWORD *len){
    char *v=regdata[regindex(key,name)];(void)name;(void)r;if(!*v)return 2;
    *type=1;if(*len<strlen(v)+1)return 234;*len=strlen(v)+1;memcpy(b,v,*len);return 0;
}
LONG RegSetValueExA(HKEY key,const char *name,DWORD r,DWORD type,const BYTE *b,DWORD len){
    (void)name;(void)r;(void)type;memcpy(regdata[regindex(key,name)],b,len);return 0;
}
LONG RegDeleteValueA(HKEY key,const char *name){(void)name;regdata[regindex(key,name)][0]=0;return 0;}
LONG RegFlushKey(HKEY key){(void)key;return 0;}
int AddFontResourceA(const char *p){(void)p;return fail_font?0:2;}
BOOL RemoveFontResourceA(const char *p){(void)p;return 1;}
BOOL PostMessageA(HWND w,DWORD m,DWORD a,LONG b){(void)w;(void)m;(void)a;(void)b;return 1;}

static void invoke(const char *verb,DWORD expected){
    snprintf(command,sizeof(command),"ZHSETUP.EXE %s",verb);
    if(!setjmp(exited))mainCRTStartup();
    if(exit_code!=expected){fprintf(stderr,"Unexpected exit %u for %s\n",exit_code,verb);abort();}
}
static int exists(const char *p){char s[520];native_path(s,p);return access(s,F_OK)==0;}
int main(int argc,char **argv){
    char dir[520],src[520];const char *names[]={"SIMSUN.TTF","NSIMSUN.TTF","C_936.NLS"};int i;
    assert(argc==2);strcpy(root,"/tmp/nt4zh-policy.XXXXXX");assert(mkdtemp(root));
    const char *dirs[]={"win","win/Fonts","sys","pkg"};
    for(i=0;i<4;i++){snprintf(dir,sizeof(dir),"%s/%s",root,dirs[i]);assert(!mkdir(dir,0700));}
    for(i=0;i<3;i++){snprintf(src,sizeof(src),"%s/%s",argv[1],names[i]);snprintf(dir,sizeof(dir),"%s/pkg/%s",root,names[i]);assert(CopyFileA(src,dir,1));}
    invoke("status",1);invoke("remove",0);invoke("install",0);invoke("install",0);
    invoke("status \t",0);invoke("install extra",2);
    assert(state.files==7 && state.regs==7 && state.complete==1);
    invoke("remove",0);assert(!exists(target[0]) && !exists(target[1]) && !exists(target[2]) && !exists(state_path));
    /* Shared NLS data and its original registration must survive removal. */
    assert(CopyFileA(source[2],target[2],1));assert(SetFileAttributesA(target[2],1));strcpy(regdata[2],"c_936.nls");
    invoke("install",0);assert(state.files==3 && state.regs==3);
    invoke("remove",0);assert(exists(target[2]) && !strcmp(regdata[2],"c_936.nls"));
    assert(GetFileAttributesA(target[2])==1);
    assert(SetFileAttributesA(target[2],0) && DeleteFileA(target[2]));regdata[2][0]=0;
    /* A conflicting mapping is detected before the font is copied. */
    strcpy(regdata[2],"other.nls");invoke("install",1);
    assert(!exists(target[0]) && !exists(state_path));regdata[2][0]=0;
    /* Partial copies remain tracked and cannot be mistaken for a complete font. */
    fail_copy=1;invoke("install",1);fail_copy=0;assert(state.files==1);
    invoke("remove",1);assert(exists(target[0]) && exists(state_path));
    assert(DeleteFileA(target[0]) && CopyFileA(source[0],target[0],1));invoke("remove",0);
    /* GDI failure leaves a recoverable transaction rather than success. */
    fail_font=1;invoke("install",1);assert(exists(state_path));
    invoke("install",1);fail_font=0;invoke("remove",0);assert(!exists(state_path));
    /* Access errors do not clear ownership or silently report removal. */
    invoke("install",0);deny_owned=1;invoke("remove",1);
    assert(state.files==7);deny_owned=0;invoke("remove",0);
    /* All mappings are removed even when the first font is still mapped. */
    invoke("install",0);locked_font=1;invoke("remove",1);
    assert(state.files==1 && state.regs==0);
    assert(!regdata[0][0] && !regdata[1][0] && !regdata[2][0]);
    locked_font=0;invoke("remove",0);
    /* CD-ROM copies may retain read-only attributes: only owned files change. */
    invoke("install",0);assert(SetFileAttributesA(target[0],1));invoke("remove",0);
    /* An externally changed owned file is preserved, not deleted. */
    invoke("install",0);native_path(dir,target[0]);FILE *f=fopen(dir,"ab");assert(f);fputc(0,f);fclose(f);
    invoke("remove",1);assert(exists(target[0]) && exists(state_path));
    assert(DeleteFileA(target[0]) && CopyFileA(source[0],target[0],1));invoke("remove",0);
    invoke("remove",0);invoke("nonsense",2);
    for(i=0;i<3;i++){snprintf(dir,sizeof(dir),"%s/pkg/%s",root,names[i]);assert(!unlink(dir));}
    for(i=3;i>=0;i--){snprintf(dir,sizeof(dir),"%s/%s",root,dirs[i]);assert(!rmdir(dir));}
    assert(!rmdir(root));puts("PASS: installer transaction/ownership host tests (not NT4 runtime)");return 0;
}
