// Octane - Training: Jason's and Lucia's strength, cardio and focus levels, the ones the phone's Fitness app shows.
//
// Written for Octane. Where the levels are and what has to change with them was found by others, and published:
//   - Daniel210191, pull request 134 to Kerosene: the record (ScriptCharacterPhysique in the story's script memory), how it is
//     found through the story's character map, its fields, the body type, the CurrentLevel statistic and the muscle attribute.
//   - codeApe-7, pull request 160 to Kerosene: each regular strength or cardio level adds 10 to the maximum health or stamina.
//   - Kerosene's research/training/NOTES.md, which writes these up.
// No code of theirs is used.
//
// Game build 1.0.2.1. The story's script memory: its start at image + 0xABCE178, its size at image + 0xABCE1B0 (at most 64 MiB).
// A character map there begins with the address image + 0xABC4750, then its count and capacity; each of its entries is
// {bucket, key, owner}. The owner holds the key at +0x0C, the lead's number at +0x10, a scope at +0x14 and the record's address at
// +0x50; the record starts 8 bytes in. Levels count from 0: the app shows 1.
// The memory is searched for the map only while the Training page or Lock Skills asks for it, a megabyte a frame, and every read and write goes
// through Windows, which says no instead of crashing if the game has just moved things.
#include "features.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#ifdef OCTANE_TEST
bool testArena(uint64_t* start, uint64_t* size, uint64_t* mapType);  // the test's stand-in for the story's script memory
#endif

namespace training {
namespace {

enum Skill { kStrength, kCardio, kFocus, kSkills };
const char* const kSkillNames[kSkills] = {"Strength", "Cardio", "Focus"};
const char* const kLower[kSkills] = {"strength", "cardio", "focus"};
const char* const kWho[2] = {"Jason", "Lucia"};
const char* const kKey[2] = {"jason", "lucia"};
using game::kLeads;
constexpr uint32_t kScope[2] = {0x25350E5C, 0xB3634B85};
constexpr uint32_t kStatLevel = 0x29BF0DEE, kStatSkill[kSkills] = {0xBA36579A, 0x151FA137, 0xE391E9E5};
constexpr int kTopRegular = 3;  // the highest regular level (index); Lucia's strength has one more, her special body
constexpr uint64_t kCharId = 0x0CDE8ACB5D22736Dull, kAttrGet = 0x5BEA2E0B99571F5Aull, kAttrSet = 0xC9441974E6FA0BD7ull;
constexpr int kMuscle = 29, kMaxHealth = 30, kMaxStamina = 31, kReward = 10;

struct Value {
    int32_t level = 0, points = 0, sessions = 0;  // sessions: workouts done within the level (focus has none)
    bool operator==(const Value& v) const { return level == v.level && points == v.points && sessions == v.sessions; }
};
struct Record {
    uint32_t character;
    int32_t body, weight, weightPoints;
    float weightChange;
    Value strength, cardio;
    int32_t focusLevel, focusPoints, stamp;
};
static_assert(sizeof(Value) == 12 && offsetof(Record, body) == 4 && offsetof(Record, strength) == 0x14 &&
              offsetof(Record, cardio) == 0x20 && offsetof(Record, focusLevel) == 0x2C);
struct MapHeader {
    uint64_t type;
    uint32_t count, capacity;
    uint64_t stride, flags, descriptor;
};
struct Entry { uint64_t bucket, key, owner; };
static_assert(sizeof(MapHeader) == 40 && sizeof(Entry) == 24);

struct Arena {
    uint64_t start = 0, size = 0, type = 0;
    bool operator==(const Arena& a) const { return start == a.start && size == a.size && type == a.type; }
    bool holds(uint64_t at, size_t n) const { return at >= start && n <= size && at - start <= size - n; }
};
struct Binding { uint64_t map = 0; uint32_t slot = 0; };

Arena g_arena;
Binding g_bound[2];
uint64_t g_scan = 0;            // how far the search has come
bool g_searching = false, g_searched = false;  // g_searched: a whole search is done
Binding g_found[2];

// Lock Skills: the values as they were when it was switched on, and the health or stamina that went with them.
struct Kept { bool known = false; Value value; int attribute = -1; };
Switch g_lock;
Kept g_kept[2][kSkills];
bool g_twice[2];                // found in two places: not trusted

// ---- the game's memory ----------------------------------------------------------------------------------------------------------
bool read(uint64_t at, void* to, size_t n) {
    SIZE_T got = 0;
    return at >= 0x10000 && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), to, n, &got) && got == n;
}
template <class T> bool load(uint64_t at, T* out) { return g_arena.holds(at, sizeof *out) && read(at, out, sizeof *out); }

