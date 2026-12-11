// SPDX-License-Identifier: GPL-3.0-only
// boost reader: reads boost from the engine over the MOST diagnostic tunnel into RAM
#include "plugins/boost-and-torque/reader/continuous.hpp"

namespace boost {

volatile sig_atomic_t stop = 0;

namespace {

void stopReader(int) { stop = 1; }

bool installSignals() {
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = &stopReader;
    return sigemptyset(&action.sa_mask) == 0 && sigaction(SIGTERM, &action, NULL) == 0 &&
           sigaction(SIGINT, &action, NULL) == 0 && signal(SIGPIPE, SIG_IGN) != SIG_ERR;
}

int usage() {
    fprintf(stderr, "usage: nbt_boost [--verbose] [--ecu HEX] --once [DID ...]\n"
                    "       nbt_boost [--verbose] [--period MS] [--seconds N] [--idle-exit N]\n");
    return 2;
}

int connect(Transport& tunnel) {
    if (!tunnel.start()) return 3;
    long long now_ms = nowMs(), until_ms = now_ms + 5000;
    while (!stop && now_ms >= 0 && now_ms < until_ms && !tunnel.up() && !tunnel.linkLost()) {
        usleep(10000);
        now_ms = nowMs();
    }
    if (stop) return 0;
    if (now_ms < 0) return 6;
    if (!tunnel.up() || tunnel.linkLost()) return 3;
    until_ms = now_ms + 3000;
    while (!stop && now_ms >= 0 && now_ms < until_ms && !tunnel.target() && !tunnel.linkLost()) {
        usleep(10000);
        now_ms = nowMs();
    }
    if (stop) return 0;
    if (now_ms < 0) return 6;
    if (tunnel.linkLost()) return 3;
    return tunnel.target() ? 0 : 4;
}

// one write per line: the frame trace prints to the same stream from the receive thread
void printReply(FILE* out, unsigned did, const Reply& reply) {
    char line[224], pressure[32] = "n/a";
    if (did == kLive || did == kAmbient) {
        const unsigned scaled = pressureTimes128(did, reply.raw);
        snprintf(pressure, sizeof pressure, "%u.%07u", scaled / 128, scaled % 128 * 78125);
    }
    snprintf(line, sizeof line,
             "sender=%04X target=%04X dst=%04X hdrTag=%08X op=%X header=%02X%02X ecu=%02X did=%04X "
             "raw=%02X%02X%02X%02X%02X hPa=%s reply_ms=%lld\n",
             reply.sender, reply.target, reply.dst, reply.tag, reply.op,
             (unsigned)reply.header[0], (unsigned)reply.header[1], reply.ecu, did,
             (unsigned)reply.uds[0], (unsigned)reply.uds[1], (unsigned)reply.uds[2], (unsigned)reply.uds[3],
             (unsigned)reply.uds[4], pressure, reply.took_ms);
    fputs(line, out);
    fflush(out);
}

int once(Transport& tunnel, const Options& opts, FILE* out) {
    Samples samples;
    long long next_ms = 0;
    for (size_t i = 0; i < opts.dids.size() && !stop; ++i) {
        const unsigned did = opts.dids[i];
        long long start_ms = nowMs();
        while (!stop && start_ms >= 0 && start_ms < next_ms) {
            usleep((next_ms - start_ms) * 1000);
            start_ms = nowMs();
        }
        if (stop) break;
        if (start_ms < 0) return 6;
        if (tunnel.linkLost()) return reportFailure(did, Reply(kLink));
        tunnel.submit(opts.ecu, did, 0, start_ms);
        while (!stop) {
            const long long now_ms = nowMs();
            if (now_ms < 0) return 6;
            if (tunnel.linkLost()) return reportFailure(did, Reply(kLink));
            const Exchange x = tunnel.poll(now_ms);
            const Reply& reply = x.reply;
            if (reply.status == kValue || reply.status == kSendBlocked) printReply(out, did, reply);
            if (reply.status == kValue) {
                next_ms = x.returned_ms + kDefaultPeriodMs;
                if (did == kAmbient || did == kLive) samples.accept(did, reply);
                break;
            }
            if (reply.status != kWaiting) return reportFailure(did, reply);
            usleep(5000);
        }
    }
    if (!stop && samples.live && samples.ambient)
        fprintf(out, "boost_mbar=%d\n", millibar(samples.live, samples.ambient));
    else if (!stop)
        fprintf(out, "boost_mbar=n/a\n");
    return fflush(out) == 0 && !ferror(out) ? 0 : 6;
}

int run(Transport& tunnel, const Options& opts, FILE* out) {
    const int status = connect(tunnel);
    if (status == 3) fprintf(stderr, "nbt_boost: MOST registration refused or link unavailable\n");
    if (status == 4) fprintf(stderr, "nbt_boost: tunnel key 06F0 absent from MOST registry\n");
    if (status || stop) return status;
    const long long start_ms = nowMs();
    if (start_ms < 0) return 6;
    return opts.once ? once(tunnel, opts, out) : continuous(tunnel, opts, start_ms);
}

FILE* quietMost(bool once) {
    FILE* out = stderr;
    if (once) {
        const int fd = dup(STDOUT_FILENO);
        if (fd < 0) return NULL;
        out = fdopen(fd, "w");
        if (!out) { close(fd); return NULL; }
    }
    const int sink = open("/dev/null", O_WRONLY);
    if (sink < 0) return NULL;
    const bool ok = dup2(sink, STDOUT_FILENO) >= 0;
    if (sink != STDOUT_FILENO) close(sink);
    return ok ? out : NULL;
}

}
}

int main(int argc, char** argv) {
    using namespace boost;
    Options opts;
    if (!parse(argc, argv, opts)) return usage();
    if (!installSignals()) { perror("nbt_boost: signals"); return 6; }
    if (!lockReader()) { perror("nbt_boost: reader lock"); return stop ? 0 : 6; }
    const bool cleared = opts.once || removeBoost();
    FILE* out = opts.verbose ? stdout : quietMost(opts.once);
    if (opts.verbose && setvbuf(stdout, NULL, _IOLBF, 0) != 0) out = NULL;
    static Transport tunnel(opts.once ? out : NULL, opts.period_ms);
    int status = cleared && out ? run(tunnel, opts, out) : 6;
    if (!opts.once && !removeBoost() && !status) status = 6;
    if (status == 6) fprintf(stderr, "nbt_boost: local clock, logging or RAM file operation failed\n");
    _exit(stop ? 0 : status);
}
