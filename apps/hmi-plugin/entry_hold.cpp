// the hold state: holding it, its focus and view, and the status poll of the pages
#include "apps/hmi-plugin/entry.hpp"
#include "apps/hmi-plugin/call_screen.hpp"
#include "apps/hmi-plugin/cds.hpp"
#include "apps/hmi-plugin/ids.hpp"
#include "apps/hmi-plugin/log.hpp"
#include "apps/hmi-plugin/service.hpp"
#include "apps/hmi-plugin/status.hpp"
#include <fcntl.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
namespace hmi_plugin {
Entry::Entry():app(0),stopping(false),polling(false),running(false),focusMask(0),visibleMask(0),menuMask(0),
        shownText(0),shownListenText(0),shownTitle(0),shownListen(-1),shownListenEnabled(-1),shownStepping(-1),
        window(0),holds(0),lastSideHold(0),lastAutoHold(0),lastSideHoldMs(-100000),lastHoldMs(-100000),
        lastFocusMs(0),lastBoxMs(-100000),
        backAdvanced(4,"back to the advanced page (BACK), there"),
        backAbout(16,"back to the about page (BACK), there"),showUntilMs(0),showRetryAtMs(0),showAnyway(false) {
    checker.e=this; verifier.e=this; redirectCheck.e=this; target.e=this; keyWatch.e=this; backAdvanced.e=this;
    backAbout.e=this;
    shownStep[0]=0;
    for(unsigned i=0;i<kHoldCount;++i){slots[i].e=this;slots[i].idx=i;}
    for(int i=0;i<kBoxCount;++i){shownBox[i]=-1;boxSlots[i].e=this;boxSlots[i].i=i;}
    int k=0;
    for(int c=0;c<kChoiceCount;++c){shownChoice[c]=-1;
        for(int i=0;i<kChoices[c].n;++i,++k){choiceSlots[k].e=this;choiceSlots[k].c=c;choiceSlots[k].i=i;}}
    shownRedirectText=0;shownFavEnabled=-1;shownGain=-1;shownDpi=-1;
}
void Entry::check(unsigned delay) {
    if(!checker.pending&&!stopping&&app){checker.pending=true;app->post(&checker,delay);} }
// 5 s: iDrive gives the focus back from the split screen only after about 4.4 s; 2.5 s hid the picture in between
void Entry::verify() { if(!verifier.pending&&!stopping&&app){verifier.pending=true;app->post(&verifier,5000);} }
// counted=false: a show request and its one follow-up (NAV key, parking assistant, AUX) are one per driver action
// and must not use up the loop guard
void Entry::hold(const char* why,bool counted) {
    // the checker (+30 ms) and the status poll (+50 ms) both sent the event on entry, 50 ms apart in the middle of
    // iDrive's page transition, and the first ignored event was such a pair; one event per second at most
    if(g_pdcActive){plog("hold skipped: parking assistant on");touch(kHidden);return;}
    const long long tm=now_ms();
    if(tm-lastHoldMs<1000){plog("hold skipped (one was just sent)");return;}
    lastHoldMs=tm;lastAutoHold=now_s();
    long t=now_s();
    if(t-window>=60){window=t;holds=0;}
    if(counted&&++holds>10){plog("hold refused by loop guard (10/min)");touch(kHidden);return;}
    plog(why,(int)holds);
    plog("  action event",(int)kEvOpenApp);
    plog("  ms since the last focus change",(int)(tm-lastFocusMs>100000?100000:tm-lastFocusMs));
    app->triggerEvent(kEvOpenApp);
    verify();
}
// the hold state's view at its focus: full screen with or without a session, hidden flag cleared either way, so
// nbt_knob handles MENU / BACK as on the picture (README.md, TerminalUI)
void Entry::holdView(const char* why) {
    static bmw::Parcel* on=new bmw::Parcel(true);
    app->setProperty(kHoldState,kTuiFullscreenProperty,*on);
    if(!g_pdcActive)unlink(kHidden);
    // the caller's text says "picture shown" also when the line above left the picture hidden (parking assistant
    // on): the log says which
    if(g_pdcActive)plog("hold state: focus, picture kept hidden: parking assistant on",running?1:0);
    else plog(why,running?1:0);
}
// HMI thread, every 500 ms while one of our pages has the focus: status text, the settings' models
void Entry::run() {
    if(stopping||!app){polling=false;return;}
    if(!holdFocused()&&!menuMask){polling=false;return;}
    unsigned text=readStatus(&running);
    if(text!=shownText){
        bmw::TextID th(holdText(text));app->updateModel(kHoldStatusModel,th);
        shownText=text;
    }
    showStep(text);
    showModels(false);
    app->post(this,500);
}
void Entry::startPolling(unsigned delay) { if(!polling&&!stopping){polling=true;app->post(this,delay);} }
void Entry::showHold(const char* why,bool retry) {
    const long long before=lastHoldMs;
    hold(why,false);
    if(retry&&lastHoldMs!=before)showRetryAtMs=lastHoldMs+1100;   // only when an event actually went out
}
bool Entry::holdFocus(void* self,const bmw::Parcel& p) {
    HoldSlot* s=static_cast<HoldSlot*>(self); Entry* e=s->e;
    bool focused=false;p.readBool(focused);
    if(focused)e->focusMask|=1u<<s->idx; else e->focusMask&=~(1u<<s->idx);
    e->lastFocusMs=now_ms();
    plog(focused?"hold focus 1, level":"hold focus 0, level",(int)s->idx);
    e->target.start();
    if(focused){
        // back on the page during a call by the driver's own way: iDrive's call screens are sent back again
        // (README.md, Back on the page during a call)
        if(g_callUp&&!g_callOverAa){
            g_callStartMs=now_ms();g_callOverAa=true;
            plog("call: CarPlay / Android Auto on screen again: iDrive's call screens are sent back again",0);
        }
        unlink(kLeave);touch(kRequest);   // the phone for us now (gate-on: it waits for this)
        if(readStatus(&e->running)==kTxtServiceDown)launchService();   // service not running: start it now
        e->holdView(e->running?"hold state: focus, full screen, picture shown":
                               "hold state: focus, full screen, no session (status)");
        e->startPolling(50);
        unlink(kTuiKey);   // a key from before this focus does not count
        e->keyWatch.start();
    }
    else {
        if(access(kHidden,F_OK)!=0)g_aaLeftMs=now_ms();   // lost the focus with the picture on screen
        if(redirectJump(e))return true;   // iDrive's jump after a redirected key: BACK at once (see kRedirect)
        e->check(150);             // decide after the HMI has finished its transition (see Checker)
    }
    return true;
}
// after a redirected MEDIA / TEL / NAV key iDrive jumps to its own screen: our page losing the focus within 3 s of
// it is that jump, answered by BACK at once (README.md, Redirected keys)
bool Entry::redirectJump(Entry* e) {
    struct stat st;
    if(g_pdcActive||stat(kRedirect,&st)!=0)return false;
    const long age=(long)time(0)-(long)st.st_mtime;
    if(age<0||age>3){unlink(kRedirect);return false;}
    unlink(kRedirect);
    const int fd=open(RAM3_HMI_KEY,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd>=0){if(write(fd,"02\n",3)!=3){}close(fd);}
    g_ownBackMs=now_ms();
    e->showUntilMs=0;
    e->redirectCheck.go(1000);
    plog("redirect: iDrive jumped to its own screen -> BACK at once",0);
    return true;
}
bool Entry::holdVisibility(void* self,const bmw::Parcel& p) {
    HoldSlot* s=static_cast<HoldSlot*>(self); Entry* e=s->e;
    bool visible=false;p.readBool(visible);
    if(visible)e->visibleMask|=1u<<s->idx; else e->visibleMask&=~(1u<<s->idx);
    return true;
}
}
