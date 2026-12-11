// SPDX-License-Identifier: GPL-3.0-only
// one diagnostic read at a time over the MOST tunnel, sent from its own thread
#include "plugins/boost-and-torque/reader/transport.hpp"
#include "plugins/boost-and-torque/reader/files.hpp"

namespace boost {
namespace most = nbt::most;
namespace {

Reply blockedSend(Reply reply) {
    reply.status = kSendBlocked;
    return reply;
}

}

Transport::Transport(FILE* frame_log, unsigned override_ms)
    : frame_log_(frame_log), override_ms_(override_ms), target_(0), ecu_(0), did_(0), period_ms_(0),
      seen_up_(false), lost_(false), queued_(false),
      sending_(false), queued_ms_(0), sent_ms_(-1), returned_ms_(-1) {
    pthread_mutex_init(&lock_, NULL);
    pthread_cond_init(&wake_, NULL);
}

bool Transport::start() {
    pthread_t sender;
    return most_.setInfoTap(&registry, this) && most_.addDevCtrl(kKey) && most_.addLinkListener(&link, this) &&
           most_.addRoute(kBlock, kInstance, kFunction, most::kAny, &receive, this) &&
           pthread_create(&sender, NULL, &sendLoop, this) == 0;
}

unsigned Transport::target() {
    Guard guard(lock_);
    return target_;
}

bool Transport::linkLost() {
    Guard guard(lock_);
    const most::LinkState state = most_.state();
    return lost_ || state == most::kRefused || (seen_up_ && state != most::kUp);
}

void Transport::submit(unsigned ecu, unsigned did, unsigned period_ms, long long now_ms) {
    Guard guard(lock_);
    if (sending_ || (failure_.status != kWaiting && failure_.status != kNoWant)) return;
    ecu_ = ecu;
    did_ = did;
    period_ms_ = period_ms;
    queued_ms_ = now_ms;
    sent_ms_ = returned_ms_ = -1;
    failure_ = Reply();
    queued_ = true;
    pthread_cond_signal(&wake_);
}

Exchange Transport::poll(long long now_ms) {
    Guard guard(lock_);
    Exchange out = {failure_, sent_ms_, returned_ms_};
    if (out.reply.status != kWaiting) return out;
    if (sent_ms_ < 0 && now_ms >= queued_ms_ + kAnswerMs) failure_ = Reply(kTimeout);
    if (sent_ms_ >= 0) {
        out.reply = flight_.poll(now_ms);
        if (sending_ && out.reply.status == kValue) {
            if (flight_.deadlineReached(now_ms)) failure_ = blockedSend(out.reply);
            out.reply = Reply();
        }
    }
    if (failure_.status != kWaiting) out.reply = failure_;
    return out;
}

void* Transport::sendLoop(void* self) {
    Transport& t = *static_cast<Transport*>(self);
    if (!t.most_.start("NBTPROJ_DIAG")) {
        Guard guard(t.lock_);
        t.lost_ = true;
        return NULL;
    }
    while (!stop) t.sendOne();
    return NULL;
}

void Transport::sendOne() {
    most::Msg msg;
    {
        Guard guard(lock_);
        while (!queued_) pthread_cond_wait(&wake_, &lock_);
        queued_ = false;
        msg.dst = target_; msg.src = 0; msg.fblock = kBlock; msg.inst = kInstance; msg.fkt = kFunction;
        msg.opType = 0; msg.txType = 0; msg.varTag = 1; msg.varVal = 0; msg.hdrTag = 0xFFFFu;
        msg.data = request(ecu_, did_);
        if (stop || failure_.status != kWaiting) return;
        if (period_ms_ && readWantPeriod(override_ms_) != period_ms_) {
            failure_ = Reply(kNoWant);
            return;
        }
        const long long now_ms = nowMs();
        if (stop || lost_ || now_ms < 0 || !target_ || most_.state() != most::kUp ||
            now_ms >= queued_ms_ + kAnswerMs || !flight_.begin(target_, ecu_, did_, now_ms)) {
            failure_ = Reply(kLink);
            return;
        }
        sent_ms_ = now_ms;
        sending_ = true;
    }
    // DSI sends synchronously with no vendor timeout. The main thread owns the deadline and cleanup.
    const bool sent = most_.send(msg);
    long long returned_ms = -1;
    const long long now_ms = nowMs(&returned_ms);
    Guard guard(lock_);
    sending_ = false;
    if (failure_.status != kWaiting) return;
    if (now_ms < 0 || !sent) failure_ = Reply(kLink);
    if (now_ms >= 0 && flight_.deadlineReached(now_ms)) {
        const Reply reply = flight_.poll(now_ms);
        if (reply.status == kValue) failure_ = blockedSend(reply);
    }
    if (now_ms >= 0) returned_ms_ = returned_ms;
}

}
