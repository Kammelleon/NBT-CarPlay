// native_service's state file read as the hold page's status text
#ifndef HMI_PLUGIN_STATUS_HPP
#define HMI_PLUGIN_STATUS_HPP
#include "apps/hmi-plugin/hidden.hpp"
namespace hmi_plugin {
AA_HIDDEN unsigned holdText(unsigned text);
extern AA_HIDDEN int g_phoneKind;
AA_HIDDEN unsigned readStatus(bool* running);
}
#endif
