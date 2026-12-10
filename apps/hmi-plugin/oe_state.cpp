// the Online Entertainment takeover's state: what it found, the hooked objects and vtables
#include "apps/hmi-plugin/oe.hpp"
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
// takes over BMW's Online Entertainment row in Multimedia (command id 4, audio source f3) as "CarPlay / Android Auto"
// by swapping vtable pointers in heap objects (README.md, Online Entertainment takeover)
sigjmp_buf g_oeJump;
void oeSegvGuard(int) { siglongjmp(g_oeJump,1); }
pthread_mutex_t g_oeMu=PTHREAD_MUTEX_INITIALIZER;
// resolved build-independent symbols, RTTI offsets, live heap objects, and replacement vtables
unsigned long g_oeSelVt=0,g_oeSelTi=0;
unsigned long g_oeSvcVt=0,g_oeSvcTi=0;
unsigned long g_oeBtnVt=0,g_oeBtnTi=0;
unsigned long g_oeAppMgrVt=0;
unsigned long g_oeAdd=0,g_oeRowVis=0,g_oeRowVisCmd=0,g_oeSetVal=0;
long g_oeSelBase=-1,g_oeSelEnd=-1,g_oeSelProvOff=-1,g_oeSelConnOff=-1,g_oeSelCtxOff=-1;
long g_oeSvcBspOff=-1,g_oeSvcProvOff=-1,g_oeSvcCtxOff=-1;
int g_oeCmdId=-1;

unsigned long g_oeSelObj=0,g_oeSvcObj=0,g_oeModelQ=0,g_oeAppMgrObj=0;
unsigned long g_oeHoldHmiId=0;       // global HmiId for our hold state 13 (e.g., 70001)
unsigned long g_oeTitleHandles[3]={0,0,0}; // SHmiResourceHandle for Any(1), Android(58), Apple CarPlay(57)
bool g_oeHooked=false;
bool g_oeAppMgrHooked=false;
bool g_oeRegistered=false;
int g_oeAppliedTitleKind=-1;         // -1 = not yet applied; 0 = Any, 1 = Android Auto, 2 = Apple CarPlay
bool g_oeGiveUp=false;
int g_oeRetries=0;
long long g_oeNextTryMs=0;
volatile int g_oeLeaveBack=0;
long long g_oeLeaveBackAtMs=0;
long long g_oeSrcChangeMs=0;   // last audio source change on tHMI_Main (guards oeHookRequestBestState)
int g_oeMacroSavedHold=0;
int g_oeAudioCmdSlot=-1;
unsigned long g_oeGetAudioCmdFn=0;
unsigned long g_oeGetAudioDevFn=0,g_oeGetActiveSrcFn=0,g_oeIsMmSrcFn=0;

// replacement vtables in writable .data (each starts with [0]=offset_to_top, [1]=type_info*, [2..]=slots)
unsigned long g_oeSvcVtNew[2+64];
unsigned long g_oeSvcBspVtNew[2+32];
unsigned long g_oeSvcProvVtNew[2+16];
unsigned long g_oeSelVtNew[2+128];
unsigned long g_oeSelProvVtNew[2+16];
unsigned long g_oeSelConnVtNew[2+8];
unsigned long g_oeAppMgrVtNew[2+16];
unsigned long g_oeSvcVtOrig=0,g_oeSvcBspVtOrig=0,g_oeSvcProvVtOrig=0;
unsigned long g_oeSelVtOrig=0,g_oeSelProvVtOrig=0,g_oeSelConnVtOrig=0,g_oeAppMgrVtOrig=0;
unsigned long g_oeOrigGetBestState=0;
unsigned long g_oeOrigGetBestStateImpl=0;
unsigned long g_oeOrigOnConn0=0,g_oeOrigOnConn1=0;
unsigned long g_oeOrigGetActiveApp=0;
unsigned long g_oeOrigActivateMacroApp=0;
}
