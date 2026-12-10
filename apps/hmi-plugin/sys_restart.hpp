// Reboot and the slot question: pages 33, 34 and 53
#ifndef HMI_PLUGIN_SYS_RESTART_HPP
#define HMI_PLUGIN_SYS_RESTART_HPP
#include "apps/hmi-plugin/hidden.hpp"
#include "apps/hmi-plugin/plugin_app_abi.hpp"
namespace hmi_plugin {
// "Restart system": page 33 asks, page 34 runs nbt_reset (README.md, Restart system)
const unsigned kSysAskState=33, kSysGoState=34, kSysModel=85;
enum { kTxtSysRestarting=24, kTxtSysTooEarly=25, kTxtSysRunning=26, kTxtSysOpenAgain=27, kTxtSysNoGateway=28,
       kTxtSysRefused=29, kTxtSysNoAnswer=30 };
// HMI thread: waits for nbt_reset's exit code and shows the result on page 34
class AA_HIDDEN SysPoll : public bmw::Runnable {
public:
    long started; bool active;
    SysPoll():started(0),active(false) {}
    void start();
    void run();
};
extern AA_HIDDEN SysPoll g_sysPoll;
extern AA_HIDDEN bmw::PluginApp* g_sysApp;
extern AA_HIDDEN char g_aboutSlot;
extern AA_HIDDEN char g_pendingSlot;
extern AA_HIDDEN int g_sysHandlerObject;
AA_HIDDEN bool sysAskFocus(void*,const bmw::Parcel& p);
AA_HIDDEN bool slotAskFocus(void*,const bmw::Parcel& p);
AA_HIDDEN bool sysGoFocus(void*,const bmw::Parcel& p);
}
#endif
