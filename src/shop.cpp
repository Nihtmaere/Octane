// Octane - the Mod Shop, for the vehicle you're in. Every look and upgrade in this game is a part with a number of its own. Left and
// Right put the next one on at once, Enter shows them all, and the first choice is always what the vehicle came with.
#include "features.h"
#include "looks.h"

#include <algorithm>
#include <cstring>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>

#ifdef OCTANE_TEST
std::vector<uint32_t> testFitting(uint32_t slot);
#endif

namespace shop {
namespace {

using Ids = std::vector<uint32_t>;

enum Section { kPaintWork, kBody, kWheels, kPerformance, kGlass, kSections };
const char* const kTitles[kSections] = {"Paint", "Body", "Wheels", "Performance", "Windows & Lights"};

// `slot` is where the part goes (the game's hash of the slot's name). With a fixed list the choices are those; without one they are
// what the game says fits this vehicle.
constexpr uint32_t kTracker = 0x8C570222, kLivery = 0x805D8F10;
struct Choice { Section section; const char* name; uint32_t slot; const Part* list; int count; };
#define LIST(a) a, int(sizeof a / sizeof *a)
const Choice kChoices[] = {
    {kPaintWork, "Main Color", 0x6111A819, LIST(kPaint1)},
    {kPaintWork, "Second Color", 0x0EE0D415, LIST(kPaint2)},
    {kPaintWork, "Third Color", 0xAF7C31EC, LIST(kPaint3)},
    {kPaintWork, "Livery", kLivery, nullptr, 0},
    {kBody, "Front Bumper", 0xE7A4B1F5, nullptr, 0},
    {kBody, "Rear Bumper", 0x8D48FD33, nullptr, 0},
    {kBody, "Side Skirts", 0xA0E3AB7F, nullptr, 0},
    {kBody, "Hood", 0x659DA09B, nullptr, 0},
    {kBody, "Trunk", 0xB55E9119, nullptr, 0},
    {kBody, "Spoiler", 0x8CB81681, nullptr, 0},
    {kBody, "Fenders", 0xEF9F3DC2, nullptr, 0},
    {kBody, "Roof", 0xBC96A7E5, nullptr, 0},
    {kBody, "Exhaust", 0x80116E55, nullptr, 0},
    {kBody, "Bull Bars", 0x7057084C, nullptr, 0},
    {kWheels, "Tires", 0x90C4FF07, nullptr, 0},
    {kWheels, "Wheel Size", 0x70CC453C, nullptr, 0},
    {kPerformance, "Engine", 0x1324C9DA, nullptr, 0},
    {kPerformance, "Transmission", 0x03BC4FB4, nullptr, 0},
    {kPerformance, "Induction", 0xDA2AA669, nullptr, 0},
    {kPerformance, "Air Intake", 0xBA5DEDEE, nullptr, 0},
    {kPerformance, "Nitrous", 0xCF237743, nullptr, 0},
    {kPerformance, "Brakes", 0x3A25339A, nullptr, 0},
    {kPerformance, "Suspension", 0xE6DE018F, nullptr, 0},
    {kGlass, "Window Tint", 0x8FA5BFC6, LIST(kTint)},
    {kGlass, "Neon", 0xE709E2D2, LIST(kNeon)},
    {kGlass, "Headlight Tint", 0x1EAD7C99, nullptr, 0},
    {kGlass, "Tail Light Tint", 0x95786AEB, nullptr, 0},
};
constexpr int kCount = int(sizeof kChoices / sizeof *kChoices);
const Choice kRimChoice = {kWheels, "Rims", 0x5FBD8E4D, LIST(kRims)};
constexpr int kRimRow = kCount;  // its place in Car::changed

// What one row did to the vehicle, so that its first choice can undo just that.
struct Change { Ids added, removed; int now = -1; };
struct Car {
    Vehicle v;
    Ids original;                // every part it had before the first change
    Ids own;                     // the parts its model's own versions come with, from parts.txt
    std::map<int, Change> changed;
    std::map<int, Ids> fits;     // what the game says goes on it, asked once
    Ids live;                    // the parts on it now, read once a frame
    double liveAt = -1;
};
std::deque<Car> g_cars;          // the last few, the newest at the end

bool has(const Ids& in, uint32_t id) { return std::find(in.begin(), in.end(), id) != in.end(); }
void drop(Ids& from, uint32_t id) { from.erase(std::remove(from.begin(), from.end(), id), from.end()); }
Ids without(const Ids& a, const Ids& b) {
    Ids out;
    for (uint32_t id : a) if (!has(b, id)) out.push_back(id);
    return out;
}

// The game's own answer to "which parts go in this slot of this vehicle", for build 1.0.2.1. The places were found by menyoo-dx12
// (MIT) and published with Kerosene; the first bytes are compared before anything is called.
Ids fitting(const Vehicle& v, uint32_t slot) {
#ifdef OCTANE_TEST
    (void)v;
    return testFitting(slot);
#else
    struct List { uint32_t room, count; const uint32_t* data; uint64_t spare[2]; };
    static uint8_t* const base = reinterpret_cast<uint8_t*>(getGameBase());
    static const bool s_known = [] {
        static const uint8_t find[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x76, 0x22, 0x70, 0xFF, 0x48, 0x85, 0xC0, 0x74};
        static const uint8_t ask[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x48,
                                      0x4C, 0x89, 0xC6, 0x89, 0xD7, 0xE8, 0xA6, 0x0F, 0x65, 0x01};
        static const uint8_t done[] = {0xE9, 0x1B, 0x00, 0x00, 0x00, 0xCC};
        const bool ok = base && getGameVersion() == 1794606036 && !std::memcmp(base + 0xD35050, find, sizeof find) &&
                        !std::memcmp(base + 0x3817190, ask, sizeof ask) && !std::memcmp(base + 0x4D9C130, done, sizeof done);
        note(ok ? "shop: the game tells which parts fit" : "shop: this game build's part lists are unknown");
        return ok;
    }();
    if (!s_known) return {};
    const uint8_t* object = reinterpret_cast<const uint8_t* (*)(const Entity*)>(base + 0xD35050)(&v);
    if (!object) return {};
    List list = {};
    reinterpret_cast<void (*)(uint32_t, uint32_t, List*)>(base + 0x3817190)(*reinterpret_cast<const uint32_t*>(object + 0x9C), slot, &list);
    Ids out;
    if (list.data && list.count <= 4096) out.assign(list.data, list.data + list.count);
    if (list.data) reinterpret_cast<void (*)(const void*)>(base + 0x4D9C130)(list.data);
    return out;
#endif
}

// Octane\parts.txt: names of parts, and which ones each model comes with. Read once, when the shop is first used.
struct Book {
    std::map<uint32_t, std::string> names;
    std::map<uint64_t, std::string> models;  // the model's key -> its parts, still as text
};
const Book& book() {
    static const Book s_book = [] {
        Book b;
        std::ifstream in(std::filesystem::path(hook::home() + L"parts.txt"), std::ios::binary);
        for (std::string line; std::getline(in, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t cut = line.find('|', 2);
            if (cut == std::string::npos || line[1] != '|') continue;
            const std::string key = line.substr(2, cut - 2), rest = line.substr(cut + 1);
            if (line[0] == 'P') b.names[uint32_t(std::strtoul(key.c_str(), nullptr, 16))] = rest;
            if (line[0] == 'M') b.models[spawner::modelKey(key.c_str())] = rest;
        }
        note(format("shop: parts.txt has %d names and %d models", int(b.names.size()), int(b.models.size())));
        return b;
    }();
    return s_book;
}

// The parts the vehicle's own versions come with.
Ids ownParts(const Vehicle& v) {
    Ids out;
    const auto it = book().models.find(vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, v));  // the whole key: the SDK's list cuts it to 32 bits
    if (it == book().models.end()) return out;
    for (const char* p = it->second.c_str(); *p;) {
        char* end = nullptr;
        out.push_back(uint32_t(std::strtoul(p, &end, 16)));
        if (end == p) break;
        p = *end == ',' ? end + 1 : end;
    }
    return out;
}

Car* carOf(const Vehicle& v) {
    for (Car& c : g_cars) if (c.v == v) return &c;
    if (g_cars.size() == 6) g_cars.pop_front();
    g_cars.push_back(Car{});
    g_cars.back().v = v;
    g_cars.back().original = hook::parts(v);
    Car& c = g_cars.back();
    c.own = ownParts(v);
    std::string counts;
    for (int i = 0; i < kCount; ++i) {
        if (kChoices[i].list) continue;
        Ids& fits = c.fits[i] = fitting(v, kChoices[i].slot);
        if (kChoices[i].slot == kLivery) {  // the game puts every livery on every vehicle: only the model's own are offered
            const Ids& own = c.own;
            counts += format(" %d liveries in all,", int(fits.size()));
            fits.erase(std::remove_if(fits.begin(), fits.end(), [&](uint32_t id) { return !has(own, id); }), fits.end());
        }
        counts += format(" %s %d,", kChoices[i].name, int(c.fits[i].size()));
    }
    note(format("shop: %d parts on it; fitting:", int(c.original.size())) + counts);
    return &c;
}

// The car the shop works on; null on foot.
Car* mine() {
    const Vehicle v = game::myVehicle();
    return v.valid() ? carOf(v) : nullptr;
}

const Choice& choice(int row) { return row == kRimRow ? kRimChoice : kChoices[row]; }
int countOf(Car& c, int row) { return choice(row).list ? choice(row).count : int(c.fits[row].size()); }
uint32_t idOf(Car& c, int row, int i) { return choice(row).list ? choice(row).list[i].id : c.fits[row][size_t(i)]; }

std::string nameOf(Car& c, int row, int i) {
    if (i < 0 || i >= countOf(c, row)) return "Stock";
    if (choice(row).list) return choice(row).list[i].name;
    const uint32_t id = idOf(c, row, i);
    for (const Part& p : kNamed) if (p.id == id) return p.name;
    const auto it = book().names.find(id);
    return it != book().names.end() ? it->second : format("%d", i + 1);
}

const Ids& onNow(Car& c) {
    if (c.liveAt != seconds()) c.live = hook::parts(c.v), c.liveAt = seconds();
    return c.live;
}

// A part from this row's list that is on the vehicle, and isn't one its model came with: an upgrade fitted here or anywhere else,
// such as the game's own shop.
bool fitted(Car& c, uint32_t id) { return has(onNow(c), id) && !(has(c.own, id) && has(c.original, id)); }

// The choice on the vehicle now; -1 is what it came with. The colors' and the rest of a fixed list's parts stand for others, so for
// those it's the choice picked here.
int current(Car& c, int row) {
    const auto it = c.changed.find(row);
    if (choice(row).list && it != c.changed.end() && it->second.now >= 0) return it->second.now;
    for (int i = countOf(c, row) - 1; i >= 0; --i) if (fitted(c, idOf(c, row, i))) return i;
    return -1;
}

void put(const Vehicle& v, const Ids& off, const Ids& on) {
    for (uint32_t id : off) hook::removePart(v, id);
    for (uint32_t id : on) hook::addPart(v, id);
}

void fit(Car& c, int row, int i) {
    Change& ch = c.changed[row];
    if (i == current(c, row)) return;
    c.liveAt = -1;
    const Ids before = hook::parts(c.v);
    if (before.empty()) return say("This vehicle can't be changed");
    if (i < 0) {
        put(c.v, ch.added, ch.removed);
        // A performance upgrade fitted elsewhere comes off too: stock there is the vehicle without one.
        int other = 0;
        if (choice(row).section == kPerformance)
            for (int k = 0; k < countOf(c, row); ++k) if (fitted(c, idOf(c, row, k))) hook::removePart(c.v, idOf(c, row, k)), ++other;
        note(format("shop: %s back to stock, %d off, %d on, %d fitted elsewhere off", choice(row).name, int(ch.added.size()),
                    int(ch.removed.size()), other));
        ch = Change{};
        c.liveAt = -1;
        return;
    }
    const uint32_t id = idOf(c, row, i);
    const bool taken = hook::addPart(c.v, id);
    const Ids after = hook::parts(c.v), came = without(after, before), went = without(before, after);
    note(format("shop: %s %s (%08X): %s, %d came, %d went", choice(row).name, nameOf(c, row, i).c_str(), id, taken ? "taken" : "refused",
                int(came.size()), int(went.size())));
    const bool nothing = !choice(row).list && came.empty() && !has(before, id);  // a fixed list's parts stand for others
    if (!taken || nothing) return say(std::string(choice(row).name) + ": that one doesn't go on this vehicle");
    for (uint32_t p : went) has(ch.added, p) ? drop(ch.added, p) : ch.removed.push_back(p);
    for (uint32_t p : came) has(ch.removed, p) ? drop(ch.removed, p) : ch.added.push_back(p);
    ch.now = i;
    c.liveAt = -1;
}

void withCar(int row, const std::function<void(Car&, int)>& run) {
    if (Car* c = mine()) run(*c, row);
    else menu::refresh();
}

void stock() {
    Car* c = mine();
    if (!c) return;
    const Ids now = hook::parts(c->v);
    if (now.empty() || c->original.empty()) return say("This vehicle can't be changed");
    put(c->v, without(now, c->original), without(c->original, now));
    const Ids then = hook::parts(c->v);
    note(format("shop: all stock, %d parts still differ", int(without(then, c->original).size() + without(c->original, then).size())));
    c->changed.clear();
    c->liveAt = -1;
    say("Back to how it came");
}

// The best of each kind that the game has a name for.
void upgrade() {
    Car* c = mine();
    if (!c) return;
    int done = 0;
    for (int row = 0; row < kCount; ++row) {
        if (kChoices[row].section != kPerformance) continue;
        for (int i = countOf(*c, row) - 1; i >= 0; --i) {
            const std::string name = nameOf(*c, row, i);
            if (name != "Stage 4" && name != "Level 3" && name != "Supercharger" && name != "Full Intake" && name != "Nitrous") continue;
            fit(*c, row, i);
            done += current(*c, row) == i;
            break;
        }
    }
    say(done ? format("Upgrades fitted: %d", done) : std::string("Nothing to upgrade on this vehicle"));
}

bool onFoot(menu::Page& p) {
    if (mine()) return false;
    p.text("Get in a vehicle first");
    return true;
}

menu::Page g_lists[kCount], g_sections[kSections], g_rims;
menu::Finder g_findRims;

void rowFor(menu::Page& p, Car& c, int row) {
    const int count = countOf(c, row);
    if (!count) return;
    g_lists[row].title = choice(row).name;
    g_lists[row].fill = [row](menu::Page& q) {
        if (onFoot(q)) return;
        Car& car = *mine();
        for (int i = -1; i < countOf(car, row); ++i) {
            q.button(nameOf(car, row, i), "", [row, i] { withCar(row, [i](Car& k, int r) { fit(k, r, i); }); }).value = [row, i] {
                Car* k = mine();
                return std::string(k && current(*k, row) == i ? "On" : "");
            };
        }
    };
    menu::Row& r = p.open(choice(row).name, &g_lists[row], "Left and Right change it at once. Enter shows them all.");
    r.turn = [row](int by) {
        withCar(row, [by](Car& k, int me) {
            const int n = countOf(k, me) + 1;  // stock comes first
            fit(k, me, n > 1 ? (current(k, me) + 1 + by + n) % n - 1 : -1);
        });
    };
    r.value = [row] {
        Car* k = mine();
        return k ? nameOf(*k, row, current(*k, row)) : std::string("-");
    };
}

void fillRims(menu::Page& p) {
    if (onFoot(p)) return;
    static std::vector<menu::Found> s_all;
    if (s_all.empty()) for (const Part& r : kRims) s_all.push_back({r.name, nullptr});
    const auto hits = g_findRims.fill(p, s_all, "rim");
    const auto rim = [&p](const char* name, int i) {
        p.button(name, "", [i] { withCar(kRimRow, [i](Car& c, int r) { fit(c, r, i); }); }).value = [i] {
            Car* c = mine();
            return std::string(c && current(*c, kRimRow) == i ? "On" : "");
        };
    };
    if (g_findRims.text.empty()) rim("Stock", -1);
    for (const int i : hits) rim(kRims[i].name, i);
}

void fillSection(menu::Page& p, Section section) {
    if (onFoot(p)) return;
    Car& c = *mine();
    if (section == kPerformance) p.button("Full Upgrade", "The best engine, transmission, induction and nitrous this vehicle takes.", upgrade);
    if (section == kWheels) {
        g_rims.title = "Rims";
        g_rims.fill = fillRims;
        menu::Row& rims = p.open("Rims", &g_rims, "475 rims, by name: type one, or pick letters with a pad.");
        rims.pick = [] { g_findRims.clear(); };
        rims.value = [] {
            Car* k = mine();
            return k ? nameOf(*k, kRimRow, current(*k, kRimRow)) : std::string("-");
        };
    }
    for (int i = 0; i < kCount; ++i) if (kChoices[i].section == section) rowFor(p, c, i);
    if (p.rows.empty()) p.text("Nothing for this vehicle");
}

void tracker() {
    const Vehicle v = game::myVehicle();
    if (!v.valid()) return;
    say(removeTracker(v) ? "The tracker is off" : "This vehicle has no tracker");
}

}  // namespace

int removeTracker(const Vehicle& v) {
    if (!hook::canChangeParts()) return 0;
    Ids known = fitting(v, kTracker);
    for (uint32_t id : {0x8BC8BE8Du, 0x3A402C7Eu, 0xBCD8A25Fu, 0x2147F71Cu, 0x6CFDDD3Eu}) known.push_back(id);
    int off = 0;
    for (uint32_t id : hook::parts(v)) {
        if (!has(known, id)) continue;
        hook::removePart(v, id);
        const bool gone = !has(hook::parts(v), id);
        note(format("shop: tracker %08X %s", id, gone ? "taken off" : "stayed on"));
        off += gone;
    }
    for (Car& c : g_cars) if (c.v == v) {
        for (uint32_t id : known) drop(c.original, id);  // stock doesn't bring it back
        c.liveAt = -1;
    }
    return off;
}

// A part can bring others or push them out, and a new vehicle may take a moment to tell its parts: so it looks again after each go.
int wear(const Vehicle& v, const std::vector<uint32_t>& parts) {
    Ids now = hook::parts(v);
    for (const double until = seconds() + 2; now.empty() && seconds() < until; now = hook::parts(v)) WAIT(0);
    if (now.empty()) return -1;
    Ids off = without(now, parts), on = without(parts, now);
    for (int go = 1; go <= 8 && !(off.empty() && on.empty()); ++go) {
        note(format("shop: putting saved parts on, go %d: %d off, %d on", go, int(off.size()), int(on.size())));
        put(v, off, on);
        WAIT(0);
        now = hook::parts(v);
        if (now.empty()) return -1;  // the vehicle is gone
        off = without(now, parts), on = without(parts, now);
    }
    for (uint32_t id : off) note(format("shop: %08X stayed on", id));
    for (uint32_t id : on) note(format("shop: %08X didn't go on", id));
    g_cars.erase(std::remove_if(g_cars.begin(), g_cars.end(), [&v](const Car& c) { return c.v == v; }), g_cars.end());  // this is how it came
    return int(off.size() + on.size());
}

menu::Page* page() {
    static menu::Page s_page;
    s_page.title = "Mod Shop";
    s_page.fill = [](menu::Page& p) {
        if (onFoot(p)) return;
        for (int s = 0; s < kSections; ++s) {
            g_sections[s].title = kTitles[s];
            g_sections[s].fill = [s](menu::Page& q) { fillSection(q, Section(s)); };
            p.open(kTitles[s], &g_sections[s], "");
        }
        p.heading("Whole vehicle");
        p.button("Remove Tracker", "Takes off the tracker it came with.", tracker);
        p.button("Back to Stock", "Undoes everything you changed here.", stock);
    };
    return &s_page;
}

}  // namespace shop
