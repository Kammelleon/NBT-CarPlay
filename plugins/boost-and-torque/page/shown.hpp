// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// what the page shows and how often a failed update is retried
#ifndef PLUGINS_BOOST_AND_TORQUE_PAGE_SHOWN_HPP
#define PLUGINS_BOOST_AND_TORQUE_PAGE_SHOWN_HPP

#include "plugins/boost-and-torque/page/values.hpp"
#include <string.h>

namespace page_values {
// a failed update is retried for a few ticks per model, then recorded as shown: a framework result that never
// reports success must not turn every tick into four updates
class Retries {
public:
    Retries() : images_(), texts_(), wanted_() {}

    // what to record as shown; unconfirmed counts the values given up on. A new wanted value starts a new count.
    Changes settle(const Display& wanted, const Changes& changed, const Changes& delivered, unsigned limit,
                   unsigned& unconfirmed) {
        Changes shown;
        for (unsigned i = 0; i < dial_count; ++i) {
            if (wanted.dials[i].image != wanted_.dials[i].image) images_[i] = 0;
            if (strcmp(wanted.dials[i].text, wanted_.dials[i].text) != 0) texts_[i] = 0;
            shown.images[i] = one(images_[i], changed.images[i], delivered.images[i], limit, unconfirmed);
            shown.texts[i] = one(texts_[i], changed.texts[i], delivered.texts[i], limit, unconfirmed);
        }
        wanted_ = wanted;
        return shown;
    }

private:
    static bool one(unsigned& failures, bool changed, bool delivered, unsigned limit, unsigned& unconfirmed) {
        if (!changed) return false;
        if (delivered) {
            failures = 0;
            return true;
        }
        if (++failures <= limit) return false;
        failures = 0;
        ++unconfirmed;
        return true;
    }

    unsigned images_[dial_count], texts_[dial_count];
    Display wanted_;
};

class Shown {
public:
    Shown() : display_(), valid_() {}

    Changes compare(const Display& current) const {
        Changes changed;
        for (unsigned i = 0; i < dial_count; ++i) {
            changed.images[i] = !valid_.images[i] || current.dials[i].image != display_.dials[i].image;
            changed.texts[i] = !valid_.texts[i] || strcmp(current.dials[i].text, display_.dials[i].text) != 0;
        }
        return changed;
    }

    void accept(const Display& current, const Changes& delivered) {
        for (unsigned i = 0; i < dial_count; ++i) {
            if (delivered.images[i]) {
                display_.dials[i].image = current.dials[i].image;
                valid_.images[i] = true;
            }
            if (delivered.texts[i]) {
                memcpy(display_.dials[i].text, current.dials[i].text, sizeof display_.dials[i].text);
                valid_.texts[i] = true;
            }
        }
    }

    const char* text(DialId dial) const { return valid_.texts[dial] ? display_.dials[dial].text : "?"; }

private:
    Display display_;
    Changes valid_;
};

}
#endif
