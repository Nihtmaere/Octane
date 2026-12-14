// Octane - Unlocks: what the game keeps for a challenge, a race or the story, opened in the shops.
//   - The game has one table with every item that can be locked, and one routine that all rewards go through. Octane calls that routine
//     for the items that are still locked, the way the game does it when a save loads. No challenge is completed by it.
//   - Three kinds of items only: vehicle parts, weapons with their attachments, and clothes and looks. The table also holds the story's
//     own steps: those are left alone. So is what belongs to a paid edition, and clothes the game itself never hands out.
//   - Loading a save locks things again, so the table is looked at every few seconds while something here is on.
// Where it all is in game build 1.0.2.1 was found for Octane 1.1 by reading the game's code. Everything is read through Windows, which
// says no instead of crashing when the game has just thrown a list away.
#include "features.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <map>

#ifdef OCTANE_TEST
uint64_t testPlace(uint32_t at);                    // what the game has at one of the places below
void testUnlock(uint32_t item, uint8_t flags);
#endif

namespace unlocks {
namespace {

enum Kind { kParts, kWeapons, kClothes, kKinds };
const char* const kNames[kKinds] = {"vehicle parts", "weapons and attachments", "clothes and looks"};
enum : uint8_t { kUnlocked = 2, kVisible = 4, kPurchasable = 8, kOpen = kUnlocked | kVisible | kPurchasable };

constexpr uint32_t kTable = 0xA922F90, kCatalog = 0xABB75A0, kAwards = 0xABB81F8;  // each holds the address of a list
// These awards lock or open what belongs to a paid edition: the shops of the Ultimate Edition, and the pre-order pack.
constexpr uint32_t kPaid[] = {0x370622CB, 0x001414A1, 0x90EE1CD2, 0x612037F0};
constexpr double kEvery = 10;          // seconds between two looks
constexpr int kTries = 12;             // to read the game's lists
constexpr int kReads = 2500, kChanges = 300;  // in one frame

struct Item { uint32_t id, type; };
struct Row { uint32_t item; uint8_t kind, flags; uint64_t where; };
struct Table { uint32_t size, count; uint64_t rows; };

Switch g_on[kKinds];
bool g_off = false;                    // this game can't be read: nothing works until it is started again
bool g_known = false;                  // g_kinds is complete
int g_tries = 0;
double g_next = 0;

std::vector<Item> g_items;
std::vector<uint8_t> g_awards;         // the game's rows, as they are
size_t g_award = 0;
std::vector<uint32_t> g_paid, g_given; // of a paid edition; clothes that an award opens
std::map<uint32_t, uint8_t> g_kinds;   // the items that may be opened

Table g_table;
std::vector<Row> g_rows;               // the table, while its flags are being read
size_t g_row = 0;
std::vector<Row> g_jobs;               // what to change, with the new flags
size_t g_job = 0;
std::map<uint32_t, uint8_t> g_before;  // opened here: the flags it had
int g_locked[kKinds], g_all[kKinds];
bool g_counted = false;
int g_tell = -1;                       // the switch that was just moved: its result is said
bool g_asked = false;                  // the page was opened: it shows the numbers
bool g_checking = false;               // the next look only reads back what came of the changes
bool g_moved = false;                  // a switch was moved since the last look

// ---- the game's memory ----------------------------------------------------------------------------------------------------------
bool read(uint64_t from, void* to, size_t size) {
    SIZE_T got = 0;
    return from >= 0x10000 && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(from), to, size, &got) && got == size;
}
template <class T> T at(const uint8_t* row, size_t offset) {
    T out;
    std::memcpy(&out, row + offset, sizeof out);
    return out;
}
// A list of `count` rows whose address and length stand in the game's object.
bool readList(uint64_t object, size_t addressAt, size_t countAt, size_t rowSize, std::vector<uint8_t>* out) {
    uint64_t rows = 0;
    uint16_t count = 0;
    if (!read(object + addressAt, &rows, sizeof rows) || !read(object + countAt, &count, sizeof count) || !count) return false;
    out->resize(count * rowSize);
    return read(rows, out->data(), out->size());
}

#ifdef OCTANE_TEST
bool works() { return true; }
uint64_t held(uint32_t place) { return testPlace(place); }
void change(uint32_t item, uint8_t flags) { testUnlock(item, flags); }
#else
constexpr uint32_t kRoutine = 0x93E830, kLoading = 0x781E7A31;  // the reason the game gives while a save loads: no messages
bool works() {
    static const bool s_works = [] {
        static const uint8_t starts[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x44, 0x89, 0xC3, 0x48, 0x89, 0xD7,
                                         0x48, 0x89, 0xCE, 0xE8, 0xCA, 0x00, 0x00, 0x00, 0x84, 0xC0, 0x0F, 0x85, 0x91, 0x00};
        uint8_t have[sizeof starts] = {};
        return getGameVersion() == 1794606036 && read(reinterpret_cast<uint64_t>(getGameBase()) + kRoutine, have, sizeof have) &&
               !std::memcmp(have, starts, sizeof have);
    }();
    return s_works;
}
uint64_t held(uint32_t place) {
    uint64_t out = 0;
    return read(reinterpret_cast<uint64_t>(getGameBase()) + place, &out, sizeof out) ? out : 0;
}
void change(uint32_t item, uint8_t flags) {
    struct { uint32_t item, flags, more; } what = {item, flags, 0};
    const uint64_t table = held(kTable);
    if (table) reinterpret_cast<void (*)(uint64_t, const void*, uint32_t)>(static_cast<uint8_t*>(getGameBase()) + kRoutine)(table, &what, kLoading);
}
#endif

void giveUp(const char* why) {
    g_off = true;
    g_jobs.clear();
    say(std::string("Unlocks don't work here: ") + why);
}

// ---- which items ------------------------------------------------------------------------------------------------------------------
int kindOf(uint32_t type) {
    switch (type) {
    case 0x7A5E4819: return kParts;                       // vehiclemod
    case 0xE68A4A98: case 0xC38FD3EF: return kWeapons;    // weapon, weapon_mod
    case 0xC2286F01: case 0xB9B40A57: return kClothes;    // clothing, cosmetic
    default: return -1;
    }
}
bool isIn(const std::vector<uint32_t>& sorted, uint32_t id) { return std::binary_search(sorted.begin(), sorted.end(), id); }

bool begin() {
    std::vector<uint8_t> rows;
    const uint64_t catalog = held(kCatalog), awards = held(kAwards);
    if (!catalog || !awards || !readList(catalog, 0x58, 0x60, 0x68, &rows) || !readList(awards, 0x18, 0x20, 0x70, &g_awards)) return false;
    g_items.clear();
    g_paid.clear();
    g_given.clear();
    for (size_t i = 0; i < rows.size(); i += 0x68) {
        const Item item = {at<uint32_t>(&rows[i], 0x10), at<uint32_t>(&rows[i], 0x18)};
        if (kindOf(item.type) >= 0) g_items.push_back(item);
    }
    std::sort(g_items.begin(), g_items.end(), [](const Item& a, const Item& b) { return a.id < b.id; });
    g_award = 0;
    return !g_items.empty();
}

// An award is a list of items; each has flags that it switches on or off. Goes on in the next frame. False: can't be read.
bool walkAwards() {
    std::vector<uint8_t> list, flags;
    for (int reads = 0; reads < kReads && g_award < g_awards.size(); g_award += 0x70) {
        const uint8_t* row = &g_awards[g_award];
        const uint32_t id = at<uint32_t>(row, 0);
        const bool paid = std::find(std::begin(kPaid), std::end(kPaid), id) != std::end(kPaid);
        list.resize(at<uint16_t>(row, 0x38) * size_t(0x18));
        if (list.empty()) continue;
        ++reads;
        if (!read(at<uint64_t>(row, 0x30), list.data(), list.size())) return false;
        for (size_t i = 0; i < list.size(); i += 0x18) {
            const uint32_t item = at<uint32_t>(&list[i], 0);
            if (paid) g_paid.push_back(item);
            const auto known = std::lower_bound(g_items.begin(), g_items.end(), item, [](const Item& a, uint32_t b) { return a.id < b; });
            if (known == g_items.end() || known->id != item || kindOf(known->type) != kClothes) continue;
            flags.resize(at<uint16_t>(&list[i], 0x10) * size_t(0xC));
            if (flags.empty()) continue;
            ++reads;
            if (!read(at<uint64_t>(&list[i], 8), flags.data(), flags.size())) return false;
            bool opens = false;
            for (size_t k = 0; k < flags.size(); k += 0xC) opens = opens || flags[k + 4];
            if (opens) g_given.push_back(item);
        }
    }
    return true;
}

// Every award has been read. False: they make no sense, and then nothing may be opened.
bool sortItems() {
    for (uint32_t id : kPaid) {
        bool there = false;
        for (size_t i = 0; i < g_awards.size(); i += 0x70) there = there || at<uint32_t>(&g_awards[i], 0) == id;
        if (!there) return false;
    }
    std::sort(g_paid.begin(), g_paid.end());
    std::sort(g_given.begin(), g_given.end());
    int paid = 0, never = 0, all[kKinds] = {};
    g_kinds.clear();
    for (const Item& item : g_items) {
        const int kind = kindOf(item.type);
        if (isIn(g_paid, item.id)) ++paid;
        else if (kind == kClothes && !isIn(g_given, item.id)) ++never;
        else if (g_kinds.emplace(item.id, uint8_t(kind)).second) ++all[kind];
    }
    note(format("unlocks: %d vehicle parts, %d weapons and attachments, %d clothes and looks; left out: %d of a paid edition, %d the game never hands out",
                all[kParts], all[kWeapons], all[kClothes], paid, never));
    g_awards = {};
    g_items = {};
    return !g_paid.empty() && all[kClothes] >= never;  // thousands against about a hundred
}

// ---- the table --------------------------------------------------------------------------------------------------------------------
bool sameTable(const Table& a, const Table& b) { return a.size == b.size && a.rows == b.rows; }
bool tableNow(Table* out) {
    const uint64_t where = held(kTable);
    return where && read(where, out, sizeof *out) && out->size && out->size <= 1u << 18 && out->count && out->count <= out->size;
}

bool openTable() {
    std::vector<uint8_t> raw;
    if (!tableNow(&g_table)) return false;
    raw.resize(size_t(g_table.size) * 16);
    if (!read(g_table.rows, raw.data(), raw.size())) return false;
    g_rows.clear();
    g_row = 0;
    for (size_t i = 0; i < raw.size(); i += 16) {
        const uint32_t item = at<uint32_t>(&raw[i], 0);
        const auto kind = item ? g_kinds.find(item) : g_kinds.end();
        if (kind != g_kinds.end()) g_rows.push_back({item, kind->second, 0, at<uint64_t>(&raw[i], 8)});
    }
    return !g_rows.empty();
}

// The whole table has been read: what has to change?
void compare() {
    int locked[kKinds] = {}, all[kKinds] = {};
    g_jobs.clear();
    g_job = 0;
    g_moved = false;
    for (const Row& r : g_rows) {
        const bool open = (r.flags & kOpen) == kOpen;
        const auto before = g_before.find(r.item);
        ++all[r.kind];
        locked[r.kind] += !open;
        if (g_on[r.kind].on && !open && !g_checking) {
            g_before[r.item] = r.flags;
            g_jobs.push_back({r.item, r.kind, uint8_t(r.flags | kOpen), 0});
        } else if (!g_on[r.kind].on && before != g_before.end()) {
            if (open) g_jobs.push_back({r.item, r.kind, before->second, 0});
            g_before.erase(before);
        }
    }
    g_rows.clear();
    g_checking = false;
    if (!g_counted || !g_jobs.empty())
        note(format("unlocks: locked: %d of %d vehicle parts, %d of %d weapons and attachments, %d of %d clothes and looks; %d to change", locked[kParts],
                    all[kParts], locked[kWeapons], all[kWeapons], locked[kClothes], all[kClothes], int(g_jobs.size())));
    for (int k = 0; k < kKinds; ++k) g_all[k] = all[k], g_locked[k] = locked[k];
    g_counted = true;
}

void tell() {
    if (g_tell < 0) return;
    const bool on = g_on[g_tell].on;
    say(!on ? format("Unlocks: the locks are back on the %s", kNames[g_tell])
            : g_locked[g_tell] ? format("Unlocks: %d %s stayed locked", g_locked[g_tell], kNames[g_tell])
                               : format("Unlocks: the %s are open. Open the shop again to see them", kNames[g_tell]));
    g_tell = -1;
}

// What can't be read yet is tried again later, but not for ever.
void tryAgain(double now) {
    g_rows.clear();
    g_awards.clear();
    g_next = now + 5;
    if (!g_known && ++g_tries >= kTries) giveUp("the game's lists can't be read");
}

std::string count(int kind) { return g_off ? "Not available" : g_counted ? format("%d of %d", g_locked[kind], g_all[kind]) : "..."; }

}  // namespace

