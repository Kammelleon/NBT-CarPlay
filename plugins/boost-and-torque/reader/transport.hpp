// SPDX-License-Identifier: GPL-3.0-only
// MOST transport of the reader
#ifndef PLUGINS_BOOST_AND_TORQUE_READER_TRANSPORT_HPP
#define PLUGINS_BOOST_AND_TORQUE_READER_TRANSPORT_HPP

#include "plugins/boost-and-torque/reader/flight.hpp"
#include "platform/most-dsi/most/client.hpp"
#include <signal.h>
#include <stdio.h>

namespace boost {

extern volatile sig_atomic_t stop;

// the diagnostic tunnel's FBlock, instance and function
enum { kBlock = 0x06, kInstance = 0xF0, kFunction = 0x050, kKey = (kBlock << 8) | kInstance };

// holds a mutex for one scope
struct Guard {
    pthread_mutex_t& lock;
    explicit Guard(pthread_mutex_t& mutex) : lock(mutex) { pthread_mutex_lock(&lock); }
    ~Guard() { pthread_mutex_unlock(&lock); }
};

struct Exchange {
    Reply reply;
    long long sent_ms, returned_ms;
};

class Transport {
public:
    Transport(FILE* frame_log, unsigned override_ms);
    bool start();
    unsigned target();
    bool linkLost();
    bool up() const { return most_.state() == nbt::most::kUp; }
    void submit(unsigned ecu, unsigned did, unsigned period_ms, long long now_ms);
    Exchange poll(long long now_ms);

private:
    static void registry(uint32_t id, const uint8_t* p, uint32_t len, void* self);
    static void link(nbt::most::LinkState state, void* self);
    static void receive(const nbt::most::View& m, void* self);
    static void* sendLoop(void* self);
    void sendOne();

    nbt::most::Client most_;
    pthread_mutex_t lock_;
    pthread_cond_t wake_;
    FILE* const frame_log_;
    const unsigned override_ms_;
    unsigned target_, ecu_, did_, period_ms_;
    bool seen_up_, lost_, queued_, sending_;
    long long queued_ms_, sent_ms_, returned_ms_;
    Reply failure_;
    Flight flight_;
};

}

#endif

