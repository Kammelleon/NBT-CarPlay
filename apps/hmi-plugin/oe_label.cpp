// the Multimedia row's label by the phone, its registration, and MEDIA's BACK from the hold page
#include "apps/hmi-plugin/oe.hpp"
#include "apps/hmi-plugin/call_screen.hpp"
#include "apps/hmi-plugin/entry.hpp"
#include "apps/hmi-plugin/ids.hpp"
#include "apps/hmi-plugin/log.hpp"
#include "apps/hmi-plugin/status.hpp"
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
// Change the OE row's title cell in Multimedia's table model Q using CHmiGfxVariant + setValue to point at our
// plugin's SHmiResourceHandle for Any ("CarPlay / Android Auto"), Android Auto, or Apple CarPlay.
static void oeApplyRowLabelLocked(int kind){
    const int k=(kind==1||kind==2)?kind:0;
    const volatile int applied=g_oeTitleHandles[k]?k:0;
    const unsigned long want=g_oeTitleHandles[applied];
    if(applied==g_oeAppliedTitleKind||!g_oeModelQ||!g_oeSetVal||!want||g_oeCmdId<0)return;
    struct sigaction sa,old; memset(&sa,0,sizeof sa); sa.sa_handler=oeSegvGuard; sigaction(SIGSEGV,&sa,&old);
    if(sigsetjmp(g_oeJump,1)==0){
        const unsigned long qVt=*(volatile unsigned int*)g_oeModelQ;
        // vtable slots of Q (README.md, Vtable slots used)
        const int idx=((int(*)(unsigned long,int))(*(unsigned int*)(qVt+32)))(g_oeModelQ,g_oeCmdId);
        if(idx>=0){
            const unsigned cols=((unsigned(*)(unsigned long))(*(unsigned int*)(qVt+68)))(g_oeModelQ);
            for(unsigned c=0;c<cols&&c<16;++c){
                unsigned long* cellPtr=((unsigned long*(*)(unsigned long,int,unsigned))(*(unsigned int*)(qVt+12)))
                                       (g_oeModelQ,idx,c);
                if(!cellPtr||!*cellPtr)continue;
                unsigned long* var=(unsigned long*)(*cellPtr);
                unsigned long* ft=(unsigned long*)var[0];
                if(!ft||!ft[4])continue;
                const char* tname=*(const char**)(ft[4]+4);
                if(!tname||strcmp(tname,"18SHmiResourceHandle")!=0)continue;
                const unsigned long curHandle=var[1];
                if(((curHandle>>24)&0xff)!=0x20)continue;   // 0x20 = eTypeString (skip image/icon columns)
                unsigned long newVar[3]={ (unsigned long)ft, want, 0 };
                ((void(*)(unsigned long,unsigned,unsigned,unsigned long*,int,int))g_oeSetVal)
                    (g_oeModelQ,(unsigned)idx,c,newVar,1,0);
                g_oeAppliedTitleKind=applied;
                char msg[160];
                snprintf(msg,sizeof msg,"oe label: row %d col %u kind=%d handle 0x%08lx -> 0x%08lx (setValue=0x%lx)",
                         idx,c,applied,curHandle,want,g_oeSetVal);
                plog(msg,0);
                break;
            }
        }
    } else {
        plog("oe label: fault during setValue",0);
    }
    sigaction(SIGSEGV,&old,NULL);
}

// deferred registration + row label update (runs once integration has assigned our hold state's global HmiId)
void oeEnsureDeferredLocked(){
    if(!g_oeHooked)return;
    oeResolvePluginIdsLocked();
    if(!g_oeRegistered&&g_oeHoldHmiId&&g_oeSelObj&&g_oeAdd&&g_oeCmdId>=0){
        ((void(*)(unsigned long,int,unsigned long,int))g_oeAdd)(g_oeSelObj+(unsigned long)g_oeSelBase,g_oeCmdId,
                                                               g_oeHoldHmiId,0);
        if(g_oeModelQ&&g_oeRowVisCmd)
            ((void(*)(unsigned long,int,int))g_oeRowVisCmd)(g_oeModelQ,g_oeCmdId,1);
        g_oeRegistered=true;
        char msg[160];
        snprintf(msg,sizeof msg,"oe register: addMainTableState(cmd=%d, HmiId=%lu) + row visible",
                 g_oeCmdId,g_oeHoldHmiId);
        plog(msg,0);
    }
    const int kind=(g_phoneKind==1||g_phoneKind==2)?g_phoneKind:0;
    const int useKind=g_oeTitleHandles[kind]?kind:0;
    if(g_oeAppliedTitleKind!=useKind&&g_oeTitleHandles[useKind])
        oeApplyRowLabelLocked(useKind);
}

void oeProcessLeaveBack(Entry* e){
    if(!g_oeLeaveBack||!e||e->stopping||!e->app)return;
    g_oeLeaveBack=0;
    if(e->holdFocused()){
        static bmw::Parcel* off=new bmw::Parcel(false);
        e->app->setProperty(kHoldState,kTuiFullscreenProperty,*off);   // full screen keeps BACK from iDrive
        g_backKeyAtMs=now_ms()+300;
    } else {
        g_backKeyAtMs=now_ms();
    }
    e->showUntilMs=0;
    plog("oe hook: MEDIA while on hold page -> normal view + BACK to iDrive",0);
}
void oeSyncRowLabel(int kind){
    const int k=(kind==1||kind==2)?kind:0;
    const int want=g_oeTitleHandles[k]?k:0;
    if(!g_oeHooked||g_oeAppliedTitleKind<0||want==g_oeAppliedTitleKind||!g_oeTitleHandles[want])return;
    pthread_mutex_lock(&g_oeMu);
    oeApplyRowLabelLocked(want);
    pthread_mutex_unlock(&g_oeMu);
}
}