void start() {
    config::bind("unlocks.parts", &g_on[kParts].on);
    config::bind("unlocks.weapons", &g_on[kWeapons].on);
    config::bind("unlocks.clothes", &g_on[kClothes].on);
}

menu::Page* page() {
    static menu::Page s_page;
    s_page.title = "Unlocks";
    s_page.active = [] { return g_on[kParts].on || g_on[kWeapons].on || g_on[kClothes].on; };
    s_page.fill = [](menu::Page& p) {
        g_asked = true;
        p.toggle("Vehicle Parts", &g_on[kParts].on, "Underglow, wheels and the other parts kept for a challenge, a race or the story: open in the mod shops.");
        p.toggle("Weapons", &g_on[kWeapons].on, "The guns and attachments kept for a challenge or the story: open in the gun stores.");
        p.toggle("Clothes & Looks", &g_on[kClothes].on, "Clothes, hair, tattoos and accessories kept for a challenge or the story: open in their shops.");
        p.heading("Still locked");
        p.text("Vehicle Parts", [] { return count(kParts); });
        p.text("Weapons", [] { return count(kWeapons); });
        p.text("Clothes & Looks", [] { return count(kClothes); });
        p.heading("Good to know");
        p.text("Your challenges aren't completed");
        p.text("Off puts back this session's locks");
        p.text("Paid editions' items are left alone");
    };
    return &s_page;
}

