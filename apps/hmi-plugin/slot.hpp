// the slot the plugin runs from (slot-a / slot-b) and the package folder
#ifndef HMI_PLUGIN_SLOT_HPP
#define HMI_PLUGIN_SLOT_HPP
#include "apps/hmi-plugin/hidden.hpp"
#include <stddef.h>
#include "core/contract/ram3_package.h"
#include "core/contract/slot_record.h"
namespace hmi_plugin {
const char* const kPkgDir="/var/opt/hmi/data/rw/NbtAndroidAutoRT/";
// the loader writes the running slot here ("running=a"); programs are in its folder, settings stay in kPkgDir
const char* const kSlotInfo=RAM3_SLOT_INFO;
const char* const kSlotMain="libNbtAndroidAutoMain.so";
extern AA_HIDDEN char g_slot;
AA_HIDDEN void slotFind();
AA_HIDDEN bool slotAttemptFind();
AA_HIDDEN bool slotProvenBefore(const char* attempt);
AA_HIDDEN void slotProve();
AA_HIDDEN bool slotLegacyMark(const char* path);
AA_HIDDEN void slotAccessory(int accessory);
AA_HIDDEN void slotKeyPosition(const char* text);
AA_HIDDEN void slotPath(const char* name,char* out,size_t size);
AA_HIDDEN bool slotHas(char slot,const char* name);
AA_HIDDEN bool slotBlocked(char slot);
AA_HIDDEN char slotSelected();
AA_HIDDEN void slotChoose(char slot);
AA_HIDDEN void slotVersion(char slot,char* out,size_t size);
}
#endif
