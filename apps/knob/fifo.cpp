// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: key lines into the phone session's FIFO, the stop flag and the clock

#include "apps/knob/knob.hpp"
#include "apps/knob/fifo.hpp"
#define printf stamped

namespace knob {
volatile sig_atomic_t g_stop = 0;
void onSignal(int) { g_stop = 1; }
const char* g_fifo = RAM3_INPUT_FIFO;
static int g_fd = -1;
pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
unsigned g_sent = 0, g_dropped = 0;

void forward(const char* line, size_t n) {
    // DSI callback thread: never block; a full or absent reader drops the event
    pthread_mutex_lock(&g_mx);
    if (g_fd < 0) g_fd = open(g_fifo, O_WRONLY | O_NONBLOCK);
    if (g_fd >= 0 && write(g_fd, line, n) == (ssize_t)n) ++g_sent;
    else {
        ++g_dropped;
        if (g_fd >= 0 && errno != EAGAIN) { close(g_fd); g_fd = -1; }
    }
    pthread_mutex_unlock(&g_mx);
}

long long nowMs() {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

void wheelKeyLine(unsigned key, int down, const char* what) {
    char line[48];
    const int n = snprintf(line, sizeof(line), "K %u %d\n", key, down);
    if (n <= 0 || n >= (int)sizeof(line)) return;
    printf("[Wheel->AA] %s %s", what, line);
    forward(line, (size_t)n);
}
}  // namespace knob
