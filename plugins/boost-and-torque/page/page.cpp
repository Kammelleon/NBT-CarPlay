// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// guarded lifecycle of the boost and torque page
#include "plugins/boost-and-torque/page/page.hpp"
#include "plugins/boost-and-torque/page/files.hpp"
#include "plugins/boost-and-torque/page/runtime.hpp"
#include <stdio.h>

namespace boost_and_torque {
namespace {
const unsigned proof_delay_ms = 120000;
}

Page::Page(bmw::IDispatcher& dispatcher, const char* name, const bmw::Bundle& params, const bmw::Bundle& cfg)
    : PluginApp(dispatcher, bmw::BasicString<char>(name), params, cfg), tick_(*this), proof_(*this),
      created_ms_(page_runtime::now_ms()), visible_(false), pending_(false), closing_(false), refresh_(true),
      period_ms_(page_values::normal_period_ms), rate_start_ms_(0), last_tick_ms_(0), rate_(), shown_(),
      retries_(), reader_() {
    pthread_mutex_init(&lock_, 0);
    pthread_mutex_init(&want_lock_, 0);
    bmw::FocusHandler handler = {this, focus};
    addHandler(10, 1, handler);
}

Page::~Page() {
    pthread_mutex_destroy(&want_lock_);
    pthread_mutex_destroy(&lock_);
}

void Page::close() {
    pthread_mutex_lock(&want_lock_);
    pthread_mutex_lock(&lock_);
    closing_ = true;
    pthread_mutex_unlock(&lock_);
    page_files::clear_want();
    pthread_mutex_unlock(&want_lock_);
    stop();
}

void Page::postProof() { post(&proof_, proof_delay_ms); }

// the framework's timer runs on the wall clock, which the car may move forward; count on the monotonic one
void Page::proveWhenDue() {
    const uint64_t elapsed = page_runtime::now_ms() - created_ms_;
    if (elapsed < proof_delay_ms) post(&proof_, proof_delay_ms - unsigned(elapsed));
    else page_runtime::prove();
}
}

namespace {
using boost_and_torque::Page;

bmw::PluginApp* create(bmw::IDispatcher& dispatcher, const char* name,
                       const bmw::Bundle& params, const bmw::Bundle& cfg) {
    if (!page_runtime::allow()) return 0;
    Page* page = new Page(dispatcher, name, params, cfg);
    if (!page->start()) {
        // kept, not deleted: after a refused start the dispatcher may still reach the object
        page_runtime::log("start failed");
        return 0;
    }
    printf("BOOST_AND_TORQUE ready\n");
    fflush(stdout);
    page->postProof();
    return page;
}

void destroy(bmw::PluginApp* app) {
    // kept, not deleted: an interrupted stop may still let a tick reach the object after this
    static_cast<Page*>(app)->close();
}

struct Descriptor {
    unsigned short major, minor;
    const char* name;
    const char* vendor;
    bmw::PluginApp* (*create)(bmw::IDispatcher&, const char*, const bmw::Bundle&, const bmw::Bundle&);
    void (*destroy)(bmw::PluginApp*);
};
}

extern "C" {
__attribute__((visibility("default"))) Descriptor pluginAppInfo =
    {1, 1, "BoostAndTorque", "NBT-Project", create, destroy};
}
