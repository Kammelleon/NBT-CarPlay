// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// refresh the boost and torque page and follow its focus
#include "plugins/boost-and-torque/page/page.hpp"
#include "plugins/boost-and-torque/page/files.hpp"
#include "plugins/boost-and-torque/page/reader_spawn.hpp"
#include "plugins/boost-and-torque/page/runtime.hpp"

namespace boost_and_torque {
namespace {
const unsigned report_interval_ms = 1000;
const unsigned retry_ticks = 8;
const unsigned image_models[page_values::dial_count] = {31, 33};
const unsigned text_models[page_values::dial_count] = {32, 34};
}

void Page::Rate::record(const page_values::Changes& changed, const page_values::Changes& delivered, unsigned gap) {
    ++ticks;
    if (gap > gap_ms) gap_ms = gap;
    for (unsigned i = 0; i < page_values::dial_count; ++i) {
        images += delivered.images[i];
        texts += delivered.texts[i];
        failed += changed.images[i] - delivered.images[i] + changed.texts[i] - delivered.texts[i];
    }
}

void Page::Rate::log(unsigned elapsed_ms, unsigned period_ms, const page_values::Shown& shown) const {
    char message[160];
    snprintf(message, sizeof message,
             "ticks=%u images=%u texts=%u failed=%u unconfirmed=%u ms=%u gap=%u period=%u boost=%s torque=%s",
             ticks, images, texts, failed, unconfirmed, elapsed_ms, gap_ms, period_ms,
             shown.text(page_values::boost), shown.text(page_values::torque));
    page_runtime::log(message);
}

bool Page::focus(void* object, const bmw::Parcel& parcel) {
    bool visible = false;
    if (!parcel.readBool(visible)) return false;
    static_cast<Page*>(object)->setVisible(visible);
    return true;
}

void Page::setVisible(bool visible) {
    // take the want lock first so a tick cannot republish after blur or close
    pthread_mutex_lock(&want_lock_);
    page_values::Line speed;
    if (visible) page_files::read_line(page_runtime::speed_path, speed);
    const uint64_t now_ms = page_runtime::now_ms();
    pthread_mutex_lock(&lock_);
    const bool changed = !closing_ && visible_ != visible;
    const bool start_tick = changed && visible && !pending_;
    if (changed) {
        visible_ = visible;
        if (visible) period_ms_ = page_values::speed_period(speed);
        refresh_ = true;
        if (visible) reader_.focus();
        rate_start_ms_ = now_ms;
        last_tick_ms_ = 0;
        rate_ = Rate();
        pending_ = pending_ || start_tick;
    }
    pthread_mutex_unlock(&lock_);
    if (changed && visible) page_files::publish_want(now_ms, period_ms_);
    if (changed && !visible) page_files::clear_want();
    pthread_mutex_unlock(&want_lock_);

    if (changed) {
        printf("BOOST_AND_TORQUE focus=%u\n", unsigned(visible));
        fflush(stdout);
        page_runtime::log(visible ? "focus=1" : "focus=0");
    }
    if (start_tick) post(&tick_, 0);
}

page_values::Changes Page::updateDials(const page_values::Display& display, const page_values::Changes& changed) {
    page_values::Changes delivered;
    for (unsigned i = 0; i < page_values::dial_count; ++i) {
        const page_values::Dial& dial = display.dials[i];
        delivered.images[i] = changed.images[i] && updateModel(image_models[i], bmw::ImageID(dial.image));
        delivered.texts[i] = changed.texts[i] && updateModel(text_models[i], dial.text);
    }
    return delivered;
}

void Page::sample() {
    pthread_mutex_lock(&want_lock_);
    pthread_mutex_lock(&lock_);
    pending_ = visible_ && !closing_;
    if (!pending_) {
        pthread_mutex_unlock(&lock_);
        pthread_mutex_unlock(&want_lock_);
        return;
    }
    const unsigned period_ms = period_ms_;
    pthread_mutex_unlock(&lock_);

    page_values::Line boost_line, torque_line;
    const uint64_t tick_ms = page_runtime::now_ms();
    page_files::read_line(page_files::boost_path, boost_line);
    page_files::read_line(page_files::torque_path, torque_line);
    const uint64_t now_ms = page_runtime::now_ms();
    const page_values::Display display = page_values::select(boost_line, torque_line, now_ms);
    page_files::publish_want(now_ms, period_ms);

    pthread_mutex_lock(&lock_);
    if (refresh_) {
        shown_ = page_values::Shown();
        retries_ = page_values::Retries();
    }
    const page_values::Changes changed = shown_.compare(display);
    refresh_ = false;
    const bool start_reader = reader_.due(strcmp(display.dials[page_values::boost].text, "--") != 0, now_ms);
    pthread_mutex_unlock(&lock_);
    pthread_mutex_unlock(&want_lock_);

    if (start_reader) page_runtime::log(page_reader::start() ? "reader: started" : "reader: not started");
    const page_values::Changes delivered = updateDials(display, changed);
    recordDials(display, changed, delivered, tick_ms, period_ms);
    post(&tick_, period_ms);
}

void Page::recordDials(const page_values::Display& display, const page_values::Changes& changed,
                            const page_values::Changes& delivered, uint64_t tick_ms, unsigned period_ms) {
    Rate report = Rate();
    page_values::Shown shown;
    unsigned elapsed_ms = 0;
    pthread_mutex_lock(&lock_);
    if (!refresh_ && !closing_) {
        shown_.accept(display, retries_.settle(display, changed, delivered, retry_ticks, rate_.unconfirmed));
        rate_.record(changed, delivered, last_tick_ms_ ? unsigned(tick_ms - last_tick_ms_) : 0);
        last_tick_ms_ = tick_ms;
        const unsigned window_ms = unsigned(tick_ms - rate_start_ms_);
        if (window_ms >= report_interval_ms) {
            elapsed_ms = window_ms;
            report = rate_;
            shown = shown_;
            rate_start_ms_ = tick_ms;
            rate_ = Rate();
        }
    }
    pthread_mutex_unlock(&lock_);
    if (elapsed_ms) report.log(elapsed_ms, period_ms, shown);
}
}
