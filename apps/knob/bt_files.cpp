// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: Bluetooth addresses and selections kept in files, and the unit's device list

#include "apps/knob/knob.hpp"
#include "apps/knob/bluetooth.hpp"
#define printf stamped

namespace knob {
static bool parseBtAddr(const char* t, uint8_t a[6]) {
    unsigned v[6];
    if (sscanf(t, "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) return false;
    for (int i = 0; i < 6; ++i) { if (v[i] > 0xFF) return false; a[i] = (uint8_t)v[i]; }
    return true;
}
// a selection that makes sense for a phone: something ticked, only the known bits, not both telephones
static unsigned btSaneSel(unsigned sel) {
    sel &= 0xFF;
    if (!sel || (sel & ~0x17u) || ((sel & 0x01) && (sel & 0x10))) return 0;
    return sel;
}
// `sel`: the selection after the address, if the file has one ("aa:bb:cc:dd:ee:ff 03"), else 0
bool readBtAddr(const char* path, uint8_t a[6], unsigned* sel) {
    char t[64] = {0};
    FILE* f = fopen(path, "r");
    if (!f) return false;
    const size_t n = fread(t, 1, sizeof(t) - 1, f);
    fclose(f);
    t[n] = 0;
    if (sel) {
        unsigned v = 0;
        *sel = n > 17 && sscanf(t + 17, " %x", &v) == 1 ? btSaneSel(v) : 0;
    }
    return parseBtAddr(t, a);
}
// kBtUser: the phone and the driver's selection ("aa:bb:cc:dd:ee:ff 03"; 00 = nothing ticked, kept as such)
bool readBtUser(uint8_t a[6], unsigned* sel) {
    char t[64] = {0};
    FILE* f = fopen(kBtUser, "r");
    if (!f) return false;
    const size_t n = fread(t, 1, sizeof(t) - 1, f);
    fclose(f);
    t[n] = 0;
    unsigned v = 0;
    if (n <= 17 || sscanf(t + 17, " %x", &v) != 1 || !parseBtAddr(t, a)) return false;
    *sel = v & 0x17;
    return true;
}
void writeBtUser(const uint8_t a[6], unsigned sel, const char* why) {
    uint8_t kept[6];
    unsigned keptSel = 0;
    if (readBtUser(kept, &keptSel) && !memcmp(kept, a, 6) && keptSel == (sel & 0x17)) return;   // no flash write
    if (FILE* f = fopen(kBtUser, "w")) {
        fprintf(f, "%02x:%02x:%02x:%02x:%02x:%02x %02x\n", a[0], a[1], a[2], a[3], a[4], a[5], sel & 0x17);
        fclose(f);
    }
    printf("[BT] %02x:%02x:%02x:%02x:%02x:%02x: the driver's selection %02X kept (%s)\n", a[0], a[1], a[2], a[3], a[4],
           a[5], sel & 0x17, why);
}
// the selection to give the phone back: the driver's (kBtUser), else 03; kBtUser written then
unsigned btUserSelFor(const uint8_t a[6]) {
    uint8_t u[6];
    unsigned sel = 0;
    if (readBtUser(u, &sel) && !memcmp(u, a, 6)) return sel;
    writeBtUser(a, g_btSelOn, "none seen yet: telephone and audio");
    return g_btSelOn;
}

// the phone at offset i of the device list: the selection from its FunctionalSupport word
static unsigned btListFound(const uint8_t a[6], const std::vector<uint8_t>& l, size_t i) {
    const unsigned word = (unsigned)l[i + 10] << 8 | l[i + 11];
    const unsigned sel = btSaneSel(word);
    printf("[BT] %02x:%02x:%02x:%02x:%02x:%02x in the device list (offset %u): FunctionalSupport %04X -> %s %02X\n",
           a[0], a[1], a[2], a[3], a[4], a[5], (unsigned)i, word, sel ? "selection" : "NOT taken, back to",
           sel ? sel : g_btSelOn);
    return sel;
}

// the phone's selection from 204C's last device list (0: no list, not in it, or not sensible)
unsigned btListSel(const uint8_t a[6]) {
    pthread_mutex_lock(&g_btMx);
    const std::vector<uint8_t> l = g_btList;
    pthread_mutex_unlock(&g_btMx);
    for (size_t i = 0; i + 12 <= l.size(); ++i)
        if (!memcmp(&l[i], a, 6)) return btListFound(a, l, i);
    printf("[BT] %02x:%02x:%02x:%02x:%02x:%02x: %s, back to %02X afterwards\n", a[0], a[1], a[2], a[3], a[4], a[5],
           l.empty() ? "no device list (C10) seen yet" : "not in the device list", g_btSelOn);
    return 0;
}

void btWriteMarker(const uint8_t a[6], unsigned sel) {
    uint8_t kept[6];
    unsigned keptSel = 0;
    if (readBtAddr(kBtRestore, kept, &keptSel) && !memcmp(kept, a, 6) && keptSel == sel) return;   // no flash write
    if (FILE* f = fopen(kBtRestore, "w")) {
        if (sel) fprintf(f, "%02x:%02x:%02x:%02x:%02x:%02x %02x\n", a[0], a[1], a[2], a[3], a[4], a[5], sel);
        else fprintf(f, "%02x:%02x:%02x:%02x:%02x:%02x\n", a[0], a[1], a[2], a[3], a[4], a[5]);
        fclose(f);
    }
}
}  // namespace knob
