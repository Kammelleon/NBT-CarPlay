// the checkboxes, the selection pages and the two gauges
#include "apps/hmi-plugin/entry.hpp"
#include "apps/hmi-plugin/ids.hpp"
#include "apps/hmi-plugin/log.hpp"
#include "apps/hmi-plugin/status.hpp"
#include <unistd.h>
namespace hmi_plugin {
// a checkbox (raAction): flip its flag, tick it as the flag now says (one press per 300 ms)
bool Entry::boxAction(void* self,const bmw::Parcel&) {
    BoxSlot* slot=static_cast<BoxSlot*>(self);
    Entry* e=slot->e;
    const Box& b=kBoxes[slot->i];
    const long long tm=now_ms();
    if(tm-e->lastBoxMs<300){plog("checkbox ignored: pressed just before",(int)b.action);return true;}
    e->lastBoxMs=tm;
    flagWrite(b.flag,!flagSet(b.flag));
    if(b.flag==kFlagPanelAuto){   // "Show info overlay": the start of every session and the one running now
        if(flagSet(b.flag)){unlink(RAM3_PANEL_PAGE2);unlink(RAM3_PANEL_OFF);}
        else touch(RAM3_PANEL_OFF);
    }
    plog("checkbox, action",(int)b.action);
    plog("  ticked now",flagSet(b.flag)==b.tickedWhenSet?1:0);
    e->showModels(false);
    if(b.flag==kFlagSessionLogs&&e->app)e->loggingModels();   // the Logging page's grey lines follow the tick
    return true;
}
// a radiobutton of a selection page: that option (see kChoices), then back to Advanced
bool Entry::choiceAction(void* self,const bmw::Parcel&) {
    ChoiceSlot* slot=static_cast<ChoiceSlot*>(self);
    Entry* e=slot->e;
    const Choice& ch=kChoices[slot->c];
    const long long tm=now_ms();
    if(tm-e->lastBoxMs<300){plog("selection ignored: pressed just before",(int)(ch.firstAction+slot->i));return true;}
    e->lastBoxMs=tm;
    choiceSet(ch,slot->i);
    plog(ch.name,slot->i);
    e->shownChoice[slot->c]=-1;   // every option's model again: a click on the ticked one may have unticked it
    e->showModels(false);
    e->backAdvanced.go(300);
    return true;
}
// gauges (Audio gain, Android Auto DPI): the raAction comes when the change ends; its parcel is the action id
// (uint16) and the value (int32), big-endian, e.g. "03 a3 00 00 00 09": the value is the last 4 bytes (README.md)
bool Entry::gaugeValue(const bmw::Parcel& p,const char* what,int* value) {
    const unsigned n=p.size();
    const unsigned char* d=p.getRawData();
    if(!d||n<4){plog("gauge without a value, parcel bytes",(int)n);return false;}
    const unsigned char* v=d+n-4;
    *value=(int)((unsigned)v[0]<<24|(unsigned)v[1]<<16|(unsigned)v[2]<<8|(unsigned)v[3]);
    plog(what,*value);
    return true;
}
bool Entry::gainChangeAction(void* self,const bmw::Parcel& p) {
    Entry* e=static_cast<Entry*>(self);
    int db;
    if(!gaugeValue(p,"audio gain change, dB",&db))return true;
    const int i=gaugeStep(db,kGainMin,kGainStep,kGain.n);
    writeGainLive(i);
    // CAbstractGauge::onModelChanged refreshes both the gauge bar (raGaugeModel) and label (textModel) whenever
    // either model changes; update raGaugeModel first so updating textModel does not snap the bar back to 0.
    e->app->updateModel(kGainModel,kGainMin+i*kGainStep);
    bmw::TextID tg(kGain.firstText+i);e->app->updateModel(kGain.rowModel,tg);
    return true;
}
bool Entry::gainAction(void* self,const bmw::Parcel& p) {
    Entry* e=static_cast<Entry*>(self);
    int db;
    if(!gaugeValue(p,"audio gain gauge, dB",&db))return true;
    choiceSet(kGain,gaugeStep(db,kGainMin,kGainStep,kGain.n));
    unlink(kGainLive);
    e->shownGain=-1;   // the gauge's value and text again: the snapped step
    e->showModels(false);
    return true;
}
// the Android Auto DPI gauge (see kDpi), as Audio gain's; a new DPI during an Android Auto session: the phone again
bool Entry::dpiAction(void* self,const bmw::Parcel& p) {
    Entry* e=static_cast<Entry*>(self);
    int dpi;
    if(!gaugeValue(p,"Android Auto DPI gauge",&dpi))return true;
    const Choice c=dpiChoice();
    const int before=choiceGet(c), i=gaugeStep(dpi,kDpiMin,kDpiStep,c.n);
    choiceSet(c,i);
    e->shownDpi=-1;
    e->showModels(false);
    if(i!=before)e->reconnectForDpi(kDpiMin+i*kDpiStep);
    return true;
}
// Android Auto's DPI changed (the gauge, Reset): during an Android Auto session native_service connects the phone
// again, which takes the DPI then (see kDpi); otherwise the next session takes it
void Entry::reconnectForDpi(int dpi) {
    readStatus(&running);
    if(running&&g_phoneKind==1){
        touch(kReconnectFile);
        plog("Android Auto DPI changed during an Android Auto session: reconnect requested",dpi);
    }else plog("Android Auto DPI changed: for the next Android Auto session",dpi);
}
}
