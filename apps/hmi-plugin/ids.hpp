// iDrive ids of the plugin's states, models and texts, and the RAM files it shares
#ifndef HMI_PLUGIN_IDS_HPP
#define HMI_PLUGIN_IDS_HPP
#include "core/contract/ram3_package.h"
#include "core/contract/ram3_screen.h"
namespace hmi_plugin {
const char* const kRequest=RAM3_REQUEST;
const char* const kHidden=RAM3_HIDDEN;
const char* const kHmiDown=RAM3_HMI_DOWN;
const char* const kState=RAM3_STATE;
const char* const kLeave=RAM3_LEAVE;
// nbt_knob writes kLeave on the driver's BACK; a page left within 2 s of it is brought back (see README.md, BACK)
// property 13 of the TerminalUI hold state is its full screen switch; kTuiAction counts controller events (README.md)
const unsigned kTuiFullscreenProperty=13, kTuiAction=726;
// hold() sends actionEvent 785 to open the page (see README.md, Opening the page)
const unsigned kEvOpenApp=785, kOpenAppAction=728;
// MENU and a long BACK: nbt_knob writes kTuiKey, KeyWatch leaves full screen and answers kRekey (README.md, TerminalUI)
const char* const kTuiKey=RAM3_TUIKEY;
const char* const kRekey=RAM3_REKEY;
const unsigned kHoldState=13, kFocus=1, kVisible=11;
// status line of the hold state, models 761 to 763: texts with leading spaces (README.md, Status line)
const unsigned kHoldStatusModel=761, kHoldPadFirst=70;
// session stage on labels 1084 and 1085 (README.md, Session stage); kStepWidth is the longest line in characters
const unsigned kStatusLabel=41, kStepLabel=1084, kStepModel1=1086, kStepModel2=1087, kStepWidth=30, kHoldPad=30;
const char* const kStepFile=RAM3_STEP;
// About: each slot's version (raDataModels), the button for the slot not in use (greyed out when that slot is
// empty), page 53's question and its No
const unsigned kAboutState=52, kSlotAskState=53;
const unsigned kAboutSlotModel[2]={1041,1043}, kAboutButton=1044, kAboutButtonModel=1046, kSlotAskModel=1051;
const unsigned kSlotNo=1055;
// logging page (README.md, Logging page)
const unsigned kLogState=56, kLogLine[4]={1094,1095,1096,1097}, kLogModel[4]={1098,1099,1100,1101};
const char* const kLogActive=RAM3_LOGGING;
const long long kLogLimit=20LL*1024*1024;   // native_service's LOG_LIMIT
enum { kTxtUseSlotA=150, kTxtUseSlotB=151, kTxtAskSlotA=152, kTxtAskSlotB=153 };   // make_aa_entry_resources.py
// text ids in NbtAndroidAuto_ALL_Texts.zip (make_aa_entry_resources.py)
enum { kTxtConnectUsb=2, kTxtNoPhone=3, kTxtStarting=4, kTxtRunning=5, kTxtReplug=6, kTxtUnsupported=7,
       kTxtServiceDown=8, kTxtSeveral=9, kTxt169=11, kTxtWide=12, kTxt169On=16, kTxtWideOn=17,
       kTxtReboot=46,
       kTxtTitleAny=1, kTxtTitleCarPlay=57, kTxtTitleAndroid=58,
       kTxtListenAny=59, kTxtListenCarPlay=60, kTxtListenAndroid=61 };
// titles (759) and the Listen checkbox (757) follow the phone; the entry button (3) must not (README.md, Page titles)
const unsigned kTitleModel=759, kListenTextModel=757;
const unsigned kRedirectRowModel=993, kTxtRedirectFirst=113;   // redirect row: 113 + mask (make_aa_entry_resources)
// show request: /fs/ram3/nbt-aa-show, polled (README.md, Show request)
const char* const kShowRequest=RAM3_SHOW;
const char* const kRedirect=RAM3_REDIRECT;   // nbt_knob: a redirected key, "<key> front|hidden" (redirectJump)
}
#endif
