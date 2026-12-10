// the start of boot.sh, and the slot's mark removed after 2 minutes
#ifndef HMI_PLUGIN_SERVICE_HPP
#define HMI_PLUGIN_SERVICE_HPP
#include "apps/hmi-plugin/hidden.hpp"
#include <signal.h>
#include <time.h>
namespace hmi_plugin {
AA_HIDDEN void launchService();
AA_HIDDEN void* autostartThread(void*);
extern AA_HIDDEN time_t g_startTime;
extern AA_HIDDEN volatile sig_atomic_t g_stopping;
AA_HIDDEN void* provenThread(void*);
}
#endif