// Writes `after` only if the memory still holds `before`.
bool swap(uint64_t at, const void* before, const void* after, size_t n) {
    uint8_t now[16];
    SIZE_T done = 0;
    return n <= sizeof now && g_arena.holds(at, n) && read(at, now, n) && !std::memcmp(now, before, n) &&
           WriteProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(at), after, n, &done) && done == n;
}

// Where the story's script memory is now, as the game says: no more than that.
Arena whereNow() {
    Arena a;
#ifdef OCTANE_TEST
    if (!testArena(&a.start, &a.size, &a.type)) return {};
#else
    if (getGameVersion() != 1794606036) return {};
    const uint64_t image = reinterpret_cast<uint64_t>(getGameBase());
    if (!image || !read(image + 0xABCE178, &a.start, 8) || !read(image + 0xABCE1B0, &a.size, 8)) return {};
    a.type = image + 0xABC4750;
#endif
    return a;
}
bool sameArena() { return g_arena.start && whereNow() == g_arena; }

// The same, checked: all of it there, and the game's own.
Arena liveArena() {
    const Arena a = whereNow();
    if (!a.start || a.size < 4096 || a.size > (64ull << 20) || a.start > UINT64_MAX - a.size) return {};
    for (uint64_t at = a.start; at < a.start + a.size;) {  // all of it the game's own, written to and kept
        MEMORY_BASIC_INFORMATION m{};
        if (!VirtualQuery(reinterpret_cast<const void*>(at), &m, sizeof m) || m.State != MEM_COMMIT ||
            (m.Type != MEM_PRIVATE && m.Type != MEM_MAPPED) || (m.Protect != PAGE_READWRITE && m.Protect != PAGE_WRITECOPY))
            return {};
        const uint64_t next = reinterpret_cast<uint64_t>(m.BaseAddress) + m.RegionSize;
        if (next <= at) return {};
        at = next;
    }
    return a;
}

int highest(int who, Skill s) { return who == 1 && s == kStrength ? kTopRegular + 1 : kTopRegular; }
bool fits(int who, Skill s, const Value& v) {
    return v.level >= 0 && v.level <= highest(who, s) && v.points >= 0 && v.sessions >= 0 && v.sessions <= (s == kFocus ? 0 : 3);
}
Value valueOf(const Record& r, Skill s) {
    return s == kStrength ? r.strength : s == kCardio ? r.cardio : Value{r.focusLevel, r.focusPoints, 0};
}

// The record a binding leads to, checked all the way: false if anything on the way isn't what it should be.
bool resolve(const Binding& b, int who, Record* r, uint64_t* at) {
    MapHeader h;
    Entry e;
    uint8_t owner[0x58];
    uint64_t physique = 0;
    if (!b.map || !load(b.map, &h) || h.type != g_arena.type || h.stride != sizeof(Entry) || b.slot >= h.capacity ||
        h.capacity > 256 || !load(b.map + sizeof h + b.slot * sizeof e, &e) || e.key != kLeads[who] || !load(e.owner, &owner))
        return false;
    uint32_t key, index, scope;
    std::memcpy(&key, owner + 0x0C, 4);
    std::memcpy(&index, owner + 0x10, 4);
    std::memcpy(&scope, owner + 0x14, 4);
    std::memcpy(&physique, owner + 0x50, 8);
    if (key != kLeads[who] || index != uint32_t(who) || scope != kScope[who] || !load(physique + 8, r)) return false;
    *at = physique + 8;
    return r->character == kLeads[who] && fits(who, kStrength, r->strength) && fits(who, kCardio, r->cardio) &&
           r->weight >= 0 && r->weight <= 3 && r->body >= 0 && r->body <= 4 * highest(who, kStrength) + 3 && r->focusLevel >= 0 &&
           r->focusLevel <= kTopRegular && r->focusPoints >= 0;
}

