// the Online Entertainment takeover's shared state and steps (README.md, Online Entertainment takeover)
#ifndef HMI_PLUGIN_OE_HPP
#define HMI_PLUGIN_OE_HPP
#include "apps/hmi-plugin/hidden.hpp"
#include <pthread.h>
#include <setjmp.h>
#include <stddef.h>
#include <sys/procfs.h>
namespace hmi_plugin {
AA_HIDDEN void oeDeferredTick();
AA_HIDDEN void oeSyncRowLabel(int kind);
class Entry;
AA_HIDDEN void oeProcessLeaveBack(Entry* e);
extern AA_HIDDEN sigjmp_buf g_oeJump;
AA_HIDDEN void oeSegvGuard(int);
extern AA_HIDDEN pthread_mutex_t g_oeMu;
struct AA_HIDDEN OeMap { unsigned long long start,end; int x,w; };
extern AA_HIDDEN unsigned long g_oeSelVt,g_oeSelTi;
extern AA_HIDDEN unsigned long g_oeSvcVt,g_oeSvcTi;
extern AA_HIDDEN unsigned long g_oeBtnVt,g_oeBtnTi;
extern AA_HIDDEN unsigned long g_oeAppMgrVt;
extern AA_HIDDEN unsigned long g_oeAdd,g_oeRowVis,g_oeRowVisCmd,g_oeSetVal;
extern AA_HIDDEN long g_oeSelBase,g_oeSelEnd,g_oeSelProvOff,g_oeSelConnOff,g_oeSelCtxOff;
extern AA_HIDDEN long g_oeSvcBspOff,g_oeSvcProvOff,g_oeSvcCtxOff;
extern AA_HIDDEN int g_oeCmdId;
extern AA_HIDDEN unsigned long g_oeSelObj,g_oeSvcObj,g_oeModelQ,g_oeAppMgrObj;
extern AA_HIDDEN unsigned long g_oeHoldHmiId;
extern AA_HIDDEN unsigned long g_oeTitleHandles[3];
extern AA_HIDDEN bool g_oeHooked;
extern AA_HIDDEN bool g_oeAppMgrHooked;
extern AA_HIDDEN bool g_oeRegistered;
extern AA_HIDDEN int g_oeAppliedTitleKind;
extern AA_HIDDEN bool g_oeGiveUp;
extern AA_HIDDEN int g_oeRetries;
extern AA_HIDDEN long long g_oeNextTryMs;
extern AA_HIDDEN volatile int g_oeLeaveBack;
extern AA_HIDDEN long long g_oeLeaveBackAtMs;
extern AA_HIDDEN long long g_oeSrcChangeMs;
extern AA_HIDDEN int g_oeMacroSavedHold;
extern AA_HIDDEN int g_oeAudioCmdSlot;
extern AA_HIDDEN unsigned long g_oeGetAudioCmdFn;
extern AA_HIDDEN unsigned long g_oeGetAudioDevFn,g_oeGetActiveSrcFn,g_oeIsMmSrcFn;
extern AA_HIDDEN unsigned long g_oeSvcVtNew[2+64];
extern AA_HIDDEN unsigned long g_oeSvcBspVtNew[2+32];
extern AA_HIDDEN unsigned long g_oeSvcProvVtNew[2+16];
extern AA_HIDDEN unsigned long g_oeSelVtNew[2+128];
extern AA_HIDDEN unsigned long g_oeSelProvVtNew[2+16];
extern AA_HIDDEN unsigned long g_oeSelConnVtNew[2+8];
extern AA_HIDDEN unsigned long g_oeAppMgrVtNew[2+16];
extern AA_HIDDEN unsigned long g_oeSvcVtOrig,g_oeSvcBspVtOrig,g_oeSvcProvVtOrig;
extern AA_HIDDEN unsigned long g_oeSelVtOrig,g_oeSelProvVtOrig,g_oeSelConnVtOrig,g_oeAppMgrVtOrig;
extern AA_HIDDEN unsigned long g_oeOrigGetBestState;
extern AA_HIDDEN unsigned long g_oeOrigGetBestStateImpl;
extern AA_HIDDEN unsigned long g_oeOrigOnConn0,g_oeOrigOnConn1;
extern AA_HIDDEN unsigned long g_oeOrigGetActiveApp;
extern AA_HIDDEN unsigned long g_oeOrigActivateMacroApp;
AA_HIDDEN int oeMaps(procfs_mapinfo* info,int cap,OeMap* out,int omax);
AA_HIDDEN int oeInMaps(const OeMap* m,int n,unsigned long a,int needExec);
AA_HIDDEN int oeInRodata(const OeMap* m,int n,unsigned long a);
AA_HIDDEN unsigned long oeFindStr(const OeMap* m,int n,const char* s);
AA_HIDDEN int oeIsFunc(unsigned long f);
AA_HIDDEN unsigned long oeFuncByPushRef(const OeMap* m,int n,unsigned long imm);
AA_HIDDEN unsigned long oeVtableByRtti(const OeMap* m,int n,unsigned long nameAddr);
AA_HIDDEN const char* oeTiName(const OeMap* m,int n,unsigned long ti);
AA_HIDDEN long oeBaseOffset(const OeMap* m,int n,unsigned long ti,const char* want,long off,int depth,
                            long parentEnd,long* end);
AA_HIDDEN int oeCmdIdByTrace(const OeMap* m,int n,const char* fmt,int* sites);
AA_HIDDEN unsigned long oeThunkTarget(const OeMap* m,int n,unsigned long thk);
AA_HIDDEN int oeCopyVtable(const OeMap* m,int n,unsigned long origVt,unsigned long* dst,int maxSlots);
AA_HIDDEN int oeFindSlot(const unsigned long* vtSlots,int cnt,unsigned long target,int fallback);
AA_HIDDEN unsigned long oeClassTi(const OeMap* m,int n,unsigned long x);
AA_HIDDEN unsigned long oeModelIn(const OeMap* m,int n,unsigned long x,int words,long* at);
AA_HIDDEN unsigned long oeBstLookup(const OeMap* m,int n,unsigned long root,unsigned long key);
AA_HIDDEN int oeReadHmiString(const OeMap* m,int n,unsigned long sObj,char* out,size_t cap);
AA_HIDDEN void oeApplyRowLabelLocked(int kind);
AA_HIDDEN void oeEnsureDeferredLocked();
AA_HIDDEN void oeResolvePluginIdsLocked();
AA_HIDDEN void oeHookOnConn0(void* selfSel);
AA_HIDDEN void oeHookOnConn0Thunk(void* selfConn);
AA_HIDDEN void oeHookOnConn1(void* selfSel);
AA_HIDDEN void oeHookOnConn1Thunk(void* selfConn);
AA_HIDDEN void oeHookActivateMacroApplication(void* self,int macroApp,bool open);
AA_HIDDEN void oeHookRequestBestState(void* self,unsigned userParam,int requestFocus,int forceStateChange);
AA_HIDDEN void oeHookRequestBestStateBsp(void* selfBsp,unsigned userParam,int requestFocus,
                                         int forceStateChange);
AA_HIDDEN unsigned long oeHookGetBestState(void* selfBsp,unsigned userParam,int ignoreZone,int trace);
AA_HIDDEN unsigned long oeHookGetBestStateImpl(void* self,unsigned userParam);
AA_HIDDEN unsigned long oeHookGetBestStateImplBsp(void* selfBsp,unsigned userParam);
AA_HIDDEN void oeHookSvcProvChanged(void*);
AA_HIDDEN void oeHookSvcProvChangedThunk(void* selfProv);
AA_HIDDEN void oeHookSelProvChanged(void*);
AA_HIDDEN void oeHookSelProvChangedThunk(void* selfProv);
AA_HIDDEN void oeTakeoverAttempt();
AA_HIDDEN void oeRestoreVtables();
}
#endif
