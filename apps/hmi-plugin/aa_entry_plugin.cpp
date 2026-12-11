// libNbtAndroidAutoMain.so: the CarPlay / Android Auto app, an iDrive plugin; see README.md
#include "apps/hmi-plugin/nbt_image_abi.hpp"
#include <unistd.h>
#include <pthread.h>
#include <new>
#include "core/contract/ram3_audio.h"
#include "core/contract/ram3_car.h"
#include "core/contract/ram3_package.h"
#include "core/contract/ram3_phone.h"
#include "core/contract/ram3_screen.h"
#include "apps/hmi-plugin/plugin_app_abi.hpp"
#include "apps/hmi-plugin/log.hpp"
#include "apps/hmi-plugin/slot.hpp"
#include "apps/hmi-plugin/settings.hpp"
#include "apps/hmi-plugin/ids.hpp"
#include "apps/hmi-plugin/status.hpp"
#include "apps/hmi-plugin/service.hpp"
#include "apps/hmi-plugin/cds.hpp"
#include "apps/hmi-plugin/entry.hpp"
#include "apps/hmi-plugin/call_screen.hpp"
#include "apps/hmi-plugin/sys_restart.hpp"
#include "apps/hmi-plugin/oe.hpp"
using namespace hmi_plugin;
namespace hmi_plugin {
void CdsSubscribe::run() {
    if(!app||g_stopping)return;
    bmw::BasicString<char> g("driving.gear"),p("sensors.PDCStatus"),d("controls.headlights"),c("communication.currentCallInfo");
    bmw::BasicString<char> kp("driving.keyPosition"),hd("hmi.display");
    bmw::CdsDelegate dg={app,&onGear},dp={app,&onPdc},dd={app,&onHeadlights},dc={app,&onCallInfo};
    bmw::CdsDelegate dk={app,&onKeyPosition},dh={app,&onHmiDisplay};
    app->cdsAddPropertyChangedEventHandler(g,0,dg);
    app->cdsAddPropertyChangedEventHandler(p,0,dp);
    app->cdsAddPropertyChangedEventHandler(d,0,dd);
    app->cdsAddPropertyChangedEventHandler(c,0,dc);
    app->cdsAddPropertyChangedEventHandler(kp,0,dk);
    app->cdsAddPropertyChangedEventHandler(hd,0,dh);
    for(int i=0;i<kTrips;++i){
        bmw::BasicString<char> t(kTripNames[i]);
        bmw::CdsDelegate dt={app,kTripFns[i]};
        app->cdsAddPropertyChangedEventHandler(t,0,dt);
    }
    // only for the boost and torque page: without it installed nothing new is subscribed
    torque=access(kTorqueWanted,F_OK)==0;
    if(torque){
        const unsigned torqueIntervalMs = 100;
        bmw::BasicString<char> name(kTorqueName);
        bmw::CdsDelegate torqueDelegate = {app,&onTorque};
        app->cdsAddPropertyChangedEventHandler(name,torqueIntervalMs,torqueDelegate);
    }
    plog("CDS engine.torque subscribed",torque?1:0);
    // diagnostic, log only (see onGraphicalContext); the file ctx-log.off in the package's folder leaves it out
    if(access("/var/opt/hmi/data/rw/NbtAndroidAutoRT/ctx-log.off",F_OK)!=0){
        bmw::BasicString<char> gc("hmi.graphicalContext");
        bmw::CdsDelegate dgc={app,&onGraphicalContext};
        app->cdsAddPropertyChangedEventHandler(gc,0,dgc);
        ctxLog=true;
        plog("CDS handler for hmi.graphicalContext registered (log only)",0);
    }
    registered=true;
    plog("CDS handlers for driving.gear, sensors.PDCStatus, controls.headlights, communication.currentCallInfo, driving.keyPosition, hmi.display and the trip computer registered",0);
}
}
namespace {
int g_sysHandlerObject=0;   // a null delegate object makes the HMI skip the handler
CdsSubscribe g_cds;
}
namespace hmi_plugin {
SysPoll g_sysPoll;

Entry entry;
}
namespace {
// Run the first OE takeover attempt asynchronously on PluginApp's thread so create() returns immediately and never
// stalls HmiMain3D startup or boot.sh launch.
class OeStart : public bmw::Runnable {
public:
    void run() { if(!entry.stopping) oeDeferredTick(); }
};
static OeStart g_oeStart;

bool created=false;
// the hold state's pages and timers on this PluginApp
void createEntry(bmw::PluginApp* app) {
    entry.app=app;entry.stopping=false;entry.polling=false;entry.checker.e=&entry;entry.checker.pending=false;entry.verifier.e=&entry;entry.verifier.pending=false;
    entry.focusMask=entry.visibleMask=0;
    entry.backAdvanced.app=app;entry.backAbout.app=app;
    entry.target.app=app;entry.target.e=&entry;entry.target.active=false;
}
void addBoxHandlers(bmw::PluginApp* app) {
    for(int i=0;i<kBoxCount;++i){
        bmw::ActionDelegate onBox={&entry.boxSlots[i],&Entry::boxAction};
        app->addHandler(kBoxes[i].action,onBox);
    }
}
void addChoiceHandlers(bmw::PluginApp* app) {
    int k=0;
    for(int c=0;c<kChoiceCount;++c)
        for(int i=0;i<kChoices[c].n;++i,++k){
            bmw::ActionDelegate onChoice={&entry.choiceSlots[k],&Entry::choiceAction};
            app->addHandler(kChoices[c].firstAction+i,onChoice);
        }
}
void addHoldHandlers(bmw::PluginApp* app) {
    for(unsigned i=0;i<kHoldCount;++i){
        bmw::ActionDelegate onHold={&entry.slots[i],&Entry::holdFocus};
        bmw::ActionDelegate onHoldVisible={&entry.slots[i],&Entry::holdVisibility};
        app->addHandler(kHoldState+i,kFocus,onHold);
        app->addHandler(kHoldState+i,kVisible,onHoldVisible);  // type 11 = VISIBLE, as BMW's ActiveSeating registers it
    }
}
// boot.sh's start and the slot's mark (service.cpp), detached
void startThreads(bool checkSlot) {
    pthread_attr_t at; pthread_t th;
    pthread_attr_init(&at); pthread_attr_setdetachstate(&at,PTHREAD_CREATE_DETACHED);
    pthread_create(&th,&at,autostartThread,0);
    plog("loaded from slot",g_slot);
    if(checkSlot)pthread_create(&th,&at,provenThread,0);
    pthread_attr_destroy(&at);
}
bmw::IPluginApp* startEntry(bmw::PluginApp* app, bool checkSlot) {
    created=true;
    touch(kHidden);   // nothing is shown before the page is opened
    unlink(kShowRequest);                       // a request left from before this HMI start
    plog("app start at create",app->start()?1:0);
    app->post(&g_oeStart,200);   // OE takeover runs off the plugin-load thread, so HmiMain3D and boot.sh start at once
    entry.target.active=true;app->post(&entry.target,5000);   // show requests (Start at boot) before the page is opened
    startTorque(app);
    g_cds.registered=false;g_cds.app=app;app->post(&g_cds,3000);
    startThreads(checkSlot);
    return reinterpret_cast<bmw::IPluginApp*>(app);
}
// addHandler takes the delegates by reference: they live until create returns
bmw::IPluginApp* create(bmw::IDispatcher& d,const char* name,const bmw::Bundle& p,const bmw::Bundle& c) {
    if(created)return 0;
    g_stopping=0;
    unlink(kHmiDown);
    const bool checkSlot = slotAttemptFind();
    bmw::PluginApp* app=new bmw::PluginApp(d,bmw::BasicString<char>(name),p,c);
    createEntry(app);
    bmw::ActionDelegate onSettings={&entry,&Entry::settingsFocus};
    app->addHandler(kSettingsState,kFocus,onSettings);
    bmw::ActionDelegate onAdvanced={&entry,&Entry::advancedFocus};
    app->addHandler(kAdvancedState,kFocus,onAdvanced);
    bmw::ActionDelegate onReset={&entry,&Entry::resetFocus};
    app->addHandler(kResetState,kFocus,onReset);
    addBoxHandlers(app);
    bmw::ActionDelegate onListen={&entry,&Entry::listenAction};
    app->addHandler(kListenAction,onListen);
    bmw::ActionDelegate onOpenApp={&entry,&Entry::openAppAction};
    app->addHandler(kOpenAppAction,onOpenApp);
    bmw::ActionDelegate onTui={&entry,&Entry::tuiAction};
    app->addHandler(kTuiAction,onTui);
    bmw::ActionDelegate onYes={&entry,&Entry::resetYes};
    app->addHandler(kResetYes,onYes);
    bmw::ActionDelegate onNo={&entry,&Entry::resetNo};
    app->addHandler(kResetNo,onNo);
    addChoiceHandlers(app);
    bmw::ActionDelegate onRebootNo={&entry,&Entry::rebootNo};
    app->addHandler(kRebootNo,onRebootNo);
    bmw::ActionDelegate onGain={&entry,&Entry::gainAction};
    app->addHandler(kGainAction,onGain);
    bmw::ActionDelegate onGainChange={&entry,&Entry::gainChangeAction};
    app->addHandler(kGainChangeAction,onGainChange);
    bmw::ActionDelegate onDpi={&entry,&Entry::dpiAction};
    app->addHandler(kDpiAction,onDpi);
    bmw::ActionDelegate onAbout={&entry,&Entry::aboutFocus};
    app->addHandler(kAboutState,kFocus,onAbout);
    bmw::ActionDelegate onSlotNo={&entry,&Entry::slotNo};
    app->addHandler(kSlotNo,onSlotNo);
    bmw::ActionDelegate onLogging={&entry,&Entry::loggingFocus};
    app->addHandler(kLogState,kFocus,onLogging);
    addHoldHandlers(app);
    g_sysApp=app;
    bmw::ActionDelegate onSysAsk={&g_sysHandlerObject,&sysAskFocus};
    app->addHandler(kSysAskState,kFocus,onSysAsk);
    bmw::ActionDelegate onSysGo={&g_sysHandlerObject,&sysGoFocus};
    app->addHandler(kSysGoState,kFocus,onSysGo);
    bmw::ActionDelegate onSlotAsk={&g_sysHandlerObject,&slotAskFocus};
    app->addHandler(kSlotAskState,kFocus,onSlotAsk);
    return startEntry(app, checkSlot);
}
void destroy(bmw::IPluginApp* p) {
    if(!created)return;
    plog("destroy()",0);
    g_stopping=1;
    entry.stopping=true;
    oeRestoreVtables();
    touch(kHidden);
    touch(kHmiDown);
    g_cds.unsubscribe();
    g_cds.app=0;
    entry.checker.e=0;entry.verifier.e=0;entry.redirectCheck.e=0;entry.keyWatch.e=0;
    entry.backAdvanced.app=0;entry.backAbout.app=0;entry.target.active=false;entry.target.app=0;g_sysApp=0;
    bmw::PluginApp* app=reinterpret_cast<bmw::PluginApp*>(p);
    // ~PluginApp skips stop() (it only deactivates in state 2): stop() lets PluginAppHandler drain and unregisters from
    // the dispatcher (no-op if already stopped)
    app->stop();
    delete app;
    entry.app=0;
    created=false;
}
}
struct PluginAppInfo {
    uint16_t major,minor;const char* name;const char* vendor;
    bmw::IPluginApp*(*create)(bmw::IDispatcher&,const char*,const bmw::Bundle&,const bmw::Bundle&);
    void(*destroy)(bmw::IPluginApp*);
};
typedef char InfoSize[(sizeof(PluginAppInfo)==20)?1:-1];
extern "C" { PluginAppInfo pluginAppInfo={1,0,"NbtAndroidAuto","NBT-Project",create,destroy}; }