void lookAtMap(uint64_t at) {
    MapHeader h;
    if (!load(at, &h) || h.type != g_arena.type || h.stride != sizeof(Entry) || !h.count || h.count > h.capacity || h.capacity > 256)
        return;
    for (uint32_t i = 0; i < h.capacity; ++i) {
        Entry e;
        if (!load(at + sizeof h + i * sizeof e, &e)) return;
        const int who = e.key == kLeads[0] ? 0 : e.key == kLeads[1] ? 1 : -1;
        Record r;
        uint64_t field = 0, before = 0;
        if (who < 0 || !resolve({at, i}, who, &r, &field)) continue;
        if (g_found[who].map && (!resolve(g_found[who], who, &r, &before) || before != field)) g_twice[who] = true;
        g_found[who] = {at, i};
    }
}

bool ready(int who) {
    Record r;
    uint64_t at;
    return sameArena() && resolve(g_bound[who], who, &r, &at);
}

// A megabyte of the search, once a frame.
void search() {
    static uint64_t s_chunk[0x10000 / 8];
    for (int step = 0; step < 16 && g_scan < g_arena.size; ++step) {
        const size_t n = size_t(std::min<uint64_t>(sizeof s_chunk, g_arena.size - g_scan));
        const uint64_t from = g_arena.start + g_scan;
        if (!read(from, s_chunk, n)) {
            g_searching = false;
            g_arena = {};
            return;
        }
        for (size_t i = 0; i < n / 8; ++i)
            if (s_chunk[i] == g_arena.type) lookAtMap(from + i * 8);
        g_scan += n;
    }
    if (g_scan < g_arena.size) return;
    for (int who = 0; who < 2; ++who) {
        g_bound[who] = g_twice[who] ? Binding{} : g_found[who];
        g_found[who] = {};
        g_twice[who] = false;
    }
    g_searching = false;
    g_searched = true;
    note(format("training: found Jason %d, Lucia %d", int(ready(0)), int(ready(1))));
    menu::refresh();
}

void startSearch() {
    if (g_searching) return;
    g_arena = liveArena();
    g_bound[0] = g_bound[1] = g_found[0] = g_found[1] = {};
    g_twice[0] = g_twice[1] = false;
    g_scan = 0;
    g_searched = false;
    g_searching = g_arena.start != 0;
    if (!g_searching) g_searched = true;
}

bool get(int who, Skill s, Value* v) {
    Record r;
    uint64_t at;
    if (!sameArena() || !resolve(g_bound[who], who, &r, &at)) return false;
    *v = valueOf(r, s);
    return true;
}

// ---- what goes with a level -----------------------------------------------------------------------------------------------------
int characterId(int who) {
    if (!nativeExists(kCharId) || !nativeExists(kAttrGet) || !nativeExists(kAttrSet)) return -1;
    const int id = vh::invoke<int>(kCharId, kLeads[who]);
    return id < 0 ? -1 : id;
}
int attribute(int id, int which) { return vh::invoke<int>(kAttrGet, id, which); }

// On the lead, and on the ped too if you play them: a ped reads its lead's attributes only when it is made.
void setAttribute(int who, int id, int which, int rank) {
    if (attribute(id, which) != rank) vh::invoke<void>(kAttrSet, id, which, rank);
    if (game::lead() != who) return;
    const Ped me = game::me();
    if (me.valid() && ATTRIBUTE::GET_ATTRIBUTE_RANK(me, which) != rank) ATTRIBUTE::SET_ATTRIBUTE_BASE_RANK(me, which, rank);
}

