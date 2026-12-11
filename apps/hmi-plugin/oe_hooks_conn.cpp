// the takeover's hooks: the row's checkmark on audio source changes, and the macro apps' close
#include "apps/hmi-plugin/oe.hpp"
#include "apps/hmi-plugin/cds.hpp"
#include "apps/hmi-plugin/entry.hpp"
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
int g_oeMacroSavedHold=0;
}
// syncs the Multimedia row's checkmark on HmiMain3D's own thread when CDevConnectionMaster reports an audio source
// change (README.md, Checkmark of the Multimedia row)
static void oeHookOnConnSync(void* selfSel,const char* why){
    g_oeSrcChangeMs=now_ms();
    if(!selfSel||!g_oeModelQ||g_oeCmdId<0||!g_oeGetAudioCmdFn)return;
    const int audioCmd=((int(*)(void*))g_oeGetAudioCmdFn)(selfSel);
    bool isMM=false;
    if(g_oeSelCtxOff>=0&&g_oeGetAudioDevFn&&g_oeGetActiveSrcFn&&g_oeIsMmSrcFn){
        void* const dev=((void*(*)(unsigned long))g_oeGetAudioDevFn)
                        ((unsigned long)selfSel+(unsigned long)g_oeSelCtxOff);
        if(dev){
            const int src=((int(*)(void*,int))g_oeGetActiveSrcFn)(dev,0);
            isMM=(((unsigned char(*)(void*,int))g_oeIsMmSrcFn)(dev,src)!=0);
        }
    } else {
        isMM=(audioCmd==g_oeCmdId)?Entry::onAaSource():(audioCmd>0);
    }
    const unsigned long qVt=*(volatile unsigned int*)g_oeModelQ;
    typedef void (*SetSelFn)(unsigned long,int,bool);
    const SetSelFn setSel=*(const SetSelFn*)(qVt+0x54);
    if(isMM&&audioCmd>0){
        const int targetIdx=((int(*)(unsigned long,int))(*(unsigned int*)(qVt+0x20)))(g_oeModelQ,audioCmd);
        if(targetIdx>=0){
            const int rows=((int(*)(unsigned long))(*(unsigned int*)(qVt+0x40)))(g_oeModelQ);
            for(int r=0;r<rows&&r<64;++r){
                const int cmd=((int(*)(unsigned long,int))(*(unsigned int*)(qVt+0x1c)))(g_oeModelQ,r);
                if(cmd==100||cmd==101)continue;   // skip Sound / Tone (matches updateSelectionMark)
                setSel(g_oeModelQ,r,r==targetIdx);
            }
        }
    } else if(audioCmd==g_oeCmdId){
        const int oeIdx=((int(*)(unsigned long,int))(*(unsigned int*)(qVt+0x20)))(g_oeModelQ,g_oeCmdId);
        if(oeIdx>=0) setSel(g_oeModelQ,oeIdx,false);
    }
    char msg[128];
    snprintf(msg,sizeof msg,"oe checkmark (%s): isMM=%d audioCmd=%d",why,isMM?1:0,audioCmd);
    plog(msg,0);
}
void oeHookOnConn0(void* selfSel){
    if(g_oeOrigOnConn0) ((void(*)(void*))g_oeOrigOnConn0)(selfSel);
    oeHookOnConnSync(selfSel,"conn");
}
void oeHookOnConn0Thunk(void* selfConn){
    oeHookOnConn0((char*)selfConn-g_oeSelConnOff);
}
void oeHookOnConn1(void* selfSel){
    if(g_oeOrigOnConn1) ((void(*)(void*))g_oeOrigOnConn1)(selfSel);
    oeHookOnConnSync(selfSel,"disc");
}
void oeHookOnConn1Thunk(void* selfConn){
    oeHookOnConn1((char*)selfConn-g_oeSelConnOff);
}

// replacement for CHmiApplicationManager::activateMacroApplication(int macroApp, bool open) (slot 6): closing PDC,
// SideView or NightVision returns to our hold page if it was on screen (README.md, Parking and other macro apps)
void oeHookActivateMacroApplication(void* self,int macroApp,bool open){
    const int curApp=g_oeOrigGetActiveApp?((int(*)(void*))g_oeOrigGetActiveApp)(self):-1;
    const bool inMacro=(curApp==10||curApp==11||curApp==12);
    if(open){
        if(!inMacro){
            g_oeMacroSavedHold=entry.holdFocused()?1:0;
            char msg[160];
            snprintf(msg,sizeof msg,"oe hook: activateMacroApplication(app=%d, open=1) curApp=%d holdFocused=%d",
                     macroApp,curApp,g_oeMacroSavedHold);
            plog(msg,0);
        }
        if(g_oeOrigActivateMacroApp)
            ((void(*)(void*,int,bool))g_oeOrigActivateMacroApp)(self,macroApp,open);
        return;
    }
    const bool returnToHold=(g_oeMacroSavedHold!=0);
    g_oeMacroSavedHold=0;
    {
        char msg[160];
        snprintf(msg,sizeof msg,"oe hook: activateMacroApplication(app=%d, open=0) curApp=%d savedHold=%d",
                 macroApp,curApp,returnToHold?1:0);
        plog(msg,0);
    }
    if(returnToHold){
        pthread_mutex_lock(&g_oeMu);
        oeEnsureDeferredLocked();
        const unsigned long holdId=g_oeHoldHmiId;
        const unsigned long svcObj=g_oeSvcObj;
        const long ctxOff=g_oeSvcCtxOff;
        pthread_mutex_unlock(&g_oeMu);
        if(holdId&&svcObj&&ctxOff>=0){
            g_pdcActive=false;
            g_pdcFromAa=false;
            g_pdcBack=false;
            g_pdcReturnUntil=0;
            const unsigned long ctx=svcObj+(unsigned long)ctxOff;
            const unsigned long ctxVt=*(unsigned int*)ctx;
            void* const sm=((void*(*)(unsigned long,int))(*(unsigned int*)(ctxVt+16)))(ctx,10);
            if(sm){
                const unsigned long smVt=*(unsigned int*)sm;
                ((void(*)(void*,unsigned long))(*(unsigned int*)(smVt+52)))(sm,holdId);
                plog("oe hook: PDC close -> switched directly to hold HmiId",(int)holdId);
                return;
            }
        }
    }
    if(g_oeOrigActivateMacroApp)
        ((void(*)(void*,int,bool))g_oeOrigActivateMacroApp)(self,macroApp,open);
}
}
