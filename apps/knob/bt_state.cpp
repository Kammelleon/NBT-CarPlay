// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: Bluetooth audio for the iPhone while CarPlay runs: the shared state

#include "apps/knob/knob.hpp"
#include "apps/knob/bluetooth.hpp"
#define printf stamped

namespace knob {
// Bluetooth audio off for the iPhone while CarPlay runs, and the CarPlay-only call mode:
// see README.md, Bluetooth audio for the iPhone while CarPlay runs
const char* const kBtUser = "/var/opt/hmi/data/rw/NbtAndroidAutoRT/bt-user";
uint8_t g_btUserAddr[6];              // under g_btMx: the driver's choice seen on 54/00 (MOST thread), to be kept
unsigned g_btUserSel = 0;
bool g_btUserNew = false;
long long g_btEnsureAt = 0, g_btEnsureAskMs = 0;   // main thread: btEnsureIfNeeded
const char* const kBtOff = RAM3_BT_OFF;
const char* const kBtRestore = "/var/opt/hmi/data/rw/NbtAndroidAutoRT/bt-audio-restore";
bool g_btAudio = true;
unsigned g_btSelOff = 0x01, g_btSelOn = 0x03;
// the CarPlay-only call mode for this boot: /fs/ram3/nbt-cp-bt-mode "off" (boot.sh, from "Maintain Bluetooth")
bool g_telMode = false;
const char* const kBtMode = RAM3_CP_BT_MODE;
bool telModeOff() {
    char b[8] = "";
    FILE* f = fopen(kBtMode, "r");
    if (!f) return false;
    if (!fgets(b, sizeof(b), f)) b[0] = 0;
    fclose(f);
    return !strncmp(b, "off", 3);
}
pthread_mutex_t g_btMx = PTHREAD_MUTEX_INITIALIZER;
// the Bluetooth unit's MOST address is learned from the traffic, see README.md, Bluetooth audio for the iPhone
volatile unsigned g_btUnit = 0x204C;
volatile bool g_btUnitKnown = false;
unsigned g_btHandle = 0;              // under g_btMx: our pending request (0 = none)
int g_btResult = 0;                   // under g_btMx: 1 done, -1 refused, 0 waiting
bool g_btUnitSeen = false;            // under g_btMx: 204C has sent something since the start
// main thread
bool g_btOff = false;                 // Audio is off for g_btOffAddr (done, or taken as already so)
uint8_t g_btOffAddr[6];
bool g_btOn = false;                  // Audio on is still to be done for g_btOnAddr
// at a start with a leftover restore file Audio on waits for a session, see README.md, "Maintain Bluetooth" unticked
long long g_btOnHoldUntil = 0, g_btHoldAskMs = 0;
uint8_t g_btOnAddr[6];
uint8_t g_btReqAddr[6];
unsigned g_btReqSel = 0;
bool g_btReqOff = false;              // the request turns Audio off (not on)
unsigned g_btOffSel = 0, g_btOnSel = 0;   // the phone's own selection, to go back to (0 = not known: g_btSelOn)
std::vector<uint8_t> g_btList;        // under g_btMx: 204C's last device list (C10)
int g_btFails = 0;
long long g_btSentMs = 0, g_btNextMs = 0;
// BTDConnectAs (C11) / BTDDisconnectAs (C12): one request at a time, three tries 3 s apart
unsigned g_btCdHandle = 0;            // under g_btMx: our pending request (0 = none)
int g_btCdResult = 0;                 // under g_btMx: 1 done, -1 refused, 0 waiting
bool g_btCdWant = false;              // main thread: a request still to be done
unsigned g_btCdFkt = 0, g_btCdMask = 0;
uint8_t g_btCdAddr[6];
int g_btCdTries = 0;
long long g_btCdSentMs = 0, g_btCdNextMs = 0;
// the disconnect goes out with the selection 00 and is tried every 5 s until 204C answers, 3 minutes at most
bool g_btDiscDone = false;
// the car's own Bluetooth address, for nbt_carplay's bluetoothIDs: see README.md, "Maintain Bluetooth" unticked
const char* const kBtOwn = RAM3_BT_OWN_ADDR;
// the same, kept in the package; nbt_carplay reads the RAM file, else this one; rewritten only when it differs
const char* const kBtOwnKept = "/var/opt/hmi/data/rw/NbtAndroidAutoRT/bt-own-addr";
bool g_btOwnSeen = false;             // under g_btMx
int g_btOwnAsks = 0;
long long g_btOwnNextMs = 0;
unsigned btNextHandle() {
    static unsigned handle = 0x0100;
    handle = (handle + 1) & 0xFFFF;
    if (handle < 0x0100) handle = 0x0100;                         // keep clear of the HMI's small handles
    return handle;
}
}  // namespace knob
