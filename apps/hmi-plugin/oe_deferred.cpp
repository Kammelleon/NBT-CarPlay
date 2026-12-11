// the takeover's retries until the HMI is ready, and the vtables put back by destroy()
#include "apps/hmi-plugin/oe.hpp"
#include "apps/hmi-plugin/log.hpp"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/procfs.h>
namespace hmi_plugin {
namespace {
bool g_oeGiveUp=false;
int g_oeRetries=0;
long long g_oeNextTryMs=0;
}
void oeRestoreVtables(){
    pthread_mutex_lock(&g_oeMu);
    if(g_oeHooked||g_oeAppMgrHooked){
        struct sigaction sa,old; memset(&sa,0,sizeof sa); sa.sa_handler=oeSegvGuard; sigaction(SIGSEGV,&sa,&old);
        if(sigsetjmp(g_oeJump,1)==0){
            if(g_oeSvcObj&&g_oeSvcVtOrig&&
               *(volatile unsigned int*)g_oeSvcObj==(unsigned int)(unsigned long)&g_oeSvcVtNew[2])
                *(volatile unsigned int*)g_oeSvcObj=(unsigned int)g_oeSvcVtOrig;
            if(g_oeSvcObj&&g_oeSvcBspOff>=0&&g_oeSvcBspVtOrig&&
               *(volatile unsigned int*)(g_oeSvcObj+(unsigned long)g_oeSvcBspOff)==
               (unsigned int)(unsigned long)&g_oeSvcBspVtNew[2])
                *(volatile unsigned int*)(g_oeSvcObj+(unsigned long)g_oeSvcBspOff)=(unsigned int)g_oeSvcBspVtOrig;
            if(g_oeSvcObj&&g_oeSvcProvOff>=0&&g_oeSvcProvVtOrig&&
               *(volatile unsigned int*)(g_oeSvcObj+(unsigned long)g_oeSvcProvOff)==
               (unsigned int)(unsigned long)&g_oeSvcProvVtNew[2])
                *(volatile unsigned int*)(g_oeSvcObj+(unsigned long)g_oeSvcProvOff)=(unsigned int)g_oeSvcProvVtOrig;
            if(g_oeSelObj&&g_oeSelVtOrig&&
               *(volatile unsigned int*)g_oeSelObj==(unsigned int)(unsigned long)&g_oeSelVtNew[2])
                *(volatile unsigned int*)g_oeSelObj=(unsigned int)g_oeSelVtOrig;
            if(g_oeSelObj&&g_oeSelProvOff>=0&&g_oeSelProvVtOrig&&
               *(volatile unsigned int*)(g_oeSelObj+(unsigned long)g_oeSelProvOff)==
               (unsigned int)(unsigned long)&g_oeSelProvVtNew[2])
                *(volatile unsigned int*)(g_oeSelObj+(unsigned long)g_oeSelProvOff)=(unsigned int)g_oeSelProvVtOrig;
            if(g_oeSelObj&&g_oeSelConnOff>=0&&g_oeSelConnVtOrig&&
               *(volatile unsigned int*)(g_oeSelObj+(unsigned long)g_oeSelConnOff)==
               (unsigned int)(unsigned long)&g_oeSelConnVtNew[2])
                *(volatile unsigned int*)(g_oeSelObj+(unsigned long)g_oeSelConnOff)=(unsigned int)g_oeSelConnVtOrig;
            if(g_oeAppMgrObj&&g_oeAppMgrVtOrig&&
               *(volatile unsigned int*)g_oeAppMgrObj==(unsigned int)(unsigned long)&g_oeAppMgrVtNew[2])
                *(volatile unsigned int*)g_oeAppMgrObj=(unsigned int)g_oeAppMgrVtOrig;
            plog("oe takeover: original vtables restored on destroy()",0);
        } else {
            plog("oe takeover: fault while restoring vtables on destroy()",0);
        }
        sigaction(SIGSEGV,&old,NULL);
        g_oeHooked=false;
        g_oeAppMgrHooked=false;
    }
    pthread_mutex_unlock(&g_oeMu);
}
void oeDeferredTick(){
    static const int kOeMaxRetries=20;
    static const long long kOeRetryMs=2000;
    if((g_oeHooked&&g_oeRegistered&&g_oeAppliedTitleKind>=0&&(!g_oeAppMgrVt||g_oeAppMgrHooked))||g_oeGiveUp)return;
    const long long now=now_ms();
    if(g_oeNextTryMs&&now<g_oeNextTryMs)return;
    g_oeNextTryMs=now+kOeRetryMs;
    if(++g_oeRetries>kOeMaxRetries){
        g_oeGiveUp=true;
        char msg[160];
        snprintf(msg,sizeof msg,
                 "oe deferred: retry cap (%d) reached (hooked=%d appMgr=%d reg=%d ren=%d), stopping poll",
                 kOeMaxRetries,g_oeHooked?1:0,g_oeAppMgrHooked?1:0,g_oeRegistered?1:0,g_oeAppliedTitleKind>=0?1:0);
        plog(msg,0);
        return;
    }
    if(!g_oeHooked||(g_oeAppMgrVt&&!g_oeAppMgrHooked)) oeTakeoverAttempt();
    if(!g_oeHooked)return;
    pthread_mutex_lock(&g_oeMu);
    oeEnsureDeferredLocked();
    pthread_mutex_unlock(&g_oeMu);
}
}