void statistic(int who, Skill s, int level) {
    alignas(16) uint32_t id[4] = {kStatLevel, kStatSkill[s], kScope[who], ~0u};
    alignas(16) int64_t old = -1;
    const Any key = reinterpret_cast<Any>(id);
    if (STATS::STAT_ID_IS_VALID(key) && STATS::STAT_ID_GET_INT(key, reinterpret_cast<Any>(&old)) && int(old) != level)
        STATS::STAT_ID_SET_INT(key, level);
}

// The look of the muscles, and the reward the game gives for a level when it is trained: written here, the level skips both.
void alongside(int who, Skill s, int from, int to) {
    if (s == kFocus) return;
    const int id = characterId(who);
    if (id < 0) return;
    if (s == kStrength) {
        static const int kLook[2][5] = {{40, 60, 80, 100, 100}, {40, 60, 80, 90, 100}};
        const int old = attribute(id, kMuscle);
        if (old >= 0 && old <= 100) setAttribute(who, id, kMuscle, kLook[who][to]);
    }
    const int steps = std::min(to, kTopRegular) - std::min(from, kTopRegular);  // Lucia's special body is no reward
    const int which = s == kStrength ? kMaxHealth : kMaxStamina, old = attribute(id, which);
    if (!steps || old < 1 || old > 1000) return;
    const int now = std::clamp(old + steps * kReward, 1, 1000);
    setAttribute(who, id, which, now);
    note(format("training: %s's %s %d -> %d", kWho[who], s == kStrength ? "max health" : "max stamina", old, now));
}

// ---- the levels from before the first change ---------------------------------------------------------------------------------
struct Before { bool kept = false; Value value; };
Before g_before[2][kSkills];
bool g_beforeRead = false;

std::filesystem::path beforeFile() { return std::filesystem::path(hook::home() + L"training_before.txt"); }

void readBefore() {
    if (g_beforeRead) return;
    g_beforeRead = true;
    std::ifstream in(beforeFile(), std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        std::istringstream words(line);
        std::string who, skill;
        Value v;
        if (!(words >> who >> skill >> v.level >> v.points >> v.sessions)) continue;
        for (int w = 0; w < 2; ++w)
            for (int s = 0; s < kSkills; ++s)
                if (who == kKey[w] && skill == kLower[s] && fits(w, Skill(s), v)) g_before[w][s] = {true, v};
    }
}

void writeBefore() {
    bool any = false;
    for (auto& who : g_before)
        for (auto& b : who) any |= b.kept;
    std::error_code ignored;
    if (!any) {
        std::filesystem::remove(beforeFile(), ignored);
        return;
    }
    std::ofstream out(beforeFile(), std::ios::binary | std::ios::trunc);
    out << "# Jason's and Lucia's training from before Octane first changed it: who skill level points workouts\n";
    for (int w = 0; w < 2; ++w)
        for (int s = 0; s < kSkills; ++s)
            if (g_before[w][s].kept)
                out << format("%s %s %d %d %d\n", kKey[w], kLower[s], g_before[w][s].value.level, g_before[w][s].value.points,
                              g_before[w][s].value.sessions);
    out.close();
    if (!out) say("Couldn't save training_before.txt");
}

// ---- changing a level -----------------------------------------------------------------------------------------------------------
bool put(int who, Skill s, const Value& want, bool quiet = false) {
    Record r;
    uint64_t at;
    if (!fits(who, s, want) || !sameArena() || !resolve(g_bound[who], who, &r, &at)) return false;
    const Value old = valueOf(r, s);
    if (old == want) return true;
    const uint64_t field = at + (s == kStrength ? offsetof(Record, strength) : s == kCardio ? offsetof(Record, cardio) : offsetof(Record, focusLevel));
    const size_t n = s == kFocus ? 8 : sizeof(Value);
    if (!swap(field, &old, &want, n)) return false;
    if (s == kStrength) {  // four strength grades by four weights; Lucia's special body is type 16 at any weight
        const int32_t body = std::min(16, 4 * want.level + r.weight);
        if (body != r.body && !swap(at + offsetof(Record, body), &r.body, &body, 4)) {
            swap(field, &want, &old, n);
            return false;
        }
    }
    if (old.level != want.level) {
        statistic(who, s, want.level);
        alongside(who, s, old.level, want.level);
    }
    g_kept[who][s] = {};  // a lock keeps the new one
    if (!quiet) note(format("training: %s's %s %d/%d/%d -> %d/%d/%d", kWho[who], kLower[s], old.level, old.points, old.sessions, want.level,
                want.points, want.sessions));
    return true;
}

