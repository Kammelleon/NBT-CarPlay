// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: Android Auto prompts and the Google Assistant over another source (connection b8)

#include "apps/knob/knob.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/prompt.hpp"
#include "apps/knob/session.hpp"
#include "apps/knob/source.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
// Android Auto prompts while another source plays, see README.md, Prompts and the Google Assistant
const char* const kSourceFile = RAM3_SOURCE;
const char* const kPromptReq = RAM3_PROMPT;
const char* const kPromptReady = RAM3_PROMPT_READY;
unsigned g_promptConn = 0xB8;      // NBT_PROMPT_CONN (0 = off)
bool g_promptBuilt = false;        // our b8 is up or requested
static unsigned g_promptHandle = 0;       // handle of our b8 build
static long long g_promptNext = 0;

const char* const kVoice = RAM3_VOICE;
const char* const kMicOpen = RAM3_MIC;
static bool g_voiceMute = false;

void promptRouteIfNeeded(nbt::most::Client& most) {
    if (!g_promptConn) return;
    const long long now = clock_ms();
    if (now < g_promptNext) return;
    g_promptNext = now + 50;
    const bool voice = (access(kVoice, F_OK) == 0 || access(kMicOpen, F_OK) == 0) && g_lastSource >= 0 &&
                       g_lastSource != (int)g_auxSource && sessionRunning();
    if (voice != g_voiceMute) {
        g_voiceMute = voice;
        if (voice)
            printf("[Prompt] Google Assistant while the source is %02X: mute it (%02X)\n", g_lastSource, g_promptConn);
        else printf("[Prompt] Google Assistant over\n");
    }
    const bool want = (access(kPromptReq, F_OK) == 0 || voice) && sessionRunning();
    if (want && !g_promptBuilt) {
        unlink(kPromptReady);
        g_promptHandle = connectionCmd(most, 0x053, g_promptConn);
        g_promptBuilt = true;
        printf("[Prompt] Android Auto prompt: build %02X (handle %04X)\n", g_promptConn, g_promptHandle);
    } else if (!want && g_promptBuilt) {
        const unsigned h = connectionCmd(most, 0x054, g_promptConn);
        g_promptBuilt = false;
        g_promptHandle = 0;
        unlink(kPromptReady);
        printf("[Prompt] prompt over: remove %02X (handle %04X)\n", g_promptConn, h);
    }
}

// 100E's answer to our build / remove: ResultAck (D) or ErrorAck (9, "06 nn" = parameter nn wrong, 42 not available)
void onSourceResult(const nbt::most::View& m, void*) {
    // the HMI's handles are below 0x0100
    if ((m.fkt != 0x053 && m.fkt != 0x054) || m.len < 2 || m.data[0] == 0x00) return;
    const unsigned handle = (unsigned)m.data[0] << 8 | m.data[1];
    printf("[Source] %s handle %04X: %s", m.fkt == 0x053 ? "build" : "remove", handle,
           m.op == 0xD ? "done" : m.op == 0x9 ? "ERROR" : "?");
    for (size_t i = 2; i < m.len && i < 8; ++i) printf(" %02x", m.data[i]);
    printf("\n");
    if (m.fkt == 0x053 && handle == g_promptHandle && g_promptBuilt && m.op == 0xD) {
        if (FILE* f = fopen(kPromptReady, "w")) fclose(f);
    }
}
}  // namespace knob