void tick(double now) {
    if (g_off) return;
    static bool s_started = false;
    bool on = false;
    for (int k = 0; k < kKinds; ++k) {
        if (g_on[k].step() != Change::None) {
            if (s_started) g_tell = k;  // not for what was on when the game started
            g_next = 0;
            g_moved = true;
            g_checking = false;
            g_rows.clear();  // a look that was under way went by the old switches
        }
        on = on || g_on[k].on;
    }
    s_started = true;
    if (g_job < g_jobs.size()) {
        for (int i = 0; i < kChanges && g_job < g_jobs.size(); ++i, ++g_job) change(g_jobs[g_job].item, g_jobs[g_job].flags);
        if (g_job == g_jobs.size()) {
            g_jobs.clear();
            g_job = 0;
            g_checking = !g_moved;
            g_next = g_moved ? 0 : now + 0.5;
        }
        return;
    }
    if (!g_awards.empty()) {
        if (!walkAwards()) return tryAgain(now);
        if (g_award < g_awards.size()) return;
        if (!sortItems()) return giveUp("the game's list of awards is another one");
        g_known = true;
        return;
    }
    if (!g_rows.empty()) {
        const size_t end = std::min(g_rows.size(), g_row + kReads);
        for (; g_row < end; ++g_row)
            if (!read(g_rows[g_row].where, &g_rows[g_row].flags, 1)) return tryAgain(now);
        if (g_row < g_rows.size()) return;
        Table t;
        if (!tableNow(&t) || !sameTable(t, g_table)) return tryAgain(now);  // a save was loaded meanwhile
        compare();
        if (g_jobs.empty()) tell();
        return;
    }
    const bool wanted = on || g_tell >= 0 || g_checking || !g_before.empty() || (g_asked && !g_counted);
    if (!wanted || now < g_next) return;
    g_next = now + kEvery;
    if (!works()) return giveUp("they need game build 1.0.2.1");
    if (g_known ? !openTable() : !begin()) tryAgain(now);
    else if (!g_known) g_next = 0;
}

}  // namespace unlocks
