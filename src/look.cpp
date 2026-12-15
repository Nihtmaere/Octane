// Octane - what a person wears: the game's own routines for it, in build 1.0.2.1.
//
// Written for Octane; no code of others is used. Where things are was found by others, and published:
//   - nvianin, issue 1 of Kerosene: how a piece is loaded and put on.
//   - arcalone, issue 13 of Kerosene: how whole categories come off.
//   - Kerosene's research/wardrobe/NOTES.md, which writes these up with the list of a person's pieces.
// The first bytes of each routine are compared before any is called, and the lists are read through Windows, which says no instead of
// crashing if the game has just moved them.
#include "look.h"

#include <algorithm>
#include <cstring>

#ifdef OCTANE_TEST
std::vector<look::Worn> testLook();               // the test's stand-ins
bool testHasKey(uint32_t item, bool male);
bool testLoaded(uint32_t item);
void testLoad(uint32_t item);
void testClear(const std::vector<uint32_t>& categories);
#endif

namespace look {

bool putOn(const Ped& ped, const Key& key) {
    uint64_t low = 0;
    uint32_t high = 0;
    std::memcpy(&low, &key, 8);
    std::memcpy(&high, &key.body, 4);
    return vh::invoke<BOOL>(0x33E80177B03DA5B6ull, ped, low, high, TRUE) != FALSE;
}
void takeOff(const Ped& ped, uint32_t item) { vh::invoke<uint64_t>(0xD91AA37E72B91618ull, ped, item); }

#ifdef OCTANE_TEST

bool ready() { return true; }
std::vector<Worn> on(const Ped&) { return testLook(); }
bool male(const Ped&) { return true; }
bool key(uint32_t item, uint32_t pack, bool man, Key* out) {
    *out = {item, pack, uint8_t(man ? 0x11 : 0x01), 0, 0x0F, 0xFF};
    return testHasKey(item, man);
}
bool loaded(const Key& key) { return testLoaded(key.item); }
void load(const Key& key) { testLoad(key.item); }
void clear(const Ped&, const std::vector<uint32_t>& categories) { testClear(categories); }

#else

namespace {

constexpr uint64_t kPerson = 0x526E340, kLook = 0xFE83B0, kClear = 0x27AB720, kKey = 0x1A67930, kLoaded = 0x19E4DD0, kLoad = 0x7A0E80;

uint64_t base() { return reinterpret_cast<uint64_t>(getGameBase()); }

bool read(uint64_t at, void* to, size_t n) {
    SIZE_T got = 0;
    return at >= 0x10000 && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), to, n, &got) && got == n;
}
template <class T> T peek(uint64_t at) {  // 0 when it can't be read
    T value{};
    return read(at, &value, sizeof value) ? value : T{};
}

uint64_t person(const Ped& ped) {  // the game's object
    if (!ready() || !ped.valid()) return 0;
    alignas(16) Ped ref = ped;
    return reinterpret_cast<uint64_t (*)(const Ped*)>(base() + kPerson)(&ref);
}

}  // namespace

bool ready() {
    static const bool s_ready = [] {
        struct Start { uint64_t at; std::vector<uint8_t> bytes; };
        const Start starts[] = {
            {kPerson, {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x86, 0x8F, 0x1C, 0xFB, 0x48, 0x85, 0xC0, 0x74}},
            {kLook, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x06, 0x00, 0x75, 0x34}},
            {kClear, {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x85, 0xC9, 0x74, 0x48, 0x83, 0x7A, 0x08, 0x00}},
            {kKey, {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x44, 0x89, 0xC0, 0x44, 0x89, 0xC5, 0x89, 0x11, 0x44, 0x89, 0x49, 0x04}},
            {kLoaded, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xCE, 0x48, 0x8D, 0x7C, 0x24, 0x20, 0x48, 0x89, 0xF9, 0x48, 0x89, 0xF2}},
            {kLoad, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x4C, 0x89, 0xC8, 0x4C, 0x8B, 0x8C, 0x24, 0xB8, 0x00, 0x00, 0x00, 0x48, 0x89, 0xCF}},
        };
        bool ok = base() && getGameVersion() == 1794606036;
        for (const Start& s : starts) {
            uint8_t now[32];
            if (ok && (!read(base() + s.at, now, s.bytes.size()) || std::memcmp(now, s.bytes.data(), s.bytes.size()))) {
                note(format("look: game+%llX isn't what it should be", static_cast<unsigned long long>(s.at)));
                ok = false;
            }
        }
        note(ok ? "look: this build's clothes routines are known" : "look: no wardrobe on this game build");
        return ok;
    }();
    return s_ready;
}

