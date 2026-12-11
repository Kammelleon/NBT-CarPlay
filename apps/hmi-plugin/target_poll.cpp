// TargetPoll: titles by the phone, the parking assistant's return, call screens, PHONE / TEL, show requests
#include "apps/hmi-plugin/entry.hpp"
#include "apps/hmi-plugin/call_screen.hpp"
#include "apps/hmi-plugin/cds.hpp"
#include "apps/hmi-plugin/ids.hpp"
#include "apps/hmi-plugin/log.hpp"
#include "apps/hmi-plugin/oe.hpp"
#include "apps/hmi-plugin/status.hpp"
#include "core/contract/ram3_screen.h"
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
namespace hmi_plugin {
namespace {
long long g_lastWantMs=0,g_powerShowMs=0;
// the entry is read again after the framework call, before the title is cached
void tpTitle(TargetPoll& poll) {
    const unsigned title=g_phoneKind==2?kTxtTitleCarPlay:g_phoneKind==1?kTxtTitleAndroid:kTxtTitleAny;
    if(title!=poll.e->shownTitle){
        bmw::TextID tt(title);poll.app->updateModel(kTitleModel,tt);poll.e->shownTitle=title;
    }
}
// after the parking assistant (see g_pdcFromAa): iDrive comes back into our app by itself, on the hold state
void tpParkingReturn(Entry* e,bool running) {
    const long long now=now_ms();
    if(g_pdcBack){
        g_pdcBack=false;
        // diagnostic, log only: nothing below asks whether the parking assistant is on again by now (an off and an
        // on within one poll). The return goes on as before.
        if(g_pdcActive)plog("parking assistant on again before its return was handled",0);
        // already back on the hold page (its focus came before the parking assistant's off): the picture again;
        // with the focus after it, holdFocus shows the picture
        if(running&&e->holdFocused()){
            if(unlink(kHidden)==0)plog("parking assistant off: iDrive is back on our page by itself, picture shown",0);
        }
        else if(running){
            g_pdcReturnUntil=now+6000;
            plog("parking assistant off: waiting for iDrive to bring our page back",0);
        }
    }
    if(g_pdcReturnUntil&&(e->holdFocused()||now>g_pdcReturnUntil)){
        plog(e->holdFocused()?"parking assistant off: iDrive brought our page back":
             "parking assistant off: iDrive did not bring our page back within 6 s",0);
        g_pdcReturnUntil=0;
    }
}
// the display / key state changed (see g_powerChangeMs): iDrive's pages over the picture the driver had
void tpPowerChange(Entry* e,bool running) {
    const long long now=now_ms();
    if(running&&e->holdFocused())g_lastWantMs=now;
    if(g_powerChangeMs){
        if(now-g_powerChangeMs>12000){
            g_powerChangeMs=0;
            plog(g_powerShows?"display / key state: window over, the picture brought back this many times":
                 "display / key state: window over, nothing to do",g_powerShows);
        }else if(running&&!e->holdFocused()&&!g_pdcActive&&!g_cs.on&&g_lastWantMs>0&&g_lastWantMs>g_driverLeftMs&&
                 access(kLeave,F_OK)!=0&&g_powerShows<3&&now-g_powerShowMs>=2000&&access(kShowRequest,F_OK)!=0){
            ++g_powerShows;g_powerShowMs=now;
            touch(kShowRequest);
            plog("display / key state: iDrive's page over the picture the driver had -> show request",
                 (int)(now-g_powerChangeMs));
        }
    }
}
void tpShowRequest(Entry* e,bool running) {
    char showWhy[8]={0};
    if(access(kShowRequest,F_OK)==0&&!showTooEarly()){
        const int sfd=open(kShowRequest,O_RDONLY);
        if(sfd>=0){if(read(sfd,showWhy,sizeof(showWhy)-1)<0)showWhy[0]=0;close(sfd);}
    }
    if(access(kShowRequest,F_OK)==0&&!showTooEarly()&&unlink(kShowRequest)==0){
        if(!strncmp(showWhy,"call",4))plog("call screen: the ring brings CarPlay to the front",0);
        // NAV: iDrive opens its navigation about 1.3 s after the key and takes the screen again, so for 4 s the Checker
        // takes the focus back once more; not during an iPhone call (README.md, NAV after a show request)
        if(running)
            e->showUntilMs=g_cs.on||!strncmp(showWhy,"redirect",8)?0:now_ms()+4000;   // redirect: see redirectJump
        unlink(kLeave);                    // an iDrive key from before this request (written also while hidden)
        const bool backAsk=!strncmp(showWhy,"back",4);   // the driver's own way in
        if(!running&&!backAsk)plog("show request ignored: Android Auto not running",0);
        else if(e->holdFocused()){
            if(!g_pdcActive&&unlink(kHidden)==0)plog("show request: page still focused, picture shown again",0);
            else plog("show request: already on screen",0);
        }
        else{
            e->showAnyway=!running;
            e->showHold(running?"show request":"show request from the driver (long BACK), no session: the status page");
        }
    }
}
void tpShowRetry(Entry* e,bool running) {
    if(e->showRetryAtMs&&now_ms()>=e->showRetryAtMs){
        e->showRetryAtMs=0;
        const bool anyway=e->showAnyway;
        e->showAnyway=false;
        // the driver left Android Auto with an iDrive key in between (RADIO right after NAV was pulled back): no retry
        if(access(kLeave,F_OK)==0){e->showUntilMs=0;plog("show request retry dropped: Android Auto left",0);}
        else if((running||anyway)&&!e->holdFocused())
            e->showHold("show request not taken -> action event once more",false);
    }
}
}
void TargetPoll::run() {
    if(!app||!e||e->stopping){active=false;return;}
    oeDeferredTick();   // deferred OE hold-state registration & text-id row label once integration finishes
    oeProcessLeaveBack(e);
    bool running=false;
    readStatus(&running);
    oeSyncRowLabel(g_phoneKind);
    tpTitle(*this);
    tpParkingReturn(e,running);
    callPoll(e,running);
    tpPowerChange(e,running);
    tpShowRequest(e,running);
    tpShowRetry(e,running);
    app->post(this,250);   // 250 ms: show requests (NAV key, parking assistant) take effect quickly
}
}
