// the takeover's hooks: Online Entertainment's best state is the hold page
#include "apps/hmi-plugin/oe.hpp"
#include "apps/hmi-plugin/entry.hpp"
#include "apps/hmi-plugin/ids.hpp"
#include "apps/hmi-plugin/log.hpp"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/procfs.h>
#include <sys/stat.h>
namespace hmi_plugin {
namespace {
long long g_oeLeaveBackAtMs=0;
}
void oeHookRequestBestStateBsp(void* selfBsp,unsigned userParam,int requestFocus,int forceStateChange){
    oeHookRequestBestState((char*)selfBsp-g_oeSvcBspOff,userParam,requestFocus,forceStateChange);
}
unsigned long oeHookGetBestState(void* selfBsp,unsigned userParam,int ignoreZone,int trace){
    pthread_mutex_lock(&g_oeMu);
    oeEnsureDeferredLocked();
    const unsigned long holdId=g_oeHoldHmiId;
    pthread_mutex_unlock(&g_oeMu);
    if(holdId)return holdId;
    if(g_oeOrigGetBestState)
        return ((unsigned long(*)(void*,unsigned,int,int))g_oeOrigGetBestState)(selfBsp,userParam,ignoreZone,trace);
    return 0;
}
unsigned long oeHookGetBestStateImpl(void* self,unsigned userParam){
    pthread_mutex_lock(&g_oeMu);
    oeEnsureDeferredLocked();
    const unsigned long holdId=g_oeHoldHmiId;
    pthread_mutex_unlock(&g_oeMu);
    if(holdId)return holdId;
    if(g_oeOrigGetBestStateImpl)
        return ((unsigned long(*)(void*,unsigned))g_oeOrigGetBestStateImpl)(self,userParam);
    return 0;
}
unsigned long oeHookGetBestStateImplBsp(void* selfBsp,unsigned userParam){
    return oeHookGetBestStateImpl((char*)selfBsp-g_oeSvcBspOff,userParam);
}
void oeHookSvcProvChanged(void*){
    plog("oe hook: CMultimediaOEService::onProvisioningChanged suppressed",0);
}
void oeHookSvcProvChangedThunk(void* selfProv){
    oeHookSvcProvChanged((char*)selfProv-g_oeSvcProvOff);
}
void oeHookSelProvChanged(void*){
    pthread_mutex_lock(&g_oeMu);
    oeEnsureDeferredLocked();
    const unsigned long holdId=g_oeHoldHmiId;
    const unsigned long selObj=g_oeSelObj;
    const unsigned long modelQ=g_oeModelQ;
    const unsigned long addFn=g_oeAdd;
    const unsigned long visCmd=g_oeRowVisCmd;
    const long selBase=g_oeSelBase;
    const int cmdId=g_oeCmdId;
    pthread_mutex_unlock(&g_oeMu);

    plog("oe hook: CMultimediaActivitySelection::onProvisioningChanged -> provisioned branch",0);
    if(selObj&&addFn&&selBase>=0&&cmdId>=0&&holdId)
        ((void(*)(unsigned long,int,unsigned long,int))addFn)(selObj+(unsigned long)selBase,cmdId,holdId,0);
    if(modelQ&&visCmd&&cmdId>=0)
        ((void(*)(unsigned long,int,int))visCmd)(modelQ,cmdId,1);
}
void oeHookSelProvChangedThunk(void* selfProv){
    oeHookSelProvChanged((char*)selfProv-g_oeSelProvOff);
}
void oeHookRequestBestState(void* self,unsigned /*userParam*/,int requestFocus,int forceStateChange){
    // MEDIA on our hold page: leave full screen and send BACK in iDrive; some clicks are ignored (README.md, MEDIA on
    // the hold page)
    if(entry.holdFocused()){
        const long long now=now_ms();
        if(!forceStateChange||now-entry.lastFocusMs<600){
            plog("oe hook: requestBestState while hold focused (non-MEDIA/recent), ignored",forceStateChange?1:0);
            return;
        }
        // Switching audio from Radio/HDD to F3 while already on CarPlay / AA makes HmiMain3D invoke
        // requestBestState(..., force=1) ~4 ms after onAudioSourceConnected(F3); do not mistake that for a MEDIA press.
        if(now-g_oeSrcChangeMs<1500){
            plog("oe hook: requestBestState while hold focused (audio source just changed), ignored",(int)(now-g_oeSrcChangeMs));
            return;
        }
        struct stat st;
        const bool redirected=(stat(kRedirect,&st)==0&&time(0)-st.st_mtime<=3);
        if(redirected){
            plog("oe hook: requestBestState while hold focused (redirected MEDIA), ignored",0);
            return;
        }
        if(now-g_oeLeaveBackAtMs>=1000){
            g_oeLeaveBackAtMs=now;
            g_oeLeaveBack=1;
            plog("oe hook: MEDIA while hold focused -> BACK to Multimedia",1);
        }
        return;
    }

    pthread_mutex_lock(&g_oeMu);
    oeEnsureDeferredLocked();
    const unsigned long holdId=g_oeHoldHmiId;
    const unsigned long selObj=g_oeSelObj;
    const unsigned long addFn=g_oeAdd;
    const long selBase=g_oeSelBase;
    const long ctxOff=g_oeSvcCtxOff;
    const int cmdId=g_oeCmdId;
    pthread_mutex_unlock(&g_oeMu);

    char msg[160];
    snprintf(msg,sizeof msg,"oe hook: requestBestState(focus=%d, force=%d) -> HmiId %lu",
             requestFocus?1:0,forceStateChange?1:0,holdId);
    plog(msg,0);
    if(!holdId)return;
    if(selObj&&addFn&&selBase>=0&&cmdId>=0)
        ((void(*)(unsigned long,int,unsigned long,int))addFn)(selObj+(unsigned long)selBase,cmdId,holdId,0);
    // navigates through IHmiStateManager as CEntertainmentOEServiceAbstract::requestBestState does (README.md)
    if(self&&ctxOff>=0){
        const unsigned long ctx=(unsigned long)self+(unsigned long)ctxOff;
        const unsigned long ctxVt=*(unsigned int*)ctx;
        void* const sm=((void*(*)(unsigned long,int))(*(unsigned int*)(ctxVt+16)))(ctx,10);
        if(sm){
            const unsigned long smVt=*(unsigned int*)sm;
            if(forceStateChange)
                ((void(*)(void*,unsigned long))(*(unsigned int*)(smVt+52)))(sm,holdId);
            else
                ((void(*)(void*,unsigned long,int))(*(unsigned int*)(smVt+44)))(sm,holdId,requestFocus?1:0);
        }
    }
}
}
