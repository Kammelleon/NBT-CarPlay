// the plugin's pages: the hold state, the settings pages and their timers (Runnables)
#ifndef HMI_PLUGIN_ENTRY_HPP
#define HMI_PLUGIN_ENTRY_HPP
#include "apps/hmi-plugin/hidden.hpp"
#include "apps/hmi-plugin/plugin_app_abi.hpp"
#include "apps/hmi-plugin/settings.hpp"
namespace hmi_plugin {
class Entry;
// hold states: nested inert states, 13 up (README.md, Hold states)
const unsigned kHoldCount=1;
// decides shortly after a hold state lost the focus: nothing if another hold state has it, hide after a hard key or
// when the page was left, one rate-limited re-hold if a hold state is still visible
class AA_HIDDEN Checker : public bmw::Runnable {
public:
    Entry* e; bool pending;
    Checker():e(0),pending(false) {}
    void run();
};
// 2.5 s after a re-hold attempt a hold state must have the focus, else the picture is hidden so presses never drive
// an invisible iDrive page
class AA_HIDDEN Verifier : public bmw::Runnable {
public:
    Entry* e; bool pending;
    Verifier():e(0),pending(false) {}
    void run();
};
// 1 s after redirectJump's BACK: our page back, or the action event
class AA_HIDDEN RedirectCheck : public bmw::Runnable {
public:
    Entry* e; bool pending;
    RedirectCheck():e(0),pending(false) {}
    void go(unsigned delay);
    void run();
};
struct AA_HIDDEN HoldSlot { Entry* e; unsigned idx; };
class AA_HIDDEN KeyWatch : public bmw::Runnable {
public:
    Entry* e; bool pending;
    KeyWatch():e(0),pending(false) {}
    void start();
    void run();
};
// BACK as the driver would press it (nbt_knob sends it), back to the page before a question page (README.md, Question
// pages); 1.2 s later it is logged whether that page has the focus (menuMask)
class AA_HIDDEN BackTo : public bmw::Runnable {
public:
    bmw::PluginApp* app; Entry* e; unsigned bit; const char* name; bool checking;
    BackTo(unsigned b,const char* n):app(0),e(0),bit(b),name(n),checking(false) {}
    void go(unsigned delay) { if(app){checking=false;app->post(this,delay);} }
    void run();
};
// HMI thread, every 250 ms once started: titles and texts by the phone, show requests
class AA_HIDDEN TargetPoll : public bmw::Runnable {
public:
    bmw::PluginApp* app; Entry* e; bool active;
    TargetPoll():app(0),e(0),active(false) {}
    void start() { if(!active&&app){active=true;app->post(this,0);} }
    void run();
};
struct AA_HIDDEN BoxSlot { Entry* e; int i; };
struct AA_HIDDEN ChoiceSlot { Entry* e; int c, i; };
class AA_HIDDEN Entry : public bmw::Runnable {
public:
    BoxSlot boxSlots[kBoxCount];
    ChoiceSlot choiceSlots[kChoiceSlots];
    int shownChoice[kChoiceCount];
    int shownGain;   // the Audio gain gauge's step as last set (-1: not yet)
    int shownDpi;    // the Android Auto DPI gauge's step as last set (-1: not yet)
    unsigned shownRedirectText; int shownFavEnabled;
    bmw::PluginApp* app;
    bool stopping, polling, running;
    unsigned focusMask, visibleMask, menuMask;   // menuMask: 1 menu, 2 settings, 4 advanced, 8 reset, 16 about,
                                                 // 64 logging
    unsigned shownText, shownListenText, shownTitle; int shownBox[kBoxCount], shownListen, shownListenEnabled;
    char shownStep[160]; int shownStepping;   // page 13's session stage (showStep): -1 not shown yet
    long window; unsigned holds; long lastSideHold, lastAutoHold;
    long long lastSideHoldMs, lastHoldMs, lastFocusMs, lastBoxMs;
    Checker checker;
    Verifier verifier;
    RedirectCheck redirectCheck;
    BackTo backAdvanced, backAbout;   // to page 42 (after Reset / Reboot: No / selection), 52 (after a slot's No)
    TargetPoll target;
    KeyWatch keyWatch;
    HoldSlot slots[kHoldCount];
    Entry();
    bool holdFocused() const { return focusMask!=0; }
    bool holdVisible() const { return visibleMask!=0; }
    void check(unsigned delay);
    void verify();
    void hold(const char* why,bool counted=true);
    static bool onAaSource();
    void showModels(bool force);
    void holdView(const char* why);
    void run();
    void startPolling(unsigned delay);
    void showStep(unsigned text);
    static bool menuFocusBit(Entry* e,const bmw::Parcel& p,unsigned bit,const char* what);
    static bool settingsFocus(void* self,const bmw::Parcel& p);
    static bool advancedFocus(void* self,const bmw::Parcel& p);
    static bool resetFocus(void* self,const bmw::Parcel& p);
    static bool aboutFocus(void* self,const bmw::Parcel& p);
    void aboutModels();
    static bool loggingFocus(void* self,const bmw::Parcel& p);
    void loggingModels();
    static bool boxAction(void* self,const bmw::Parcel&);
    static bool choiceAction(void* self,const bmw::Parcel&);
    static bool gaugeValue(const bmw::Parcel& p,const char* what,int* value);
    static bool gainChangeAction(void* self,const bmw::Parcel& p);
    static bool gainAction(void* self,const bmw::Parcel& p);
    static bool dpiAction(void* self,const bmw::Parcel& p);
    void reconnectForDpi(int dpi);
    static bool listenAction(void* self,const bmw::Parcel&);
    static bool openAppAction(void* self,const bmw::Parcel&);
    static bool tuiAction(void* self,const bmw::Parcel&);
    static bool resetYes(void* self,const bmw::Parcel&);
    static bool resetNo(void* self,const bmw::Parcel&);
    static bool rebootNo(void* self,const bmw::Parcel&);
    static bool slotNo(void* self,const bmw::Parcel&);
    long long showUntilMs;   // a show request was handled: until then, a lost focus is taken back once (Checker)
    // a show request's event is checked 1.1 s later (TargetPoll) and sent once more if not taken, before the Verifier's
    // 5 s; the retry gets no retry (README.md, Show request retry)
    long long showRetryAtMs;
    bool showAnyway;                       // that request was a long BACK without a session (its retry too)
    void showHold(const char* why,bool retry=true);
    static bool holdFocus(void* self,const bmw::Parcel& p);
    static bool redirectJump(Entry* e);
    static bool holdVisibility(void* self,const bmw::Parcel& p);
};
extern AA_HIDDEN Entry entry;
AA_HIDDEN bool showTooEarly();
}
#endif
