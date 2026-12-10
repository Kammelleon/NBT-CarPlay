// native_service's state file read as the hold page's status text
#include "apps/hmi-plugin/status.hpp"
#include "apps/hmi-plugin/ids.hpp"
#include <fcntl.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
namespace hmi_plugin {
namespace {
const unsigned kHoldPadOf[]={2,3,4,5,6,7,8,9,46};
}
unsigned holdText(unsigned text) {
    for(unsigned i=0;i<sizeof(kHoldPadOf)/sizeof(kHoldPadOf[0]);++i)if(kHoldPadOf[i]==text)return kHoldPadFirst+i;
    return text;
}
// the status text for native_service's state file
static unsigned statusText(const char* buf, bool* running) {
    const bool phone=strstr(buf,"phone=1")!=0;
    if(strstr(buf,"state=running")){*running=true;return kTxtRunning;}
    if(strstr(buf,"state=connecting")||strstr(buf,"state=starting_decoder")||strstr(buf,"state=draining"))
        return kTxtStarting;
    if(strstr(buf,"state=replug_required")) return kTxtReplug;
    if(strstr(buf,"state=unsupported_device")) return kTxtUnsupported;
    if(strstr(buf,"state=several_devices")) return kTxtSeveral;
    if(strstr(buf,"state=waiting_for_hmi")) return phone?kTxtStarting:kTxtNoPhone;   // request written a moment ago
    if(strstr(buf,"state=waiting_for_phone")) return kTxtNoPhone;
    return kTxtConnectUsb;
}
// reads native_service's public status; returns the text to show, *running = Android Auto session active
int g_phoneKind=0;   // native_service's kind=: 0 unknown, 1 Android, 2 CarPlay
unsigned readStatus(bool* running) {
    *running=false;
    g_phoneKind=0;
    struct stat st;
    if(stat(kState,&st)!=0||time(0)-st.st_mtime>8) return kTxtServiceDown;   // rewritten every 2 s while alive
    char buf[160]; int fd=open(kState,O_RDONLY); if(fd<0) return kTxtServiceDown;
    ssize_t n=read(fd,buf,sizeof(buf)-1); close(fd); if(n<=0) return kTxtServiceDown; buf[n]=0;
    const unsigned text=statusText(buf,running);
    g_phoneKind=strstr(buf,"kind=carplay")?2:strstr(buf,"kind=android")?1:0;
    // a setting change restarts nbt_decoder: its picture comes back only after a reboot
    return strstr(buf,"reboot=1")?kTxtReboot:text;
}
}
