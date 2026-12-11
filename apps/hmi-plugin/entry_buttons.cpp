// the buttons: Listen, Reset, the questions' No, and the hold state's two actions
#include "apps/hmi-plugin/entry.hpp"
#include "apps/hmi-plugin/ids.hpp"
#include "apps/hmi-plugin/log.hpp"
#include "apps/hmi-plugin/status.hpp"
#include "apps/hmi-plugin/sys_restart.hpp"
#include "core/contract/ram3_audio.h"
#include <unistd.h>
namespace hmi_plugin {
// "Listen to audio": nbt_knob switches the source and starts the music
bool Entry::listenAction(void* self,const bmw::Parcel&) {
    Entry* e=static_cast<Entry*>(self);
    readStatus(&e->running);
    plog("listen to audio, session running",e->running?1:0);
    if(e->running)touch(RAM3_LISTEN);
    e->showModels(true);
    if(e->running&&!e->shownListen)e->app->updateModel(kListenModel,true);   // ticked at once, nbt_knob follows
    return true;
}
// the TerminalUI hold state's action: the controller events iDrive gives the state (see kTuiAction)
bool Entry::openAppAction(void* self,const bmw::Parcel&) {   // combinedAction 727 ran (kEvOpenApp)
    (void)self;
    plog("app opened by the action event (combined action ran)",0);
    return true;
}
bool Entry::tuiAction(void* self,const bmw::Parcel&) {
    static int count=0;
    (void)self;
    if(++count<=50||count%100==0)plog("TerminalUI action, count",count);
    return true;
}
// "Reset values": Yes = every setting to its default; both back to page 42 (Advanced)
bool Entry::resetYes(void* self,const bmw::Parcel&) {
    Entry* e=static_cast<Entry*>(self);
    char path[128];
    for(int i=0;i<kFlags;++i){pkgPath(kFlagFile[i],path,sizeof(path));unlink(path);}
    for(size_t i=0;i<sizeof(kOldFlags)/sizeof(kOldFlags[0]);++i){pkgPath(kOldFlags[i],path,sizeof(path));unlink(path);}
    for(int c=0;c<kChoiceCount;++c){pkgPath(kChoices[c].file,path,sizeof(path));unlink(path);}
    pkgPath(kGain.file,path,sizeof(path));unlink(path);
    unlink(kGainLive);
    const Choice dpi=dpiChoice();
    const int dpiBefore=choiceGet(dpi);
    pkgPath(kDpi.file,path,sizeof(path));unlink(path);
    plog("settings reset to their defaults",0);
    if(dpiBefore!=dpi.def)e->reconnectForDpi(kDpiMin+dpi.def*kDpiStep);
    e->showModels(true);
    e->backAdvanced.go(300);
    return true;
}
bool Entry::resetNo(void* self,const bmw::Parcel&) {
    Entry* e=static_cast<Entry*>(self);
    plog("settings reset: no",0);
    e->backAdvanced.go(300);
    return true;
}
// "Reboot": No = back to page 42 (Yes is the XML's hmiAction to page 34)
bool Entry::rebootNo(void* self,const bmw::Parcel&) {
    Entry* e=static_cast<Entry*>(self);
    plog("reboot: no",0);
    e->backAdvanced.go(300);
    return true;
}
// "Reboot and use slot B / A" (page 53): No = back to About
bool Entry::slotNo(void* self,const bmw::Parcel&) {
    Entry* e=static_cast<Entry*>(self);
    plog("reboot and use a slot: no",g_pendingSlot);
    g_pendingSlot=0;
    e->backAbout.go(300);
    return true;
}
}
