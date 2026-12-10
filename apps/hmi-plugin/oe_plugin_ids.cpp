// the hold page's HmiId and the title texts' resource handles, read from our entry button on the heap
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
// SHmiResourceHandle returned by value from IHmiResourceProvider::getTextHandle (i386 SysV ABI: hidden sret + ret $4)
struct OeResHandle { uint32_t raw; };
}
// Resolve our plugin's hold page global HmiId (remote id kHoldState = 13) and SHmiResourceHandles for our title texts
// (Any / Android Auto / Apple CarPlay) by locating our integrated CAbstractEntryButton on the heap.
void oeResolvePluginIdsLocked(){
    if(g_oeHoldHmiId&&g_oeTitleHandles[0])return;
    if(!g_oeBtnVt)return;
    static procfs_mapinfo info[2048]; static OeMap maps[1024];
    const int nmaps=oeMaps(info,2048,maps,1024); if(!nmaps)return;
    struct sigaction sa,old; memset(&sa,0,sizeof sa); sa.sa_handler=oeSegvGuard; sigaction(SIGSEGV,&sa,&old);
    if(sigsetjmp(g_oeJump,1)==0){
        const unsigned int btnVt=(unsigned int)g_oeBtnVt;
        for(int m=0;m<nmaps&&!(g_oeHoldHmiId&&g_oeTitleHandles[0]);++m){
            if(!maps[m].w||maps[m].end-maps[m].start<0x80)continue;
            const unsigned int* cur=(const unsigned int*)(unsigned long)maps[m].start;
            const unsigned int* end=(const unsigned int*)(unsigned long)((maps[m].end-0x80+4)&~3ULL);
            for(;cur<end&&!(g_oeHoldHmiId&&g_oeTitleHandles[0]);++cur){
                if(*cur!=btnVt)continue;
                const unsigned long p=(unsigned long)cur;
                // secondary vtable at +4 must share CAbstractEntryButton's type_info with offset-to-top == -4
                const unsigned long v2=*(volatile unsigned int*)(p+4);
                if(!oeInRodata(maps,nmaps,v2)||!oeInRodata(maps,nmaps,v2-8))continue;
                if(*(unsigned int*)(v2-4)!=g_oeBtnTi||*(int*)(v2-8)!=-4)continue;

                const unsigned long btn=(unsigned long)p;
                // vtable slots of btn and app (README.md, Vtable slots used)
                const unsigned long app=((unsigned long(*)(unsigned long))(*(unsigned int*)(g_oeBtnVt+92)))(btn);
                if(!app||!oeInMaps(maps,nmaps,app,0))continue;
                const unsigned long appVt=*(volatile unsigned int*)app;
                if(!oeInRodata(maps,nmaps,appVt)||!oeInRodata(maps,nmaps,appVt+123))continue;
                const unsigned long appDesc=((unsigned long(*)(unsigned long))(*(unsigned int*)(appVt+120)))(app);
                if(!appDesc||!oeInMaps(maps,nmaps,appDesc,0)||!oeInMaps(maps,nmaps,appDesc+155,0))continue;
                const unsigned long descVt=*(volatile unsigned int*)appDesc;
                if(!oeInRodata(maps,nmaps,descVt)||!oeInRodata(maps,nmaps,descVt+15))continue;
                const unsigned long nameStr=((unsigned long(*)(unsigned long))(*(unsigned int*)(descVt+12)))(appDesc);
                char appName[64];
                if(!oeReadHmiString(maps,nmaps,nameStr,appName,sizeof appName))continue;
                if(!strstr(appName,"NbtAndroidAuto"))continue;

                // CRemoteApplicationIds is at *(appDesc + 152); its +128 BST maps remoteId to global HmiId
                const unsigned long remIds=*(volatile unsigned int*)(appDesc+152);
                if(remIds&&oeInMaps(maps,nmaps,remIds+128,0)&&!g_oeHoldHmiId){
                    const unsigned long root=*(volatile unsigned int*)(remIds+128);
                    const unsigned long hmiId=oeBstLookup(maps,nmaps,root,kHoldState);
                    if(hmiId){
                        g_oeHoldHmiId=hmiId;
                        char msg[160];
                        snprintf(msg,sizeof msg,"oe plugin: app='%s' hold state %u -> HmiId %lu",appName,kHoldState,hmiId);
                        plog(msg,0);
                    }
                }
                // vtable slots of btn and prov (README.md, Vtable slots used)
                if(!g_oeTitleHandles[0]){
                    const unsigned long prov=((unsigned long(*)(unsigned long))(*(unsigned int*)(g_oeBtnVt+96)))(btn);
                    if(prov&&oeInMaps(maps,nmaps,prov,0)){
                        const unsigned long provVt=*(volatile unsigned int*)prov;
                        if(oeInRodata(maps,nmaps,provVt)&&oeInRodata(maps,nmaps,provVt+31)){
                            typedef OeResHandle (*GetTextHandleFn)(unsigned long,unsigned,int);
                            const GetTextHandleFn fn=*(const GetTextHandleFn*)(provVt+28);
                            static const unsigned kTitleIds[3]={kTxtTitleAny,kTxtTitleAndroid,kTxtTitleCarPlay};
                            for(int k=0;k<3;++k){
                                const OeResHandle h=fn(prov,kTitleIds[k],1);
                                if(((h.raw>>24)&0xff)==0x20) g_oeTitleHandles[k]=h.raw;
                            }
                            if(g_oeTitleHandles[0]){
                                char msg[192];
                                snprintf(msg,sizeof msg,"oe plugin: title handles any=0x%08lx android=0x%08lx carplay=0x%08lx",
                                         g_oeTitleHandles[0],g_oeTitleHandles[1],g_oeTitleHandles[2]);
                                plog(msg,0);
                            }
                        }
                    }
                }
            }
        }
    } else {
        plog("oe plugin: fault while resolving plugin ids",0);
    }
    sigaction(SIGSEGV,&old,NULL);
}
}
