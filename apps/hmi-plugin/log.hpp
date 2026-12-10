// the plugin's clocks, its small diagnostic log and empty flag files
#ifndef HMI_PLUGIN_LOG_HPP
#define HMI_PLUGIN_LOG_HPP
#include "apps/hmi-plugin/hidden.hpp"
namespace hmi_plugin {
AA_HIDDEN void touch(const char* path);
AA_HIDDEN long mono_s();
AA_HIDDEN long now_s();
AA_HIDDEN long long now_ms();
AA_HIDDEN void plog(const char* what,int a=0);
}
#endif