std::vector<Worn> on(const Ped& ped) {
    const uint64_t p = person(ped);
    const uint32_t handle = p ? peek<uint32_t>(p + 0x9C) : 0;
    const uint64_t list = handle ? reinterpret_cast<uint64_t (*)(uint32_t)>(base() + kLook)(handle) : 0;
    const uint32_t count = list ? peek<uint32_t>(list + 0x160) : 0;
    std::vector<Worn> out;
    if (!count || count > 512) return out;
    for (uint32_t i = 0; i < count; ++i) {  // blocks of three
        uint64_t entry[2];                  // what it is, and the key it was put on with
        if (!read(peek<uint64_t>(list + 0x168 + uint64_t(i / 3) * 8) + uint64_t(i % 3) * 0x28, entry, sizeof entry)) return {};
        uint32_t what[2];
        if (!read(entry[0] + 0x50, what, sizeof what)) return {};
        Worn w{what[0], what[1], 0};
        Key k;
        if (read(entry[1], &k, sizeof k) && k.item == w.item && k.end == 0xFF) w.pack = k.pack;
        out.push_back(w);
    }
    return out;
}

bool male(const Ped& ped) {  // as the game tells it where it dresses people
    const uint64_t p = person(ped), model = p ? peek<uint64_t>(p + 0x20) : 0;
    const uint32_t kind = model ? peek<uint32_t>(model + 0x264) : 0;
    return kind != 0 && kind != 0xF6A70676;
}

bool key(uint32_t item, uint32_t pack, bool man, Key* out) {
    if (!ready()) return false;
    alignas(16) uint8_t made[16] = {};
    reinterpret_cast<void (*)(void*, uint32_t, uint32_t, uint32_t)>(base() + kKey)(made, item, man ? 1 : 0, pack);
    std::memcpy(out, made, sizeof *out);
    out->detail = 0x0F;  // near and far, as the game asks for
    return out->item == item;
}

bool loaded(const Key& key) {
    if (!ready()) return false;
    alignas(16) uint8_t k[16] = {};
    std::memcpy(k, &key, sizeof key);
    return reinterpret_cast<bool (*)(const void*)>(base() + kLoaded)(k);
}

void load(const Key& key) {
    if (!ready()) return;
    alignas(16) uint8_t k[16] = {}, taken[16] = {};
    alignas(16) float at[4] = {};
    alignas(16) uint64_t whenDone[4] = {}, whenNot[4] = {};  // nobody to tell
    std::memcpy(k, &key, sizeof key);
    reinterpret_cast<void* (*)(void*, const void*, uint32_t, const float*, const void*, const void*)>(base() + kLoad)(taken, k, 0, at, whenDone, whenNot);
}

void clear(const Ped& ped, const std::vector<uint32_t>& categories) {
    const uint64_t p = person(ped);
    if (!p || categories.empty()) return;
    const struct { const uint32_t* data; uint32_t count, spare; } list = {categories.data(), uint32_t(categories.size()), 0};
    reinterpret_cast<void (*)(uint64_t, const void*, void*, uint8_t)>(base() + kClear)(p, &list, nullptr, 0x1D);
}

#endif

}  // namespace look
