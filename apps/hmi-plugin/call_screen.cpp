// iDrive's call screens over CarPlay (callScreenStep) and the state kept for them and the PHONE / TEL jumps
#include "apps/hmi-plugin/call_screen.hpp"
#include "apps/hmi-plugin/cds.hpp"
#include "apps/hmi-plugin/entry.hpp"
#include "apps/hmi-plugin/log.hpp"
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
namespace hmi_plugin {
long long g_phoneBackAtMs=0;
long long g_phoneJumpFromMs=0,g_phoneJumpVerifyAtMs=0;
bool g_phoneJumpDone=false;
long long g_phoneCpPressMs=-100000;
CallScreen g_cs={false,false,false,false,0,0,0,0,0,0,0};
long long g_backKeyAtMs=0,g_ownBackMs=-100000;
namespace {
bool telModeOff() {   // /fs/ram3/nbt-cp-bt-mode "off" (boot.sh): the CarPlay-only call mode this boot
    char b[8]={0};
    const int fd=open(RAM3_CP_BT_MODE,O_RDONLY);
    if(fd<0)return false;
    const int n=read(fd,b,sizeof(b)-1);
    close(fd);
    return n>=3&&!strncmp(b,"off",3);
}
}
long long g_callStartMs=0,g_callEndMs=0,g_callShowMs=-100000,g_driverLeftMs=-100000,g_callShowAtMs=0,g_lostSinceMs=0;
bool g_callUp=false,g_callOverAa=false;
namespace {
// see CallScreen
void csBack(Entry* e,long long now,const char* why) {
    if(e->holdFocused()){
        static bmw::Parcel* off=new bmw::Parcel(false);
        e->app->setProperty(kHoldState,kTuiFullscreenProperty,*off);   // full screen keeps BACK from iDrive
        g_backKeyAtMs=now+300;
    } else g_backKeyAtMs=now;
    e->showUntilMs=0;
    g_cs.actMs=now;
    plog(why,0);
}
// a PHONE jump during the call (or after it, the driver's own screen) 1.2 s old: its page taken off
void csPhoneJumpOff(Entry* e,long long now,bool running,bool focused) {
    if(g_cs.phoneMs&&now-g_cs.phoneMs>=1200){
        g_cs.phoneMs=0;
        if(running&&!focused&&!g_pdcActive)csBack(e,now,"call screen: PHONE jump taken off (BACK)");
    }
}
// a call came up; false: not in the CarPlay-only call mode (or no session), nothing to do
bool csStart(long long now,bool running,bool focused) {
    if(!running||!telModeOff())return false;
    g_cs=CallScreen();
    const bool cpPress=!focused&&now-g_phoneCpPressMs<3000;   // PHONE jump over CarPlay, see g_phoneCpPressMs
    g_cs.on=true;g_cs.originCp=focused||cpPress;g_cs.cpShown=g_cs.originCp;g_cs.startMs=now;
    if(cpPress)plog("call screen: iDrive has the screen, but PHONE was pressed over CarPlay just before",0);
    unlink(kLeave);   // an iDrive key from before the call is not a choice made during it
    plog(focused?"call screen: call started in CarPlay (CarPlay stays after it)":
                 "call screen: call started in iDrive (back to that screen after it)",0);
    return true;
}
void csDuringCall(Entry* e,long long now,bool running,bool focused,bool phoneRecent) {
    g_cs.noCallMs=0;
    if(g_cs.driver||!g_cs.cpShown){   // CarPlay not the call's screen: only a PHONE jump taken off again
        csPhoneJumpOff(e,now,running,focused);
        return;
    }
    if(running&&!focused&&!g_pdcActive){
        if(!g_cs.lostMs)g_cs.lostMs=now;
        if(now-g_cs.lostMs>=300&&now-g_cs.actMs>=1500){
            if(phoneRecent){g_cs.phoneMs=0;csBack(e,now,"call screen: PHONE jump over CarPlay: BACK to CarPlay");}
            else{
                g_cs.actMs=now;touch(kShowRequest);
                plog("call screen: iDrive took the screen during the call: CarPlay back",0);
            }
        }
    } else g_cs.lostMs=0;
}
// started in iDrive: back to that screen
void csBackToIdrive(Entry* e,long long now,bool running,bool focused,long long age) {
    if(g_cs.endStep==0&&age>=1200){
        g_cs.endStep=1;
        if(g_cs.phoneMs&&g_cs.phoneMs>g_cs.startMs&&now-g_cs.phoneMs<5000&&running&&!focused&&!g_pdcActive){
            g_cs.phoneMs=0;
            csBack(e,now,"call screen: hung up with PHONE: its jump page taken off (BACK)");
            return;
        }
    }
    if(g_cs.endStep==1&&now-g_cs.actMs>=1200){
        g_cs.endStep=2;
        if(running&&focused&&!g_pdcActive)
            csBack(e,now,"call screen: CarPlay still in front: BACK to the screen in iDrive");
        else plog("call screen: iDrive is back on its screen",0);
    }
    if(g_cs.endStep==2&&now-g_cs.actMs>=1500)g_cs.on=false;
}
// the call is over
void csCallOver(Entry* e,long long now,bool running,bool focused,bool phoneRecent) {
    if(!g_cs.noCallMs){g_cs.noCallMs=now;return;}
    if(now-g_cs.noCallMs<1000)return;
    if(!g_cs.endMs){
        g_cs.endMs=now;g_cs.endStep=0;g_cs.lostMs=0;
        plog(g_cs.driver?"call screen: call over, the driver's screen left as it is":
             g_cs.originCp?"call screen: call over, CarPlay stays":
             "call screen: call over, back to the screen in iDrive",0);
    }
    const long long age=now-g_cs.endMs;
    if(g_cs.driver){
        csPhoneJumpOff(e,now,running,focused);
        if(age>=3000)g_cs.on=false;
        return;
    }
    if(g_cs.originCp){   // CarPlay stays: iDrive's return when our 090 ended (or a PHONE jump) undone
        if(running&&!focused&&!g_pdcActive&&now-g_cs.actMs>=1500){
            if(phoneRecent){g_cs.phoneMs=0;csBack(e,now,"call screen: PHONE jump at the hang-up: BACK to CarPlay");}
            else{
                g_cs.actMs=now;touch(kShowRequest);
                plog("call screen: iDrive took the screen at the call's end: CarPlay back",0);
            }
        }
        if(age>=4000){g_cs.on=false;plog(focused?"call screen: done, CarPlay in front":"call screen: done",0);}
        return;
    }
    csBackToIdrive(e,now,running,focused,age);
}
}
void callScreenStep(Entry* e,long long now,bool running) {
    const bool call=access(kPhoneCallFlag,F_OK)==0;
    const bool focused=e->holdFocused();
    if(call&&!g_cs.on&&!csStart(now,running,focused))return;
    if(!g_cs.on)return;
    if(!g_cs.driver&&(g_driverLeftMs>g_cs.startMs||(!focused&&access(kLeave,F_OK)==0))){
        g_cs.driver=true;
        plog("call screen: the driver chose another screen: left as it is (PHONE jumps still taken off)",0);
    }
    if(focused&&!g_cs.driver)g_cs.cpShown=true;
    if(g_backKeyAtMs)return;   // a BACK of ours on its way: judge after it
    const bool phoneRecent=g_cs.phoneMs&&now-g_cs.phoneMs<2500;
    if(call){
        csDuringCall(e,now,running,focused,phoneRecent);
        return;
    }
    csCallOver(e,now,running,focused,phoneRecent);
}
}