// A new level starts with no points and no workouts done.
bool setLevel(int who, Skill s, int level) {
    Value now;
    if (!get(who, s, &now)) return false;
    if (now.level == level) return true;
    readBefore();
    if (!g_before[who][s].kept) {
        g_before[who][s] = {true, now};
        writeBefore();
    }
    return put(who, s, Value{level, 0, 0});
}

std::string levelText(int who, Skill s, int level) {
    if (who == 1 && s == kStrength && level > kTopRegular) return "5, her special body";
    return format("%d of %d", level + 1, kTopRegular + 1);
}

void lost() {
    say("The training levels have moved: looking for them again");
    startSearch();
    menu::refresh();
}

void turn(int who, Skill s, int dir) {
    Value now;
    if (!get(who, s, &now)) return lost();
    const int level = std::clamp(now.level + dir, 0, highest(who, s));
    if (level == now.level) return;
    if (!setLevel(who, s, level)) return lost();
    say(format("%s's %s: %s", kWho[who], kLower[s], levelText(who, s, level).c_str()));
}

void maxOut(int who) {
    for (int s = 0; s < kSkills; ++s) {
        Value now;
        if (!get(who, Skill(s), &now)) return lost();
        if (now.level < kTopRegular && !setLevel(who, Skill(s), kTopRegular)) return lost();
    }
    say(format("%s's training is at the top", kWho[who]));
}

void backToBefore() {
    readBefore();
    int put_back = 0, missed = 0;
    for (int w = 0; w < 2; ++w)
        for (int s = 0; s < kSkills; ++s) {
            if (!g_before[w][s].kept) continue;
            if (put(w, Skill(s), g_before[w][s].value)) {
                g_before[w][s].kept = false;
                ++put_back;
            } else {
                ++missed;
            }
        }
    writeBefore();
    if (missed) say("Load the story first: some levels couldn't be put back");
    else say(put_back ? "The training levels are back as they were" : "Nothing was changed here");
}

// ---- Lock Skills ----------------------------------------------------------------------------------------------------------------
// It must never carry one save's levels into another. A save that is loaded stops the frames, moves the records, or changes many levels at
// once: after any of these the values are taken as they are, for some seconds, before the lock holds them again.
constexpr double kSettle = 10;
double g_settled = 0;           // from when it holds them

int reward(int who, Skill s) {
    const int id = s == kFocus ? -1 : characterId(who);
    return id < 0 ? -1 : attribute(id, s == kStrength ? kMaxHealth : kMaxStamina);
}

void keepSkills(double now) {
    Value is[2][kSkills];
    bool there[2];
    int moved = 0;
    for (int w = 0; w < 2; ++w) {
        there[w] = true;
        for (int s = 0; s < kSkills; ++s) {
            there[w] = there[w] && get(w, Skill(s), &is[w][s]);
            moved += there[w] && g_kept[w][s].known && g_kept[w][s].value.level != is[w][s].level;
        }
    }
    if (moved >= 3) {
        note(format("training: %d levels changed at once, a save was loaded: the lock takes them as they are", moved));
        g_settled = now + kSettle;
    }
    for (int w = 0; w < 2; ++w) {
        for (int s = 0; there[w] && s < kSkills; ++s) {
            Kept& k = g_kept[w][s];
            if (!k.known || now < g_settled || k.value == is[w][s]) {
                k = {true, is[w][s], reward(w, Skill(s))};
                continue;
            }
            const Kept was = k;
            const bool level = was.value.level != is[w][s].level;
            if (!put(w, Skill(s), was.value, !level)) continue;
            const int id = characterId(w);  // the game may have given or taken the level's health already, or not
            if (level && id >= 0 && was.attribute > 0) setAttribute(w, id, s == kStrength ? kMaxHealth : kMaxStamina, was.attribute);
            k = was;
            static bool s_told = false;
            if (!s_told) note(format("training: the lock put %s's %s back", kWho[w], kLower[s]));
            s_told = true;
        }
    }
}

