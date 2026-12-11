// the takeover itself: HmiMain3D's classes resolved, the live objects and the application manager hooked
#include "apps/hmi-plugin/oe.hpp"
#include "apps/hmi-plugin/call_screen.hpp"
#include "apps/hmi-plugin/cds.hpp"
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
namespace {
unsigned long g_oeSelVt=0,g_oeSelTi=0;
unsigned long g_oeSvcVt=0,g_oeSvcTi=0;
long g_oeSelEnd=-1;
int g_oeAudioCmdSlot=-1;
}
static int oeResolve(){
    if(g_oeSelVt&&g_oeSvcVt&&g_oeBtnVt&&g_oeAdd&&g_oeRowVis&&g_oeRowVisCmd&&g_oeSetVal&&
       g_oeSelBase>=0&&g_oeSelProvOff>=0&&g_oeSvcBspOff>=0&&g_oeSvcProvOff>=0&&g_oeSvcCtxOff>=0&&g_oeCmdId>=0)
        return 1;
    const long long t0=now_ms();
    static procfs_mapinfo info[2048]; static OeMap maps[1024];
    const int n=oeMaps(info,2048,maps,1024); if(!n)return 0;
    char msg[240]; int ok=0;
    struct sigaction sa,old; memset(&sa,0,sizeof sa); sa.sa_handler=oeSegvGuard; sigaction(SIGSEGV,&sa,&old);
    if(sigsetjmp(g_oeJump,1)==0){
        const unsigned long sAdd=oeFindStr(maps,n,"addMainTableState");
        const unsigned long sRow=oeFindStr(maps,n,"setRowVisible");
        const unsigned long sCmd=oeFindStr(maps,n,"setRowVisibleForCommandID");
        const unsigned long sSetVal=oeFindStr(maps,n,"Cached Model but row not in cache: %u");
        const unsigned long sSel=oeFindStr(maps,n,"28CMultimediaActivitySelection");
        const unsigned long sSvc=oeFindStr(maps,n,"20CMultimediaOEService");
        const unsigned long sBtn=oeFindStr(maps,n,"20CAbstractEntryButton");
        const unsigned long sAppMgr=oeFindStr(maps,n,"22CHmiApplicationManager");

        const unsigned long add=sAdd?oeFuncByPushRef(maps,n,sAdd):0;
        const unsigned long rowVis=sRow?oeFuncByPushRef(maps,n,sRow):0;
        const unsigned long rowVisCmd=sCmd?oeFuncByPushRef(maps,n,sCmd):0;
        const unsigned long setVal=sSetVal?oeFuncByPushRef(maps,n,sSetVal):0;
        const unsigned long selVt=sSel?oeVtableByRtti(maps,n,sSel):0;
        const unsigned long svcVt=sSvc?oeVtableByRtti(maps,n,sSvc):0;
        const unsigned long btnVt=sBtn?oeVtableByRtti(maps,n,sBtn):0;
        const unsigned long appMgrVt=sAppMgr?oeVtableByRtti(maps,n,sAppMgr):0;
        const unsigned long selTi=selVt?*(unsigned int*)(selVt-4):0;
        const unsigned long svcTi=svcVt?*(unsigned int*)(svcVt-4):0;
        const unsigned long btnTi=btnVt?*(unsigned int*)(btnVt-4):0;

        long selEnd=-1;
        const long selBase=selTi?oeBaseOffset(maps,n,selTi,"25CHmiSelectionActivityBase",0,0,-1,&selEnd):-1;
        const long selProv=selTi?oeBaseOffset(maps,n,selTi,"43IDevOnlineEntertainmentProvisioningListener",0,0,-1,NULL):-1;
        const long selConn=selTi?oeBaseOffset(maps,n,selTi,"28IDevConnectionMasterListener",0,0,-1,NULL):-1;
        const long selCtx=selTi?oeBaseOffset(maps,n,selTi,"18CHmiContextWrapper",0,0,-1,NULL):-1;
        long svcBsp=svcTi?oeBaseOffset(maps,n,svcTi,"26CBestStateProviderAbstract",0,0,-1,NULL):-1;
        if(svcBsp<0&&svcTi) svcBsp=oeBaseOffset(maps,n,svcTi,"18IBestStateProvider",0,0,-1,NULL);
        const long svcProv=svcTi?oeBaseOffset(maps,n,svcTi,"43IDevOnlineEntertainmentProvisioningListener",0,0,-1,NULL):-1;
        const long svcCtx=svcTi?oeBaseOffset(maps,n,svcTi,"18CHmiContextWrapper",0,0,-1,NULL):-1;

        int addSites=0,rmSites=0;
        const int idAdd=oeCmdIdByTrace(maps,n,"[CMultimediaActivitySelection::%s] OE provisioned -> "
                                       "addMainTableState(%d, [StateId] %d) and setRowVisible(%d)",&addSites);
        const int idRm=oeCmdIdByTrace(maps,n,"[CMultimediaActivitySelection::%s] OE NOT provisioned -> "
                                      "removeMainTableState(%d) and setRowVisible(%d)",&rmSites);
        const int cmdId=(idAdd>=0&&idAdd==idRm)?idAdd:-1;

        // Resolve CMultimediaActivitySelection::getCommandIdForCurrentAudioSource() vtable slot (slot 66, +0x108)
        // from CHmiActivityEntertainmentSelection::updateSelectionMark's first `call *disp32(%eax)` (ff 90 <disp32>).
        int audioCmdSlot=-1;
        const unsigned long sUpdSel=oeFindStr(maps,n,"[CHmiActivityEntertainmentSelection::%s] %s: "
                                              "Command id from audio is %d, last opened main state [StateId] %d");
        const unsigned long updSel=sUpdSel?oeFuncByPushRef(maps,n,sUpdSel):0;
        if(oeIsFunc(updSel)&&oeInMaps(maps,n,updSel+63,1)){
            const unsigned char* p=(const unsigned char*)updSel;
            for(int k=0;k<56;++k){
                if(p[k]==0xff&&p[k+1]==0x90){
                    const unsigned int disp=*(const unsigned int*)(p+k+2);
                    if((disp&3)==0&&disp>=0x80&&disp<0x200){ audioCmdSlot=(int)(disp>>2); break; }
                }
            }
        }

        if(oeIsFunc(add)&&oeIsFunc(rowVis)&&oeIsFunc(rowVisCmd)&&oeIsFunc(setVal)&&
           selVt&&svcVt&&btnVt&&selBase>=0&&selEnd>selBase&&selProv>=0&&
           svcBsp>=0&&svcProv>=0&&svcCtx>=0&&cmdId>=0){
            g_oeSelVt=selVt; g_oeSelTi=selTi;
            g_oeSvcVt=svcVt; g_oeSvcTi=svcTi;
            g_oeBtnVt=btnVt; g_oeBtnTi=btnTi;
            g_oeAppMgrVt=appMgrVt;
            g_oeAdd=add; g_oeRowVis=rowVis; g_oeRowVisCmd=rowVisCmd; g_oeSetVal=setVal;
            g_oeSelBase=selBase; g_oeSelEnd=selEnd; g_oeSelProvOff=selProv;
            g_oeSelConnOff=selConn; g_oeSelCtxOff=selCtx;
            g_oeSvcBspOff=svcBsp; g_oeSvcProvOff=svcProv; g_oeSvcCtxOff=svcCtx;
            g_oeCmdId=cmdId;
            g_oeAudioCmdSlot=audioCmdSlot;
            ok=1;
        }
        snprintf(msg,sizeof msg,"oe resolve: selVt=0x%lx svcVt=0x%lx btnVt=0x%lx appMgrVt=0x%lx add=0x%lx setVal=0x%lx cmd=%d audioSlot=%d -> %s (%lld ms)",
                 selVt,svcVt,btnVt,appMgrVt,add,setVal,cmdId,audioCmdSlot,ok?"OK":"FAIL",now_ms()-t0);
        plog(msg,0);
        snprintf(msg,sizeof msg,"oe offsets: selBase=+0x%lx..+0x%lx selProv=+0x%lx selConn=+0x%lx selCtx=+0x%lx svcBsp=+0x%lx svcProv=+0x%lx svcCtx=+0x%lx",
                 selBase,selEnd,selProv,selConn,selCtx,svcBsp,svcProv,svcCtx);
        plog(msg,0);
    } else {
        plog("oe resolve: fault during resolution",0);
    }
    sigaction(SIGSEGV,&old,NULL);
    return ok;
}
// hooks the live CHmiApplicationManager singleton (in .bss); call it under g_oeMu and the SIGSEGV guard (README.md,
// Parking and other macro apps)
static void oeHookAppMgrLocked(const OeMap* maps,int nmaps){
    if(g_oeAppMgrHooked||!g_oeAppMgrVt)return;
    const unsigned int wantVt=(unsigned int)g_oeAppMgrVt;
    unsigned long mgrObj=0; int hits=0;
    for(int pass=0;pass<2&&hits==0;++pass){
        for(int m=0;m<nmaps;++m){
            if(!maps[m].x)continue;
            const int mainImg=(maps[m].start<0x10000000ULL);
            if((pass==0)!=mainImg)continue;
            const unsigned char* s=(const unsigned char*)(unsigned long)maps[m].start;
            const unsigned char* e=(const unsigned char*)(unsigned long)maps[m].end;
            const unsigned char* p=s;
            while(p+10<=e){
                const unsigned char* hit=(const unsigned char*)memchr(p,0xc7,(size_t)(e-10-p+1));
                if(!hit)break;
                if(hit[1]==0x05&&*(const unsigned int*)(hit+6)==wantVt){
                    const unsigned long addr=*(const unsigned int*)(hit+2);
                    if(addr!=mgrObj){ mgrObj=addr; ++hits; }
                }
                p=hit+1;
            }
        }
    }
    char msg[160];
    if(hits!=1||!mgrObj){
        snprintf(msg,sizeof msg,"oe appMgr: %d singleton site(s) for vt=0x%lx",hits,g_oeAppMgrVt);
        plog(msg,0);
        return;
    }
    int writable=0;
    for(int m=0;m<nmaps;++m){
        if(maps[m].w&&mgrObj>=maps[m].start&&mgrObj+0x20<=maps[m].end){ writable=1; break; }
    }
    if(!writable||*(volatile unsigned int*)mgrObj!=(unsigned int)g_oeAppMgrVt){
        snprintf(msg,sizeof msg,"oe appMgr: singleton 0x%lx not ready (w=%d cur=0x%x)",
                 mgrObj,writable,writable?*(volatile unsigned int*)mgrObj:0u);
        plog(msg,0);
        return;
    }
    const int nMgr=oeCopyVtable(maps,nmaps,g_oeAppMgrVt,g_oeAppMgrVtNew,16);
    if(nMgr<7){
        snprintf(msg,sizeof msg,"oe appMgr: unexpected vtable size %d",nMgr);
        plog(msg,0);
        return;
    }
    g_oeOrigGetActiveApp=g_oeAppMgrVtNew[2+3];
    g_oeOrigActivateMacroApp=g_oeAppMgrVtNew[2+6];
    g_oeAppMgrVtNew[2+6]=(unsigned long)&oeHookActivateMacroApplication;
    g_oeAppMgrObj=mgrObj;
    g_oeAppMgrVtOrig=g_oeAppMgrVt;
    *(volatile unsigned int*)mgrObj=(unsigned int)(unsigned long)&g_oeAppMgrVtNew[2];
    g_oeAppMgrHooked=true;
    snprintf(msg,sizeof msg,"oe appMgr: hooked obj=0x%lx (slots=%d, getActive=0x%lx, activateMacro=0x%lx)",
             mgrObj,nMgr,g_oeOrigGetActiveApp,g_oeOrigActivateMacroApp);
    plog(msg,0);
}
// Find live CMultimediaActivitySelection & CMultimediaOEService on the heap, swap their vtable pointers to our .data
// vtables, and show the OE row immediately. Safe to retry until both objects exist.
void oeTakeoverAttempt(){
    pthread_mutex_lock(&g_oeMu);
    if(g_oeHooked&&(!g_oeAppMgrVt||g_oeAppMgrHooked)){ pthread_mutex_unlock(&g_oeMu); return; }
    const long long t0=now_ms();
    if(!oeResolve()){ pthread_mutex_unlock(&g_oeMu); return; }
    static procfs_mapinfo info[2048]; static OeMap maps[1024];
    const int nmaps=oeMaps(info,2048,maps,1024);
    if(!nmaps){ pthread_mutex_unlock(&g_oeMu); return; }
    char msg[240];
    struct sigaction sa,old; memset(&sa,0,sizeof sa); sa.sa_handler=oeSegvGuard; sigaction(SIGSEGV,&sa,&old);
    if(sigsetjmp(g_oeJump,1)==0){
        if(!g_oeAppMgrHooked&&g_oeAppMgrVt) oeHookAppMgrLocked(maps,nmaps);
        unsigned long selObj=0,svcObj=0;
        const unsigned long selNeed=(unsigned long)(g_oeSelProvOff+4>g_oeSelEnd?g_oeSelProvOff+4:g_oeSelEnd);
        const unsigned long svcNeed=(unsigned long)(g_oeSvcProvOff+4>g_oeSvcBspOff+4?g_oeSvcProvOff+4:g_oeSvcBspOff+4);
        const unsigned int selVt=(unsigned int)g_oeSelVt;
        const unsigned int svcVt=(unsigned int)g_oeSvcVt;
        for(int m=0;m<nmaps&&!g_oeHooked&&(!selObj||!svcObj);++m){
            if(!maps[m].w)continue;
            const unsigned int* cur=(const unsigned int*)(unsigned long)maps[m].start;
            const unsigned int* end=(const unsigned int*)(unsigned long)(maps[m].end&~3ULL);
            for(;cur<end&&(!selObj||!svcObj);++cur){
                const unsigned int w=*cur;
                if(w!=selVt&&w!=svcVt)continue;
                const unsigned long long p=(unsigned long long)(unsigned long)cur;
                if(!selObj&&w==selVt&&p+selNeed<=maps[m].end){
                    const unsigned long vBase=*(volatile unsigned int*)(p+(unsigned long)g_oeSelBase);
                    const unsigned long vProv=*(volatile unsigned int*)(p+(unsigned long)g_oeSelProvOff);
                    if(oeInRodata(maps,nmaps,vBase)&&oeInRodata(maps,nmaps,vBase-8)&&
                       *(unsigned int*)(vBase-4)==g_oeSelTi&&*(int*)(vBase-8)==-(int)g_oeSelBase&&
                       oeInRodata(maps,nmaps,vProv)&&oeInRodata(maps,nmaps,vProv-8)&&
                       *(unsigned int*)(vProv-4)==g_oeSelTi&&*(int*)(vProv-8)==-(int)g_oeSelProvOff){
                        selObj=(unsigned long)p;
                    }
                } else if(!svcObj&&w==svcVt&&p+svcNeed<=maps[m].end){
                    const unsigned long vBsp=*(volatile unsigned int*)(p+(unsigned long)g_oeSvcBspOff);
                    const unsigned long vProv=*(volatile unsigned int*)(p+(unsigned long)g_oeSvcProvOff);
                    if(oeInRodata(maps,nmaps,vBsp)&&oeInRodata(maps,nmaps,vBsp-8)&&
                       *(unsigned int*)(vBsp-4)==g_oeSvcTi&&*(int*)(vBsp-8)==-(int)g_oeSvcBspOff&&
                       oeInRodata(maps,nmaps,vProv)&&oeInRodata(maps,nmaps,vProv-8)&&
                       *(unsigned int*)(vProv-4)==g_oeSvcTi&&*(int*)(vProv-8)==-(int)g_oeSvcProvOff){
                        svcObj=(unsigned long)p;
                    }
                }
            }
        }
        if(!g_oeHooked){
            snprintf(msg,sizeof msg,"oe takeover: selObj=0x%lx svcObj=0x%lx",selObj,svcObj);
            plog(msg,0);
        }
        if(!g_oeHooked&&selObj&&svcObj){
            // locate Multimedia list widget P and its CHmiDefaultTableModel Q inside CHmiSelectionActivityBase
            static const int kWindow=64;
            unsigned long Q=0; long pAt=-1,qAt=-1; int pHits=0;
            for(long o=g_oeSelBase;o<g_oeSelEnd;o+=4){
                const unsigned long x=*(volatile unsigned int*)(selObj+(unsigned long)o);
                const unsigned long xti=oeClassTi(maps,nmaps,x);
                if(!xti||oeBaseOffset(maps,nmaps,xti,"12CHmiUIObject",0,0,-1,NULL)<0)continue;
                long at=-1;
                const unsigned long y=oeModelIn(maps,nmaps,x,kWindow,&at);
                if(!y)continue;
                ++pHits; Q=y; pAt=o; qAt=at;
            }
            snprintf(msg,sizeof msg,"oe takeover: list P=+0x%lx (%d hit(s)) model Q=0x%lx (P+0x%lx)",pAt,pHits,Q,qAt);
            plog(msg,0);
            if(pHits==1&&Q){
                const unsigned long svcBspOrig=*(volatile unsigned int*)(svcObj+(unsigned long)g_oeSvcBspOff);
                const unsigned long svcProvOrig=*(volatile unsigned int*)(svcObj+(unsigned long)g_oeSvcProvOff);
                const unsigned long selProvOrig=*(volatile unsigned int*)(selObj+(unsigned long)g_oeSelProvOff);
                const unsigned long selConnOrig=(g_oeSelConnOff>=0)?*(volatile unsigned int*)(selObj+(unsigned long)g_oeSelConnOff):0;

                const int nSvc=oeCopyVtable(maps,nmaps,g_oeSvcVt,g_oeSvcVtNew,64);
                const int nSvcBsp=oeCopyVtable(maps,nmaps,svcBspOrig,g_oeSvcBspVtNew,32);
                const int nSvcProv=oeCopyVtable(maps,nmaps,svcProvOrig,g_oeSvcProvVtNew,16);
                const int nSel=oeCopyVtable(maps,nmaps,g_oeSelVt,g_oeSelVtNew,128);
                const int nSelProv=oeCopyVtable(maps,nmaps,selProvOrig,g_oeSelProvVtNew,16);
                const int nSelConn=selConnOrig?oeCopyVtable(maps,nmaps,selConnOrig,g_oeSelConnVtNew,8):0;

                // match primary slots from secondary thunks (fallback to verified ABI slots 3, 24, 19, 78)
                const int sReq=oeFindSlot(&g_oeSvcVtNew[2],nSvc,oeThunkTarget(maps,nmaps,g_oeSvcBspVtNew[2+3]),3);
                const int sBest=oeFindSlot(&g_oeSvcVtNew[2],nSvc,oeThunkTarget(maps,nmaps,g_oeSvcBspVtNew[2+8]),24);
                const int sSvcProv=oeFindSlot(&g_oeSvcVtNew[2],nSvc,oeThunkTarget(maps,nmaps,g_oeSvcProvVtNew[2+0]),19);
                const int sSelProv=oeFindSlot(&g_oeSelVtNew[2],nSel,oeThunkTarget(maps,nmaps,g_oeSelProvVtNew[2+0]),78);
                const int sSelConn0=(nSelConn>=2)?oeFindSlot(&g_oeSelVtNew[2],nSel,oeThunkTarget(maps,nmaps,g_oeSelConnVtNew[2+0]),-1):-1;
                const int sSelConn1=(nSelConn>=2)?oeFindSlot(&g_oeSelVtNew[2],nSel,oeThunkTarget(maps,nmaps,g_oeSelConnVtNew[2+1]),-1):-1;

                if(nSvc>sBest&&nSvcBsp>8&&nSvcProv>=1&&nSel>sSelProv&&nSelProv>=1&&
                   sReq>=0&&sBest>=0&&sSvcProv>=0&&sSelProv>=0){
                    g_oeOrigGetBestState=g_oeSvcBspVtNew[2+0];
                    g_oeOrigGetBestStateImpl=g_oeSvcVtNew[2+sBest];
                    const int sAudioCmd=(g_oeAudioCmdSlot>=0&&g_oeAudioCmdSlot<nSel)?g_oeAudioCmdSlot:(nSel>66?66:-1);
                    const unsigned long audioFn=(sAudioCmd>=0)?g_oeSelVtNew[2+sAudioCmd]:0;
                    g_oeGetAudioCmdFn=(audioFn&&oeIsFunc(audioFn))?audioFn:0;
                    // Extract first 3 direct calls from getCommandIdForCurrentAudioSource:
                    // getAudioDev(selObj + selCtxOff), getActiveAudioSource(dev, 0), isMultimediaAudioSource(dev, src)
                    if(g_oeGetAudioCmdFn&&oeInMaps(maps,nmaps,g_oeGetAudioCmdFn+63,1)){
                        unsigned long f[3]={0,0,0}; int fi=0;
                        const unsigned char* cp=(const unsigned char*)g_oeGetAudioCmdFn;
                        for(int k=0;k<58&&fi<3;){
                            if(cp[k]==0xe8){
                                const unsigned long tgt=(unsigned long)(cp+k+5)+(unsigned long)(*(const int*)(cp+k+1));
                                if(oeInMaps(maps,nmaps,tgt,1)&&oeInMaps(maps,nmaps,tgt+2,1)&&oeIsFunc(tgt)){
                                    f[fi++]=tgt; k+=5; continue;
                                }
                            }
                            ++k;
                        }
                        if(fi==3){ g_oeGetAudioDevFn=f[0]; g_oeGetActiveSrcFn=f[1]; g_oeIsMmSrcFn=f[2]; }
                    }

                    g_oeSvcVtNew[2+sReq]=(unsigned long)&oeHookRequestBestState;
                    g_oeSvcVtNew[2+sBest]=(unsigned long)&oeHookGetBestStateImpl;
                    g_oeSvcVtNew[2+sSvcProv]=(unsigned long)&oeHookSvcProvChanged;

                    g_oeSvcBspVtNew[2+0]=(unsigned long)&oeHookGetBestState;
                    g_oeSvcBspVtNew[2+3]=(unsigned long)&oeHookRequestBestStateBsp;
                    g_oeSvcBspVtNew[2+8]=(unsigned long)&oeHookGetBestStateImplBsp;

                    g_oeSvcProvVtNew[2+0]=(unsigned long)&oeHookSvcProvChangedThunk;

                    g_oeSelVtNew[2+sSelProv]=(unsigned long)&oeHookSelProvChanged;
                    g_oeSelProvVtNew[2+0]=(unsigned long)&oeHookSelProvChangedThunk;
                    if(nSelConn>=2&&sSelConn0>=0&&sSelConn1>=0){
                        g_oeOrigOnConn0=g_oeSelVtNew[2+sSelConn0];
                        g_oeOrigOnConn1=g_oeSelVtNew[2+sSelConn1];
                        g_oeSelVtNew[2+sSelConn0]=(unsigned long)&oeHookOnConn0;
                        g_oeSelVtNew[2+sSelConn1]=(unsigned long)&oeHookOnConn1;
                        g_oeSelConnVtNew[2+0]=(unsigned long)&oeHookOnConn0Thunk;
                        g_oeSelConnVtNew[2+1]=(unsigned long)&oeHookOnConn1Thunk;
                        g_oeSelConnVtOrig=selConnOrig;
                    }

                    g_oeSelObj=selObj;
                    g_oeSvcObj=svcObj;
                    g_oeModelQ=Q;
                    g_oeSvcVtOrig=g_oeSvcVt;
                    g_oeSvcBspVtOrig=svcBspOrig;
                    g_oeSvcProvVtOrig=svcProvOrig;
                    g_oeSelVtOrig=g_oeSelVt;
                    g_oeSelProvVtOrig=selProvOrig;

                    *(volatile unsigned int*)svcObj=(unsigned int)(unsigned long)&g_oeSvcVtNew[2];
                    *(volatile unsigned int*)(svcObj+(unsigned long)g_oeSvcBspOff)=(unsigned int)(unsigned long)&g_oeSvcBspVtNew[2];
                    *(volatile unsigned int*)(svcObj+(unsigned long)g_oeSvcProvOff)=(unsigned int)(unsigned long)&g_oeSvcProvVtNew[2];
                    *(volatile unsigned int*)selObj=(unsigned int)(unsigned long)&g_oeSelVtNew[2];
                    *(volatile unsigned int*)(selObj+(unsigned long)g_oeSelProvOff)=(unsigned int)(unsigned long)&g_oeSelProvVtNew[2];
                    if(g_oeSelConnVtOrig)
                        *(volatile unsigned int*)(selObj+(unsigned long)g_oeSelConnOff)=(unsigned int)(unsigned long)&g_oeSelConnVtNew[2];
                    g_oeHooked=true;

                    // show the OE row immediately (command id 4 stays intact for native audio-source tick)
                    ((void(*)(unsigned long,int,int))g_oeRowVisCmd)(Q,g_oeCmdId,1);
                    snprintf(msg,sizeof msg,"oe takeover: vtables swapped (svc=%d bsp=%d prov=%d sel=%d selProv=%d conn=%d slots=%d,%d,%d,%d connSlots=%d,%d audioFn=0x%lx), row visible (%lld ms)",
                             nSvc,nSvcBsp,nSvcProv,nSel,nSelProv,nSelConn,sReq,sBest,sSvcProv,sSelProv,sSelConn0,sSelConn1,g_oeGetAudioCmdFn,now_ms()-t0);
                    plog(msg,0);
                } else {
                    snprintf(msg,sizeof msg,"oe takeover: unexpected vtable sizes (%d,%d,%d,%d,%d) slots (%d,%d,%d,%d)",
                             nSvc,nSvcBsp,nSvcProv,nSel,nSelProv,sReq,sBest,sSvcProv,sSelProv);
                    plog(msg,0);
                }
            }
        }
    } else {
        plog("oe takeover: fault while scanning/swapping",0);
    }
    sigaction(SIGSEGV,&old,NULL);
    pthread_mutex_unlock(&g_oeMu);
}
}
