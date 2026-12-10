// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the instrument cluster's lists

#pragma once
#include "apps/knob/knob.hpp"

namespace knob {
namespace kl {
enum Ev { kTurn, kPush, kLong, kPhone, kSkip };
enum Kind { kNone, kRecents, kFavs, kRing, kDial, kCall, kEnded, kMedia, kMenu };
enum { kTimeoutMs = 5000, kMediaMs = 10000, kEndedMs = 3000, kMaxRows = 30, kHmiAfterMs = 40, kAgainMs = 250,
       kLateMs = 3400, kSubscribeMs = 10000 };
struct Event { int ev, arg; };
struct List {
    Kind kind;
    std::vector<kombi::Row> rows;
    std::vector<std::string> act;   // per row: what its push does ("" = not selectable)
    kombi::Info info;
    unsigned focus, active;         // 1-based, 0 none
    uint8_t id;
    long long until;                // it closes then (0: stays)
    long long sentMs;
    long long againAt, lateAt;      // the phone list: sent again then (after the HMI's own list, see step)
};
struct Call { int st, dir; std::string number, name; };
extern const char* const kFavFirst;
extern const char* const kKindName[];
extern pthread_mutex_t g_mx;
extern Event g_q[32];
extern int g_qn;
extern long long g_hmiMs;
extern uint16_t g_hmiDev;
extern bool g_hmiHeard;
void event(int ev, int arg);
void onKombi(const nbt::most::View& m, void*);
extern List g_cur;
extern int g_signal;
extern long long g_subscribeAt;
extern Call g_call;
extern long long g_callPollMs;
extern long long g_titlePollMs;
extern std::string g_title;
bool readText(const char* path, std::string& out);
std::vector<std::string> split(const std::string& s, char c);
void touchFile(const char* path, const char* text);
std::string rt(const char* name);
void send(nbt::most::Client& most, uint16_t fkt, const std::vector<uint8_t>& d, uint32_t tx);
uint8_t newId();
void show(nbt::most::Client& most, const char* why);
void position(nbt::most::Client& most);
void close(nbt::most::Client& most, const char* why);
void begin(Kind k, const kombi::Info& info, int timeoutMs);
void add(const kombi::Row& r, const std::string& act);
void extend();
void phoneList(bool favs);
void ringList();
void dialList();
void callList();
void endedList();
void command(const std::string& c);
std::string shownTitle();
bool trackList();
void mediaList(unsigned focus);
void mediaKey(unsigned key, const char* what);
int overlayMode();
void overlaySet(int mode);
void menuList(unsigned focus);
void act(nbt::most::Client& most, const std::string& a);
void onTurn(nbt::most::Client& most, int dir);
void onPush(nbt::most::Client& most);
void onSkip(int dir);
void onLong(nbt::most::Client& most);
void onPhone(nbt::most::Client& most);
void step(nbt::most::Client& most);
void finish(nbt::most::Client& most);
}  // namespace kl
}  // namespace knob
