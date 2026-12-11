// the start of boot.sh, and the slot's mark removed after 2 minutes
#include "apps/hmi-plugin/service.hpp"
#include "apps/hmi-plugin/log.hpp"
#include "apps/hmi-plugin/slot.hpp"
#include <fcntl.h>
#include <spawn.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
namespace hmi_plugin {
namespace {
long g_lastLaunch=0;
}
// service start like the NBT-AAD reference: QNX spawn() into a new process group, no zombie, stdio /dev/null;
// at most one start per 30 s
void launchService() {
    long t=mono_s();
    if(g_lastLaunch&&t-g_lastLaunch<30)return;
    g_lastLaunch=t;
    char boot[160];slotPath("boot.sh",boot,sizeof(boot));   // the slot's own
    if(access(boot,R_OK)!=0)return;
    int nul=open("/dev/null",O_RDWR);
    if(nul<0)return;
    int fdmap[3]={nul,nul,nul};
    struct inheritance inh;
    memset(&inh,0,sizeof(inh));
    inh.flags=SPAWN_SETGROUP|SPAWN_SETSIGDEF|SPAWN_SETSIGMASK|SPAWN_NOZOMBIE;
    inh.pgroup=SPAWN_NEWPGROUP;
    sigfillset(&inh.sigdefault);
    sigemptyset(&inh.sigmask);
    char* argv[]={(char*)"/bin/sh",boot,0};
    char* envp[]={(char*)"PATH=/bin:/usr/bin:/sbin:/usr/sbin:/opt/sys/bin",0};
    spawn("/bin/sh",3,fdmap,&inh,argv,envp);
    close(nul);
}
// started once from create(): factory-time posts do not run on this HMI, so a detached thread starts boot.sh
void* autostartThread(void*) { launchService(); return 0; }
// removes the slot's "unproven" mark after 2 minutes (aa_loader.c); a mark newer than this start is the installer's
time_t g_startTime=0;
volatile sig_atomic_t g_stopping=0;
void* provenThread(void*) {
    for(int i=0;i<120;++i){
        if(g_stopping)return 0;
        sleep(1);
    }
    if(g_stopping)return 0;
    char mark[160];slotPath(kSlotMark,mark,sizeof(mark));
    struct stat st;
    if(stat(mark,&st)==0&&st.st_mtime>g_startTime+5){
        plog("slot ran 2 minutes, its mark is newer (an install): kept",0);return 0;}
    plog("slot ran 2 minutes, its mark removed",unlink(mark)==0?1:0);
    return 0;
}
}
