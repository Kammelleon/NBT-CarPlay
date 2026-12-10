// Reboot through nbt_reset: the guards, the start and the result on page 34
#include "apps/hmi-plugin/sys_restart.hpp"
#include "apps/hmi-plugin/log.hpp"
#include "apps/hmi-plugin/slot.hpp"
#include "core/contract/ram3_package.h"
#include <fcntl.h>
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
extern char** environ;
namespace hmi_plugin {
namespace {
const char* const kSysRc=RAM3_REBOOT_RC;
const char* const kSysLog=RAM3_REBOOT_LOG;
const long kSysBootGuard=30, kSysAskWindow=120, kSysRepeatGuard=30;
long g_sysAsk=-100000, g_sysLastRun=-100000;
void sysShow(unsigned text) { if(g_sysApp){bmw::TextID tx(text);g_sysApp->updateModel(kSysModel,tx);} }
// a program of the slot through /bin/sh, its exit code into rc; stdout and stderr appended to log. The HMI's own
// environment is passed: its LD_LIBRARY_PATH finds libsocket.so.3
bool runSlotProgram(const char* name,const char* args,const char* log,const char* rc) {
    int out=open(log,O_WRONLY|O_CREAT|O_APPEND,0644);
    int nul=open("/dev/null",O_RDWR);
    if(nul<0){if(out>=0)close(out);return false;}
    int fdmap[3]={nul,out>=0?out:nul,out>=0?out:nul};
    struct inheritance inh;
    memset(&inh,0,sizeof(inh));
    inh.flags=SPAWN_SETGROUP|SPAWN_SETSIGDEF|SPAWN_SETSIGMASK|SPAWN_NOZOMBIE;
    inh.pgroup=SPAWN_NEWPGROUP;
    sigfillset(&inh.sigdefault);
    sigemptyset(&inh.sigmask);
    char tool[160];slotPath(name,tool,sizeof(tool));   // the slot's own
    char cmd[320];
    snprintf(cmd,sizeof(cmd),"%s %s; echo $? > %s",tool,args,rc);
    char* argv[]={(char*)"/bin/sh",(char*)"-c",cmd,0};
    bool ok=spawn("/bin/sh",3,fdmap,&inh,argv,environ)>=0;
    close(nul);
    if(out>=0)close(out);
    return ok;
}
bool sysRunReset() { return runSlotProgram("nbt_reset","",kSysLog,kSysRc); }
}
char g_aboutSlot=0;     // the slot About's button offers: set at About's focus
char g_pendingSlot=0;   // "Reboot and use slot B / A": set by page 53's focus, cleared by page 33's (plain Reboot)
bmw::PluginApp* g_sysApp=0;
void SysPoll::start() { started=mono_s(); if(!active&&g_sysApp){active=true;g_sysApp->post(this,500);} }
void SysPoll::run() {
    active=false;
    if(!g_sysApp)return;
    int fd=open(kSysRc,O_RDONLY);
    if(fd<0){
        if(mono_s()-started<20){active=true;g_sysApp->post(this,500);return;}
        plog("system restart: no result from nbt_reset within 20 s",0);
        sysShow(kTxtSysNoAnswer);g_sysLastRun=-100000;
        return;
    }
    char buf[8]; ssize_t n=read(fd,buf,sizeof(buf)-1); close(fd);
    int rc=n>0&&buf[0]>='0'&&buf[0]<='9'?buf[0]-'0':-1;
    if(rc==0){plog("system restart: reset accepted",0);return;}     // the head unit restarts: "Rebooting ..." stays
    plog("system restart failed, nbt_reset exit",rc);
    sysShow(rc==2?kTxtSysRefused:rc==3?kTxtSysNoAnswer:kTxtSysNoGateway);
    g_sysLastRun=-100000;                                          // failed: a new attempt is allowed at once
}
int g_sysHandlerObject=0;   // a null delegate object makes the HMI skip the handler
bool sysAskFocus(void*,const bmw::Parcel& p) {
    bool focused=false;p.readBool(focused);
    if(focused){g_sysAsk=mono_s();g_pendingSlot=0;plog("system restart page focus",1);}
    return true;
}
bool slotAskFocus(void*,const bmw::Parcel& p) {
    bool focused=false;p.readBool(focused);
    if(focused){g_sysAsk=mono_s();g_pendingSlot=g_aboutSlot;
                plog("reboot and use a slot: page focus, slot",g_aboutSlot);}
    return true;
}
bool sysGoFocus(void*,const bmw::Parcel& p) {
    bool focused=false;p.readBool(focused);
    if(!focused)return true;
    const long t=mono_s();
    if(t<kSysBootGuard){plog("system restart ignored: less than 30 s after boot",0);
                        sysShow(kTxtSysTooEarly);return true;}
    if(t-g_sysAsk>kSysAskWindow){plog("system restart ignored: page 33 not opened just before",0);
                                 sysShow(kTxtSysOpenAgain);return true;}
    if(t-g_sysLastRun<kSysRepeatGuard){plog("system restart ignored: already started",0);
                                       sysShow(kTxtSysRunning);return true;}
    g_sysLastRun=t;
    if(g_pendingSlot){   // "Reboot and use slot B / A": from this reboot on
        slotChoose(g_pendingSlot);
        plog("reboot: slot chosen, its mark cleared",g_pendingSlot);
        g_pendingSlot=0;
    }
    plog("system restart requested, running nbt_reset",0);
    sysShow(kTxtSysRestarting);
    unlink(kSysRc);
    if(!sysRunReset()){plog("system restart: could not start nbt_reset",0);sysShow(kTxtSysNoGateway);
                       g_sysLastRun=-100000;return true;}
    g_sysPoll.start();
    return true;
}
}
