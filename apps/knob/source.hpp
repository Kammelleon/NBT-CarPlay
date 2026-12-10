// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the audio source: the connection table, switch requests, restore and playback

#pragma once
#include "apps/knob/knob.hpp"

namespace knob {
extern unsigned g_auxSource;
extern int g_lastSource;
extern bool g_auxPause;
extern bool g_auxResume;
extern bool g_wePaused;
extern long long g_auxLeftMs;
extern pthread_mutex_t g_auxMx;
bool sourceNotification(nbt::most::Client& most, bool set);
extern long long g_ourSourceRequestMs;
extern long long g_callBackMs;
extern int g_sourceBeforeOurSwitch;
extern bool g_auxOpensAa;
unsigned connectionCmd(nbt::most::Client& most, unsigned fkt, unsigned conn);
extern const char* const kOutWant;
void clearOutWant();
bool requestSource(nbt::most::Client& most, unsigned source);
void auxPendingIfNeeded(nbt::most::Client& most);
bool requestSourceNow(nbt::most::Client& most, unsigned source);
void onSource(const nbt::most::View& m, void*);
extern bool g_playAux;
extern int g_prevMedia;
extern long long g_mediaNextCheck;
void playSwitchIfNeeded(nbt::most::Client& most);
void restoreSourceIfNeeded(nbt::most::Client& most);
extern const char* const kListen;
extern const char* const kAuxSourceFile;
void listenIfNeeded(nbt::most::Client& most);
void resumeBackIfNeeded(nbt::most::Client& most);
}  // namespace knob
