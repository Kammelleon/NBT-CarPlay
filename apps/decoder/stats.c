/* the statistics logged every 5 s */
#include <pthread.h>
#include <string.h>
#include "apps/decoder/base.h"
#include "apps/decoder/display.h"
#include "apps/decoder/window.h"
#include "apps/decoder/hw.h"

struct decoder_stats g_stat;

/* the interval's statistics line, when anything arrived; under g_box.lock */
static void stats_say(long long now)
{
    if (!g_stat.received && !g_stat.errors)
        return;
    const double secs = (now - g_stat.since) / 1000.0;
    const unsigned long presents = g_stat.shown + g_stat.repeated + g_stat.present_errors;
    say("stats %.1f s: received %lu (%.1f/s), decoded %lu (%.1f/s), shown %lu (%.1f/s) + %lu repeats, %lu replaced, "
        "%lu while hidden, %lu decode / %lu show errors; decode %.1f ms per call (max %.1f), show %.1f ms (max %.1f)",
        secs, g_stat.received, g_stat.received / secs, g_stat.decoded, g_stat.decoded / secs, g_stat.shown,
        g_stat.shown / secs, g_stat.repeated, g_stat.replaced, g_stat.hidden, g_stat.errors, g_stat.present_errors,
        g_stat.received ? g_stat.decode_us / 1000.0 / g_stat.received : 0.0, g_stat.decode_max / 1000.0,
        presents ? g_stat.upload_us / 1000.0 / presents : 0.0, g_stat.upload_max / 1000.0);
}

void stats_maybe(void)
{
    const long long now = now_ms();
    if (!g_stat.since)
        g_stat.since = now;
    if (now - g_stat.since < 5000)
        return;
    pthread_mutex_lock(&g_box.lock);
    stats_say(now);
    if (g_hw.active)
        say("hw: %lu pictures decoded by the car, %lu errors so far", g_hw.pictures, g_hw.errors);
    const unsigned long total = g_stat.total;
    memset(&g_stat, 0, sizeof(g_stat));
    g_stat.total = total;
    g_stat.since = now;
    pthread_mutex_unlock(&g_box.lock);
}
