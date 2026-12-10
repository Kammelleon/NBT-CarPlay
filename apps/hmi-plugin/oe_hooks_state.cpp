// the takeover's hooks: Online Entertainment's best state is the hold page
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
}
