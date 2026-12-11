// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// boost and torque page: plugin lifecycle and page state
#ifndef PLUGINS_BOOST_AND_TORQUE_PAGE_PAGE_HPP
#define PLUGINS_BOOST_AND_TORQUE_PAGE_PAGE_HPP

#include "plugins/boost-and-torque/page/reader_start.hpp"
#include "plugins/boost-and-torque/page/shown.hpp"
#include "plugins/boost-and-torque/page/framework.hpp"
#include <pthread.h>

namespace boost_and_torque {
class Page : public bmw::PluginApp {
    class Tick : public bmw::Runnable {
    public:
        explicit Tick(Page& owner) : owner_(owner) {}
        void run() { owner_.sample(); }
    private:
        Page& owner_;
    };
    class Proof : public bmw::Runnable {
    public:
        explicit Proof(Page& owner) : owner_(owner) {}
        void run() { owner_.proveWhenDue(); }
    private:
        Page& owner_;
    };
    struct Rate {
        unsigned ticks, images, texts, failed, unconfirmed, gap_ms;
        void record(const page_values::Changes& changed, const page_values::Changes& delivered, unsigned gap);
        void log(unsigned elapsed_ms, unsigned period_ms, const page_values::Shown& shown) const;
    };
public:
    Page(bmw::IDispatcher& dispatcher, const char* name, const bmw::Bundle& params, const bmw::Bundle& cfg);
    ~Page();
    void postProof();
    void close();

private:
    void proveWhenDue();
    static bool focus(void* object, const bmw::Parcel& parcel);
    void setVisible(bool visible);
    void sample();
    page_values::Changes updateDials(const page_values::Display& display, const page_values::Changes& changed);
    void recordDials(const page_values::Display& display, const page_values::Changes& changed,
                     const page_values::Changes& delivered, uint64_t tick_ms, unsigned period_ms);

    Tick tick_;
    Proof proof_;
    uint64_t created_ms_;
    pthread_mutex_t lock_, want_lock_;
    bool visible_, pending_, closing_, refresh_;
    unsigned period_ms_;
    uint64_t rate_start_ms_, last_tick_ms_;
    Rate rate_;
    page_values::Shown shown_;
    page_values::Retries retries_;
    page_values::ReaderStart reader_;
};
}
#endif