void lockTick(double now) {
    static double s_last = 0, s_look = 0;
    static Timer timer{0.5};
    const bool stopped = now > s_last + 2;  // a loading screen, or the pause menu
    s_last = now;
    const Change change = g_lock.step();
    if (change != Change::None) for (auto& who : g_kept) for (Kept& k : who) k = {};
    if (!g_lock.on) return;
    if (stopped) g_settled = now + kSettle;
    if (change == Change::On && (ready(0) || ready(1))) {  // switched on in the menu: it holds from now
        g_settled = 0;
        say("Training skills locked");
    }
    if (g_searching || !timer.due(now)) return;
    if (ready(0) || ready(1)) return keepSkills(now);
    g_settled = now + kSettle;
    if (now < s_look) return;
    s_look = now + 20;
    startSearch();
}

menu::Page g_page;

}  // namespace

menu::Page* page() {
    g_page.title = "Training";
    g_page.news = {"training", "skills_lock"};
    g_page.hidden = true;  // filling it starts the look for the levels
    g_page.fill = [](menu::Page& p) {
        if (!g_searching && !ready(0) && !ready(1) && !g_searched) startSearch();
        if (g_searching) {
            p.text("Looking for their levels...");
            return;
        }
        g_searched = false;  // next time the page is shown, a lead that wasn't found is looked for again
        if (!ready(0) && !ready(1)) {
            p.text("Their levels aren't there yet.");
            p.text("Load a story save first.");
            p.button("Look Again", "Searches the story's memory for Jason's and Lucia's levels.", [] {
                startSearch();
                menu::refresh();
            });
            return;
        }
        p.toggle("Lock Skills", &g_lock.on, "Keeps these levels as they are now: training doesn't raise them, and time doesn't lower them. "
                 "You can still change them here.").fresh = "skills_lock";
        for (int who = 0; who < 2; ++who) {
            p.heading(kWho[who]);
            if (!ready(who)) {
                p.text(format("%s's levels weren't found.", kWho[who]));
                continue;
            }
            for (int s = 0; s < kSkills; ++s) {
                const Skill skill = Skill(s);
                menu::Row& row = p.button(kSkillNames[s],
                                          s == kStrength  ? "Left and Right change the level. Their body changes once you save and load the save."
                                          : s == kCardio ? "Left and Right change the level. Each level adds to their stamina."
                                                         : "Left and Right change the level.",
                                          [] {});
                row.turn = [who, skill](int dir) { turn(who, skill, dir); };
                row.value = [who, skill] {
                    Value v;
                    return get(who, skill, &v) ? levelText(who, skill, v.level) : std::string("-");
                };
                if (who == 0 && s == 0) row.fresh = "training";
            }
            p.button("Max Out", format("Strength, cardio and focus at level 4 for %s.", kWho[who]), [who] { maxOut(who); });
        }
        p.heading("Undo");
        p.button("Back To Before", "Every level as it was before Octane first changed it, kept in training_before.txt.", backToBefore);
        p.text("The game keeps the levels when it saves.");
    };
    return &g_page;
}

void start() { config::bind("training.lock_skills", &g_lock.on); }

void tick(double now) {
    lockTick(now);
    if (!g_searching) return;
    if (!menu::isOpen() && !g_lock.on) {  // nobody is looking: it starts again when the page is shown
        g_searching = false;
        return;
    }
    if (!(whereNow() == g_arena)) {
        startSearch();
        return;
    }
    search();
}

}  // namespace training
