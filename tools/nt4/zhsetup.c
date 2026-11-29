/* Display data installer. No system binary or existing registry value is replaced. */
#include "win32_min.h"
#include "payload.h"

typedef struct { DWORD magic,version,files,regs,complete,crc; } State;
static State state;
static char target[3][260],source[3][260],state_path[260],temp_path[260];
static const char *keys[3]={"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts",
                         "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts",
                         "SYSTEM\\CurrentControlSet\\Control\\Nls\\CodePage"};
static const char *values[3]={"NT4 Chinese Display 0.1 SimSun (TrueType)",
                             "NT4 Chinese Display 0.1 NSimSun (TrueType)","936"};
static const char *data[3]={"YLCHS01.TTF","YLCHS02.TTF","c_936.nls"};
static const DWORD sizes[3]={FONT_SIZE,NFONT_SIZE,NLS_SIZE};
static const DWORD crcs[3]={FONT_CRC,NFONT_CRC,NLS_CRC};
static BYTE buffer[16384];
static HKEY reg[3];

static void say(const char *s) { DWORD n; WriteFile(GetStdHandle((DWORD)-11),s,slen(s),&n,NULL); }
static void number(DWORD x) { char b[12]; DWORD n=10; b[11]=0; do{b[n--]=(char)('0'+x%10);x/=10;}while(x); say(b+n+1); }
static int error(const char *s) { say("ERROR: ");say(s);say("\r\n");return 0; }
static DWORD crc_step(DWORD c,const BYTE *p,DWORD n) {
    DWORD i; while(n--){c^=*p++;for(i=0;i<8;i++)c=(c>>1)^(0xedb88320u & (0u-(c&1)));}return c;
}
static int file_matches(const char *path,DWORD size,DWORD crc) {
    DWORD n,total=0,c=~0u; BOOL ok;
    HANDLE h=CreateFileA(path,0x80000000u,1,NULL,3,0,NULL);
    if(h==INVALID_HANDLE)return 0;
    do {ok=ReadFile(h,buffer,sizeof(buffer),&n,NULL);if(!ok)break;
        total+=n;c=crc_step(c,buffer,n);if(total>size){ok=0;break;}
    }while(n);
    CloseHandle(h);return ok && total==size && (c^~0u)==crc;
}
/* Returns 0 absent, 1 identical, -1 conflict/error. */
static int registry_state(int i) {
    BYTE b[260];DWORD type=0,n=sizeof(b);LONG e;
    e=RegQueryValueExA(reg[i],values[i],NULL,&type,b,&n);
    if(e==2)return 0;
    if(e || type!=1 || n!=slen(data[i])+1)return -1;
    return equal((char *)b,data[i])?1:-1;
}
static int save_state(void) {
    DWORD n;BOOL ok;HANDLE h;
    state.crc=crc_step(~0u,(BYTE *)&state,sizeof(state)-4)^~0u;
    h=CreateFileA(temp_path,0x40000000u,0,NULL,2,0,NULL);
    if(h==INVALID_HANDLE)return error("Cannot write transaction state");
    ok=WriteFile(h,&state,sizeof(state),&n,NULL) && n==sizeof(state) && FlushFileBuffers(h);
    CloseHandle(h);
    if(!ok || !MoveFileExA(temp_path,state_path,9))return error("Cannot commit transaction state");
    return 1;
}
/* 0 absent, 1 valid, -1 invalid/unreadable. */
static int load_state(void) {
    HANDLE h;DWORD n;BOOL ok;
    h=CreateFileA(state_path,0x80000000u,1,NULL,3,0,NULL);
    if(h==INVALID_HANDLE)return GetLastError()==2?0:-1;
    ok=ReadFile(h,&state,sizeof(state),&n,NULL);CloseHandle(h);
    if(!ok || n!=sizeof(state) || state.magic!=0x31485a4eu || state.version!=2 ||
       state.files>7 || state.regs>7 || state.complete>1 ||
       state.crc!=(crc_step(~0u,(BYTE *)&state,sizeof(state)-4)^~0u))return -1;
    return 1;
}
static int status(void) {
    int i,ok=1;
    for(i=0;i<3;i++) {
        int good=file_matches(target[i],sizes[i],crcs[i]) && registry_state(i)==1;
        say(i==0?"SimSun data/registration: ":i==1?"NSimSun data/registration: ":"CP936 data/registration: ");
        say(good?"OK\r\n":"MISSING or DIFFERENT\r\n"); if(!good)ok=0;
    }
    say("Default ANSI code page: ");number(GetACP());say(" (not changed by this package)\r\n");
    return ok;
}
static int remove_package(void) {
    int i,rs,pending=0;DWORD bit,attr;
    state.complete=0;if(!save_state())return 0;
    /* Check all ownership records before deleting anything. */
    for(i=0;i<3;i++) {
        bit=1u<<i;rs=registry_state(i);
        if((state.regs&bit) && rs<0)return error("Registered value changed; preserve it and the payload");
        if(state.files&bit) {
            attr=GetFileAttributesA(target[i]);
            if(attr==~0u && GetLastError()!=2)return error("Cannot inspect owned file; preserve ownership record");
            if(attr!=~0u && !file_matches(target[i],sizes[i],crcs[i]))return error("Installed file changed; preserve it");
        }
    }
    RemoveFontResourceA(target[0]);RemoveFontResourceA(target[1]);
    /* Unregister every owned resource before attempting file deletion. A
     * boot-loaded font can remain mapped; one restart must release them all. */
    for(i=0;i<3;i++) {
        bit=1u<<i;
        if(state.regs&bit) {
            rs=registry_state(i);
            if(rs==1 && RegDeleteValueA(reg[i],values[i]))return error("Cannot remove owned registry value");
            if(RegFlushKey(reg[i]))return error("Cannot flush registry");
            state.regs&=~bit;if(!save_state())return 0;
        }
    }
    for(i=0;i<3;i++) {
        bit=1u<<i;
        if(state.files&bit) {
            attr=GetFileAttributesA(target[i]);
            if(attr==~0u && GetLastError()!=2)return error("Cannot inspect owned file; preserve ownership record");
            if(attr!=~0u && (attr&1) && !SetFileAttributesA(target[i],(attr&~1u)?attr&~1u:0x80u))
                return error("Cannot clear read-only flag on package-owned file");
            if(attr!=~0u && !DeleteFileA(target[i])) {
                attr=GetLastError();say("Pending removal: ");say(target[i]);say(" (Win32 ");number(attr);say(")\r\n");pending=1;continue;
            }
            state.files&=~bit;if(!save_state())return 0;
        }
    }
    PostMessageA((HWND)0xffff,0x1d,0,0);
    if(pending){say("Close applications, restart Windows, then run ZHSETUP remove again.\r\n");return 0;}
    if(!DeleteFileA(state_path))return error("Cannot remove transaction state");
    say("Removed package-owned files and registrations. Existing items were preserved.\r\n");return 1;
}
static int install(void) {
    int i,rs;DWORD bit,attr;
    for(i=0;i<3;i++) {
        if(!file_matches(source[i],sizes[i],crcs[i]))return error("Source payload missing or corrupt");
        attr=GetFileAttributesA(target[i]);
        if(attr==~0u && GetLastError()!=2)return error("Cannot inspect target file");
        if(attr!=~0u && !file_matches(target[i],sizes[i],crcs[i]))return error("Different target file already exists");
        if(registry_state(i)<0)return error("Registry mapping conflicts with package; nothing changed");
    }
    zero(&state,sizeof(state));state.magic=0x31485a4eu;state.version=2;
    if(!save_state())return 0;
    for(i=0;i<3;i++) {
        bit=1u<<i;
        if(GetFileAttributesA(target[i])==~0u) {
            state.files|=bit;if(!save_state())return 0;
            if(!CopyFileA(source[i],target[i],1)) {
                /* A racing pre-existing file is not ours. Other failures may
                 * leave a partial copy: keep its ownership record and refuse
                 * automatic deletion unless the original payload matches. */
                attr=GetLastError();
                if(attr==80 || attr==183){state.files&=~bit;save_state();}
                return error("Copy failed; run remove. Partial files require inspection before cleanup");
            }
            if(!file_matches(target[i],sizes[i],crcs[i]))return error("Copied payload verification failed");
            attr=GetFileAttributesA(target[i]);
            if(attr==~0u || ((attr&1) && !SetFileAttributesA(target[i],(attr&~1u)?attr&~1u:0x80u)))
                return error("Cannot clear CD-ROM read-only attribute on new payload; run remove");
        }
        rs=registry_state(i);
        if(rs<0)return error("Registry changed during install; run ZHSETUP remove");
        if(rs==0) {
            state.regs|=bit;if(!save_state())return 0;
            if(RegSetValueExA(reg[i],values[i],0,1,(const BYTE *)data[i],slen(data[i])+1) || RegFlushKey(reg[i]))
                return error("Registration failed; run ZHSETUP remove before retrying");
        }
    }
    for(i=0;i<2;i++)if(!AddFontResourceA(target[i]))
        return error("GDI did not load a font; run ZHSETUP remove");
    state.complete=1;if(!save_state())return 0;
    PostMessageA((HWND)0xffff,0x1d,0,0);
    say("Installed NT4 Chinese Display 0.1. Restart Windows before acceptance testing.\r\n");
    say("Run ZHTEST.EXE for Unicode/GBK rendering. System UI remains English.\r\n");
    return status();
}
void mainCRTStartup(void) {
    char win[260],sys[260],exe[260],verb[16],*cmd;DWORD n,access;OSVERSION os;HANDLE lock;int i,action=0,st,ok;
    zero(&os,sizeof(os));os.size=sizeof(os);
    if(!GetVersionExA(&os) || os.major!=4 || os.minor!=0 || os.platform!=2){say("Requires Windows NT 4.0 MIPS.\r\n");ExitProcess(2);}
    cmd=GetCommandLineA();if(*cmd=='"'){cmd++;while(*cmd && *cmd!='"')cmd++;if(*cmd)cmd++;}
    else while(*cmd && *cmd!=' ')cmd++;
    while(*cmd==' ' || *cmd=='\t')cmd++;
    n=0;
    while(*cmd && *cmd!=' ' && *cmd!='\t' && n<sizeof(verb)-1)verb[n++]=*cmd++;
    verb[n]=0;
    while(*cmd==' ' || *cmd=='\t')cmd++;
    if(*cmd)verb[0]=0;
    cmd=verb;
    if(equal(cmd,"install"))action=1;else if(equal(cmd,"remove"))action=2;
    else if(!equal(cmd,"status")){say("Usage: ZHSETUP install | status | remove\r\n");ExitProcess(2);}
    lock=CreateMutexA(NULL,0,"NT4ChineseDisplay01Installer");
    if(!lock || GetLastError()==183){say("Another installer instance is active.\r\n");ExitProcess(2);}
    n=GetWindowsDirectoryA(win,sizeof(win));if(!n || n>=sizeof(win))ExitProcess(2);
    n=GetSystemDirectoryA(sys,sizeof(sys));if(!n || n>=sizeof(sys))ExitProcess(2);
    n=GetModuleFileNameA(NULL,exe,sizeof(exe));if(!n || n>=sizeof(exe))ExitProcess(2);
    while(n && exe[n-1]!='\\')n--;
    if(!n)ExitProcess(2);
    exe[n-1]=0;
    if(!join(target[0],win,"Fonts\\YLCHS01.TTF") || !join(target[1],win,"Fonts\\YLCHS02.TTF") ||
       !join(target[2],sys,"c_936.nls") ||
       !join(source[0],exe,"SIMSUN.TTF") || !join(source[1],exe,"NSIMSUN.TTF") ||
       !join(source[2],exe,"C_936.NLS") ||
       !join(state_path,win,"NT4ZH01.DAT") || !join(temp_path,win,"NT4ZH01.TMP"))ExitProcess(2);
    access=action?0x2001fu:0x20019u;
    for(i=0;i<3;i++)if(RegOpenKeyExA(HKLM,keys[i],0,access,&reg[i])){say("Cannot open registry. Install/remove require Administrator.\r\n");ExitProcess(2);}
    st=load_state();
    if(st<0){say("State is old or damaged. Remove an earlier preview with its original installer.\r\n");ExitProcess(2);}
    if(!action)ok=status();
    else if(action==2){if(st)ok=remove_package();else{say("No package transaction found; nothing removed.\r\n");ok=1;}}
    else if(st){if(state.complete){say("Already installed; checking existing installation.\r\n");ok=status();}
        else{say("Incomplete installation/removal. Run ZHSETUP remove, then retry.\r\n");ok=0;}}
    else ok=install();
    for(i=0;i<3;i++)RegCloseKey(reg[i]);
    CloseHandle(lock);ExitProcess(ok?0:1);
}
