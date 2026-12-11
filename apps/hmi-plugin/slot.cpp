// the slot the plugin runs from (slot-a / slot-b) and the slot chosen for the next start
#include "apps/hmi-plugin/slot.hpp"
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
namespace hmi_plugin {
namespace {
char g_slotDir[128];
}
char g_slot=0;
void slotFind() {
    g_slot=0;
    char b[64]={0};
    const int fd=open(kSlotInfo,O_RDONLY);
    if(fd>=0){if(read(fd,b,sizeof(b)-1)<0)b[0]=0;close(fd);}
    const char* r=strstr(b,"running=");
    if(r&&(r[8]=='a'||r[8]=='b'))g_slot=r[8];
    if(g_slot)snprintf(g_slotDir,sizeof(g_slotDir),"%sslot-%c/",kPkgDir,g_slot);
    else snprintf(g_slotDir,sizeof(g_slotDir),"%s",kPkgDir);
}
void slotPath(const char* name,char* out,size_t size) { snprintf(out,size,"%s%s",g_slotDir,name); }
bool slotHas(char slot,const char* name) {
    char p[160];snprintf(p,sizeof(p),"%sslot-%c/%s",kPkgDir,slot,name);
    return access(p,F_OK)==0;
}
// the slot file: a or b as aa_loader.c reads it, a when missing or unreadable
char slotSelected() {
    char p[160];snprintf(p,sizeof(p),"%sslot",kPkgDir);
    char b[16]={0};
    const int fd=open(p,O_RDONLY);
    if(fd<0)return 'a';
    const int n=read(fd,b,sizeof(b)-1);close(fd);
    for(int i=0;i<n;++i){if(b[i]=='b'||b[i]=='B')return 'b';if(b[i]=='a'||b[i]=='A')return 'a';}
    return 'a';
}
// "Reboot and use slot A / B": the slot file (replaced in one step) and that slot's mark cleared (another try)
void slotChoose(char slot) {
    char p[160],t[168];
    snprintf(p,sizeof(p),"%sslot",kPkgDir);snprintf(t,sizeof(t),"%s.tmp",p);
    const int fd=open(t,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd>=0){
        const char b[2]={slot,'\n'};
        const bool ok=write(fd,b,2)==2;
        close(fd);
        if(ok)rename(t,p); else unlink(t);
    }
    const char* const marks[]={kSlotMark,kSlotKeyoff,kSlotRetry};
    for(unsigned i=0;i<sizeof(marks)/sizeof(marks[0]);++i){
        snprintf(p,sizeof(p),"%sslot-%c/%s",kPkgDir,slot,marks[i]);
        unlink(p);
    }
}
// first line of the slot's version file (written by the installer)
void slotVersion(char slot,char* out,size_t size) {
    out[0]=0;
    char p[160];snprintf(p,sizeof(p),"%sslot-%c/version",kPkgDir,slot);
    const int fd=open(p,O_RDONLY);
    if(fd<0)return;
    const int n=read(fd,out,size-1);close(fd);
    out[n>0?n:0]=0;
    for(char* c=out;*c;++c)if(*c=='\n'||*c=='\r'){*c=0;break;}
}
// an empty mark from an older loader, still in place after an interrupted update
bool slotLegacyMark(const char* path) {
    const int fd=open(path,O_RDONLY);
    if(fd<0)return false;
    char c;
    const bool empty=read(fd,&c,1)==0;
    close(fd);
    return empty;
}
}
