// iDrive's call screens and the PHONE / TEL jumps over CarPlay / Android Auto
#ifndef HMI_PLUGIN_CALL_SCREEN_HPP
#define HMI_PLUGIN_CALL_SCREEN_HPP
#include "apps/hmi-plugin/hidden.hpp"
#include "apps/hmi-plugin/ids.hpp"
#include "core/contract/ram3_phone.h"
namespace hmi_plugin {
// iDrive's call screens over Android Auto (README.md, Call screens)
const char* const kCall=RAM3_CALL;
// how long our page is off screen before the MENU (README.md, Call screens)
const long long kCallMenuAfterMs=2500;
// the phone button during a call only over CarPlay: iDrive opens its Bluetooth connections page; after 1.2 s without
// the focus MENU and the show request follow (README.md, PHONE and TEL)
const char* const kPhoneBack=RAM3_PHONE_BACK;
extern AA_HIDDEN long long g_phoneBackAtMs;
// TEL and PHONE jumps of iDrive in the CarPlay-only call mode (README.md, PHONE and TEL)
extern AA_HIDDEN long long g_phoneJumpFromMs,g_phoneJumpVerifyAtMs;
extern AA_HIDDEN bool g_phoneJumpDone;
// last PHONE / TEL press with CarPlay in front ("5"): a call starting within 3 s of it started in CarPlay
extern AA_HIDDEN long long g_phoneCpPressMs;
// one state per iPhone call in the CarPlay-only call mode (README.md, Call screen state)
const char* const kPhoneCallFlag=RAM3_PHONECALL;
struct AA_HIDDEN CallScreen {
    bool on, originCp, driver, cpShown;
    long long startMs, endMs, phoneMs, lostMs, actMs, noCallMs;
    int endStep;
};
extern AA_HIDDEN CallScreen g_cs;
extern AA_HIDDEN long long g_backKeyAtMs,g_ownBackMs;
AA_HIDDEN bool telModeOff();
extern AA_HIDDEN long long g_callStartMs,g_callEndMs,g_callShowMs,g_driverLeftMs,g_callShowAtMs,g_lostSinceMs;
extern AA_HIDDEN bool g_callUp,g_callOverAa;
class Entry;
AA_HIDDEN void csBack(Entry* e,long long now,const char* why);
AA_HIDDEN void callScreenStep(Entry* e,long long now,bool running);
AA_HIDDEN void callPoll(Entry* e,bool running);
}
#endif
