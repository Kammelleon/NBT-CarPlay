// the state kept for iDrive's call screens and the PHONE / TEL jumps
#include "apps/hmi-plugin/call_screen.hpp"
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
bool telModeOff() {   // /fs/ram3/nbt-cp-bt-mode "off" (boot.sh): the CarPlay-only call mode this boot
    char b[8]={0};
    const int fd=open(RAM3_CP_BT_MODE,O_RDONLY);
    if(fd<0)return false;
    const int n=read(fd,b,sizeof(b)-1);
    close(fd);
    return n>=3&&!strncmp(b,"off",3);
}
long long g_callStartMs=0,g_callEndMs=0,g_callShowMs=-100000,g_driverLeftMs=-100000,g_callShowAtMs=0,g_lostSinceMs=0;
bool g_callUp=false,g_callOverAa=false;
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
}
