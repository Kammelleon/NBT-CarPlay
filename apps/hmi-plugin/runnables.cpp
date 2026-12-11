// the hold state's timers (KeyWatch, Checker, RedirectCheck, Verifier, BackTo) and the boot delay
#include "apps/hmi-plugin/entry.hpp"
#include "apps/hmi-plugin/call_screen.hpp"
#include "apps/hmi-plugin/ids.hpp"
#include "apps/hmi-plugin/log.hpp"
#include "apps/hmi-plugin/oe.hpp"
#include "apps/hmi-plugin/status.hpp"
#include "core/contract/ram3_package.h"
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
namespace hmi_plugin {
// in decoder mode a show request waits until decoder.showdelay (default 40) s of uptime (README.md, Decoder mode)
bool showTooEarly() {
    if(access(RAM3_DECODER_MODE,F_OK)!=0)return false;
    static long minUp=-1;
    if(minUp<0){
        minUp=40;
        if(FILE* d=fopen("/var/opt/hmi/data/rw/NbtAndroidAutoRT/decoder.showdelay","r")){
            long v;
            if(fscanf(d,"%ld",&v)==1&&v>=0&&v<=300)minUp=v;
            fclose(d);
        }
    }
    if(now_s()>=minUp)return false;
    static bool told=false;
    if(!told){told=true;plog("show request held until this many s of uptime (decoder mode)",(int)minUp);}
    return true;
}
void KeyWatch::start() { if(!pending&&e&&e->app&&!e->stopping){pending=true;e->app->post(this,100);} }
void KeyWatch::run() {
    pending=false;
    if(!e||e->stopping||!e->app||!e->holdFocused())return;
    oeProcessLeaveBack(e);
    if(unlink(kTuiKey)==0){
        static bmw::Parcel* off=new bmw::Parcel(false);
        e->app->setProperty(kHoldState,kTuiFullscreenProperty,*off);
        touch(kRekey);
        plog("TerminalUI: MENU or a long BACK, normal view, nbt_knob sends the key again",0);
    }
    start();
}
void Checker::run() {
    pending=false;
    if(!e||e->stopping||!e->app||e->holdFocused())return;    // BACK only climbed one hold level: nothing to do
    readStatus(&e->running);
    if(unlink(kLeave)==0){plog("check: leave key");g_driverLeftMs=now_ms();touch(kHidden);e->showUntilMs=0;
                          e->showRetryAtMs=0;return;}
    if(e->running&&now_ms()<e->showUntilMs){
        const long long wait=1000-(now_ms()-e->lastHoldMs);       // hold() sends at most one event per second
        if(wait>0){e->check((unsigned)wait+50);
                   plog("check: focus taken after a show request, hold in ms",(int)wait);return;}
        e->showUntilMs=0;
        e->showHold("check: focus taken after a show request (NAV: iDrive navigation) -> hold");
        return;
    }
    plog("check: page left");
    touch(kHidden);                                        // the page was left: hide the picture
}
void RedirectCheck::go(unsigned delay) { if(!pending&&e&&e->app&&!e->stopping){pending=true;e->app->post(this,delay);} }
void RedirectCheck::run() {
    pending=false;
    if(!e||e->stopping||!e->app)return;
    if(e->holdFocused()){plog("redirect: our page back after BACK",0);return;}
    if(access(kLeave,F_OK)==0){plog("redirect: the driver chose iDrive meanwhile",0);return;}
    e->showHold("redirect: our page not back 1 s after BACK -> action event",false);
}
void Verifier::run() {
    pending=false;
    if(!e||e->stopping||!e->app||e->holdFocused())return;
    plog("verify: no hold state focused -> hide");
    touch(kHidden);
}
void BackTo::run() {
    if(!app)return;
    if(checking){
        checking=false;
        plog(name,e&&(e->menuMask&bit)?1:0);
        return;
    }
    int fd=open(RAM3_HMI_KEY,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd>=0){if(write(fd,"02\n",3)!=3){}close(fd);}
    checking=true;
    app->post(this,1200);
}
}
