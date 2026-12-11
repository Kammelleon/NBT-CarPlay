// TargetPoll's part for calls: iDrive's call screens, PHONE / TEL, the BACK and MENU keys sent to iDrive
#include "apps/hmi-plugin/call_screen.hpp"
#include "apps/hmi-plugin/cds.hpp"
#include "apps/hmi-plugin/entry.hpp"
#include "apps/hmi-plugin/ids.hpp"
#include "apps/hmi-plugin/log.hpp"
#include "core/contract/ram3_screen.h"
#include <fcntl.h>
#include <unistd.h>
namespace hmi_plugin {
namespace {
long long g_callEndMs=0,g_callShowMs=-100000,g_callShowAtMs=0,g_lostSinceMs=0;
long long g_phoneBackAtMs=0;
long long g_phoneJumpFromMs=0,g_phoneJumpVerifyAtMs=0;
bool g_phoneJumpDone=false;

void tpCallUp(Entry* e,long long now,bool running) {
    const bool up=access(kCall,F_OK)==0;
    if(up!=g_callUp){
        g_callUp=up;
        plog(up?"call: connection 090 up":"call: connection 090 gone",0);
        if(up){
            g_callStartMs=now;
            g_callOverAa=running&&(access(kHidden,F_OK)!=0||now-g_aaLeftMs<3000);
            if(g_callOverAa)plog("call over Android Auto: iDrive's call screens are sent back until 6 s after it",0);
        }
        else g_callEndMs=now;
    }
    if(running&&!e->holdFocused()){if(!g_lostSinceMs)g_lostSinceMs=now;}
    else g_lostSinceMs=0;
}
void tpPhoneBack(Entry* e,long long now,bool running) {
    char pb[8]={0};
    const int pfd=open(kPhoneBack,O_RDONLY);
    if(pfd>=0){read(pfd,pb,sizeof(pb)-1);close(pfd);}
    if(unlink(kPhoneBack)==0&&running){
        if(pb[0]=='6'){   // PHONE during the iPhone's call: see CallScreen
            g_cs.phoneMs=now;e->showUntilMs=0;
            plog("call screen: PHONE pressed (iDrive jumps to its Telephone menu / Bluetooth page)",0);
        }
        else if(pb[0]=='5'){
            g_phoneJumpFromMs=now;g_phoneCpPressMs=now;g_phoneJumpDone=false;
            plog("TEL / phone button, CarPlay in front: BACK after iDrive's jump",0);
        }
        else if(pb[0]=='3'){
            g_phoneBackAtMs=now+1200;plog("TEL / phone button: CarPlay's Phone app, CarPlay to the front in 1.2 s",0);
        }
        else{g_phoneBackAtMs=now+1200;plog("phone button, call only over CarPlay: back to CarPlay in 1.2 s",0);}
    }
}
void tpPhoneJumpSeen(Entry* e,long long now,long long age) {
    g_phoneJumpDone=true;
    touch(kHidden);
    unlink(kLeave);
    if(now<e->showUntilMs)
        plog("phone button: our page lost the focus, a show request is still active (it takes the focus back), ms",
             (int)age);
    else{
        g_backKeyAtMs=now;   // our page has no focus: no normal view needed
        plog("phone button: our page lost the focus (iDrive's jump), ms after the press -> BACK to CarPlay",(int)age);
    }
    g_phoneJumpVerifyAtMs=now+1500;
}
void tpPhoneJump(Entry* e,long long now,bool running) {
    if(g_phoneJumpFromMs){
        const long long age=now-g_phoneJumpFromMs;
        if(!g_phoneJumpDone&&age<=2000&&running&&!e->holdFocused()&&!g_pdcActive){
            tpPhoneJumpSeen(e,now,age);
        }else if(age>=3500){
            g_phoneJumpFromMs=0;
            if(e->holdFocused())
                plog(g_phoneJumpDone?"phone button: CarPlay back":"phone button: no jump seen, CarPlay stayed",0);
            else plog("phone button: CarPlay not back 3.5 s after the press: given up",0);
        }
    }
}
void tpPhoneLater(Entry* e,long long now,bool running) {
    if(g_phoneBackAtMs&&now>=g_phoneBackAtMs){
        g_phoneBackAtMs=0;
        if(running&&!e->holdFocused()&&!g_pdcActive){
            touch(kHidden);
            unlink(kLeave);
            touch(kShowRequest);   // no MENU first
            plog("phone button: iDrive's page over CarPlay -> show request",0);
        }
        else plog("phone button: our page still focused, nothing to do",0);
    }
    if(g_phoneJumpVerifyAtMs&&now>=g_phoneJumpVerifyAtMs){
        g_phoneJumpVerifyAtMs=0;
        if(e->holdFocused())plog("phone button: CarPlay back after BACK",0);
        else if(running&&!g_pdcActive){   // BACK did not land on CarPlay: the show request
            touch(kShowRequest);
            plog("phone button: CarPlay not back after BACK -> show request",0);
        }
    }
}
void tpBackKey(long long now) {
    if(g_backKeyAtMs&&now>=g_backKeyAtMs){
        g_backKeyAtMs=0;
        int fd=open(RAM3_HMI_KEY,O_WRONLY|O_CREAT|O_TRUNC,0644);
        if(fd>=0){write(fd,"02\n",3);close(fd);}
        g_ownBackMs=now;
        plog("BACK to iDrive (nbt_knob sends it)",0);
    }
    if(g_callShowAtMs&&now>=g_callShowAtMs){
        g_callShowAtMs=0;touch(kShowRequest);plog("call screen: show request after the MENU",0);
    }
}
void tpCallOverAa(long long now,bool running) {
    if(g_callOverAa){
        if(g_driverLeftMs>g_callStartMs){
            g_callOverAa=false;g_callShowAtMs=0;plog("call screen: the driver chose iDrive",0);
        }
        else if(!g_callUp&&now-g_callEndMs>6000){g_callOverAa=false;plog("call screens: over",0);}
        else if(running&&!g_pdcActive&&g_lostSinceMs&&now-g_lostSinceMs>=kCallMenuAfterMs&&now-g_callShowMs>=3000){
            g_callShowMs=now;
            touch(kHidden);   // the call screen is on screen
            unlink(kLeave);
            int fd=open(RAM3_HMI_KEY,O_WRONLY|O_CREAT|O_TRUNC,0644);
            if(fd>=0){write(fd,"01\n",3);close(fd);}
            g_callShowAtMs=now+900;
            plog("call screen over Android Auto -> MENU to iDrive",0);
        }
    }
}
}
// iDrive's call screens (see kCall)
void callPoll(Entry* e,bool running) {
    const long long now=now_ms();
    tpCallUp(e,now,running);
    tpPhoneBack(e,now,running);
    tpPhoneJump(e,now,running);
    tpPhoneLater(e,now,running);
    callScreenStep(e,now,running);
    tpBackKey(now);
    tpCallOverAa(now,running);
}
}
