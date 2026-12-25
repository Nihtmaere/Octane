// Octane - Attachments and Suppressor: the parts of the gun in your hands, with the game's own calls for a weapon that is out. The gun in
// your bag isn't changed, so nothing of it is in the save. Octane remembers what you chose and puts it on whenever that gun comes out.
#include "attach_logic.h"
#include "features.h"

#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace attach {
namespace {

using logic::Build;
using logic::part;
using logic::slot;

struct Held { const Gun* gun = nullptr; Entity object = {}; };

struct Wish {
    Build base = {}, want = {};  // as the game had it, and as you chose it
    int tries = 0;
    double since = 0, came = 0;  // when it became as asked, when the gun came out
    bool told = false;           // that it is as asked
    Entity object = {};
};
std::map<uint32_t, Wish> g_wishes;
bool g_read = false, g_wasQuiet = false;
int g_lastSlot = 0;
Timer g_step{0.25};

Held inHand() {
    const Ped me = game::me();
    const uint32_t key = weapons::held(me);
    Held h;
    h.gun = key ? logic::find(key) : nullptr;
    for (int hand = 0; h.gun && !h.object.valid() && hand < 2; ++hand) h.object = vh::invoke<Entity>(0x650F4A03C4C6F56Cull, me, hand);
    if (!h.object.valid()) h.gun = nullptr;
    return h;
}

bool has(const Entity& object, uint32_t key) { return vh::invoke<BOOL>(0x0BBE7D0D80981DB3ull, object, uint64_t(key)) != FALSE; }
bool silenced() { return vh::invoke<BOOL>(0x272EFAD142263DCAull, game::me()) != FALSE; }

// The game takes a script's list of parts: how many, how far apart, and the parts from 0x28 on.
constexpr uint64_t kPut = 0x7EB4D8252084C7E1ull, kTake = 0x6F96CA1470CDD36Dull;
void ask(uint64_t what, const Entity& object, const std::vector<uint32_t>& keys) {
    struct alignas(16) List { uint64_t head; uint32_t count, a, apart, b; uint64_t c[2]; uint32_t keys[26]; };  // 26: a whole number of 16s
    static_assert(offsetof(List, count) == 0x08 && offsetof(List, apart) == 0x10 && offsetof(List, keys) == 0x28 && sizeof(List) == 0x90, "the game's layout");
    List list = {};
    list.apart = sizeof(uint32_t);
    for (const uint32_t key : keys) if (list.count < 24) list.keys[list.count++] = key;  // its own list holds 40
    if (list.count) vh::invoke<BOOL>(what, object, reinterpret_cast<uint64_t>(&list));
}

// What is on the gun.
Build look(const Held& h) {
    Build b;
    b.fill(-1);
    for (int s = 0; s < h.gun->count; ++s)
        for (int i = 0; i < slot(*h.gun, s).count && b[size_t(s)] < 0; ++i) if (has(h.object, part(*h.gun, s, i).key)) b[size_t(s)] = i;
    return b;
}

const char* name(const Gun& g, int s, int i) { return i < 0 ? "None" : *part(g, s, i).name ? part(g, s, i).name : "Special"; }

std::string all(const Gun& g, const Build& b) {
    std::string out;
    for (int s = 0; s < g.count; ++s) if (b[size_t(s)] >= 0) out += format("%s%s %s", out.empty() ? "" : ", ", kSlotNames[slot(g, s).kind], name(g, s, b[size_t(s)]));
    return out.empty() ? "nothing" : out;
}

// ---- attachments.txt ---------------------------------------------------------------------------------------------------------
std::filesystem::path file() { return std::filesystem::path(hook::home() + L"attachments.txt"); }

uint32_t keyOf(const Gun& g, int s, int i) { return i < 0 ? 0 : part(g, s, i).key; }
int numberOf(const Gun& g, int s, uint32_t key) {
    for (int i = 0; key && i < slot(g, s).count; ++i) if (part(g, s, i).key == key) return i;
    return -1;
}

void read() {
    if (g_read) return;
    g_read = true;
    std::ifstream in(file(), std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        std::istringstream cells(line);
        uint32_t key = 0;
        if (line.empty() || line[0] == '#' || !(cells >> std::hex >> key)) continue;
        const Gun* g = logic::find(key);
        if (!g) continue;
        Wish w;
        w.base.fill(-1);
        w.want.fill(-1);
        bool whole = true;
        for (int s = 0; s < g->count; ++s) {
            uint32_t base = 0, want = 0;
            char colon = 0;
            whole = whole && (cells >> std::hex >> base >> colon >> want);
            w.base[size_t(s)] = numberOf(*g, s, base);
            w.want[size_t(s)] = numberOf(*g, s, want);
            whole = whole && (!want || w.want[size_t(s)] >= 0);
        }
        w.told = true;
        if (whole) g_wishes[key] = w;
    }
    note(format("attachments: %d guns", int(g_wishes.size())));
}

void write() {
    std::string out = "# Octane's attachments: a gun, then for each of its slots the part the game had on it and the one you chose\n";
    for (const auto& [key, w] : g_wishes) {
        const Gun& g = *logic::find(key);
        out += format("%08X", key);
        for (int s = 0; s < g.count; ++s) out += format(" %08X:%08X", keyOf(g, s, w.base[size_t(s)]), keyOf(g, s, w.want[size_t(s)]));
        out += "\n";
    }
    if (!keep(file().wstring(), out)) say("Couldn't save attachments.txt");
}

// ---- choosing ----------------------------------------------------------------------------------------------------------------
Build now(const Held& h) {
    const auto w = g_wishes.find(h.gun->key);
    return w == g_wishes.end() ? look(h) : w->second.want;
}

void choose(const Held& h, int s, int i) {
    const Gun& g = *h.gun;
    const Build before = now(h);
    Build b = before;
    b[size_t(s)] = i;
    if (!logic::settle(g, b, s)) return say(std::string(name(g, s, i)) + " doesn't fit with the other parts");
    std::string also;
    for (int k = 0; k < g.count; ++k)
        if (k != s && b[size_t(k)] != before[size_t(k)]) also += format("%s%s: %s", also.empty() ? "" : ", ", kSlotNames[slot(g, k).kind], name(g, k, b[size_t(k)]));
    if (!also.empty()) say("Also changed - " + also);
    const auto known = g_wishes.find(g.key);
    Wish w;
    w.base = known == g_wishes.end() ? before : known->second.base;
    w.want = b;
    w.object = h.object;
    g_wasQuiet = silenced();
    g_lastSlot = s;
    g_wishes[g.key] = w;
    note(format("attachments: gun %08X, %s: %s%s%s", g.key, kSlotNames[slot(g, s).kind], name(g, s, i), also.empty() ? "" : "; also ", also.c_str()));
    write();
}

// The next of these after the one that is on it.
int next(const std::vector<int>& of, int is, int by) {
    const int n = int(of.size());
    int at = by > 0 ? -1 : 0;
    for (int k = 0; k < n; ++k) if (of[size_t(k)] == is) at = k;
    return of[size_t((at + by + n) % n)];
}

void turn(const Gun* gun, int s, int by) {
    const Held h = inHand();
    if (h.gun != gun) return say("Take the same gun in your hands");
    choose(h, s, next(logic::choices(*gun, s), now(h)[size_t(s)], by));
}

void turnQuiet(int by) {
    const Held h = inHand();
    const int s = h.gun ? logic::quietSlot(*h.gun) : -1;
    if (s < 0) return say(weapons::held(game::me()) ? "This weapon takes no suppressor" : "Take a gun in your hands first");
    const Gun& g = *h.gun;
    const auto w = g_wishes.find(g.key);
    const int is = now(h)[size_t(s)], had = w == g_wishes.end() ? is : w->second.base[size_t(s)];
    std::vector<int> of = {had >= 0 && logic::quiet(part(g, s, had)) ? logic::standard(g, s) : had};
    for (int i = 0; i < slot(g, s).count; ++i) if (logic::quiet(part(g, s, i))) of.push_back(i);
    if (is >= 0 && !logic::quiet(part(g, s, is))) of[0] = is;  // a muzzle brake you chose stays when you go round
    choose(h, s, next(of, is, by));
}

std::string quietValue() {
    const Held h = inHand();
    const int s = h.gun ? logic::quietSlot(*h.gun) : -1;
    if (s < 0) return "-";
    const int is = now(h)[size_t(s)];
    if (is < 0 || !logic::quiet(part(*h.gun, s, is))) return "None";
    const std::string full = part(*h.gun, s, is).name;
    const size_t end = full.find(" Suppressor");
    return end == std::string::npos ? "On" : full.substr(0, end);
}

void putBack() {
    const Held h = inHand();
    const auto w = h.gun ? g_wishes.find(h.gun->key) : g_wishes.end();
    if (w == g_wishes.end()) return say("Nothing was changed on this gun");
    w->second.want = w->second.base;
    w->second.tries = 0;
    w->second.told = false;
    w->second.since = 0;
    note(format("attachments: gun %08X as it was: %s", h.gun->key, all(*h.gun, w->second.base).c_str()));
    say("The gun is as it was");
    write();
}

// ---- on the gun --------------------------------------------------------------------------------------------------------------
void step(const Held& h, Wish& w, double time) {
    const Gun& g = *h.gun;
    if (w.object != h.object) {
        w.object = h.object;
        w.came = time;
        w.tries = 0;
        w.since = 0;
    }
    if (w.came) {
        if (time < w.came + 0.5) return;  // its own parts may still be on their way
        w.came = 0;
        const Build is = look(h);
        note(format("attachments: gun %08X came out with %s", g.key, all(g, is).c_str()));
        for (int s = 0; s < g.count; ++s) {  // a gun shop changed it: the newest choice counts
            const size_t k = size_t(s);
            if (is[k] < 0 || is[k] == w.base[k] || is[k] == w.want[k]) continue;
            w.base[k] = w.want[k] = is[k];
            logic::settle(g, w.want, s);
            write();
        }
    }
    std::vector<uint32_t> wrong, missing;
    for (int s = 0; s < g.count; ++s) {
        for (int i = 0; i < slot(g, s).count; ++i) {
            const bool on = has(h.object, part(g, s, i).key), wanted = w.want[size_t(s)] == i;
            if (on != wanted) (on ? wrong : missing).push_back(part(g, s, i).key);
        }
    }
    if (wrong.empty() && missing.empty()) {
        w.tries = 0;
        if (!w.since) w.since = time;
        if (w.told || time < w.since + 0.7) return;  // the game takes a moment to load a part
        w.told = true;
        const bool quiet = silenced();
        note(format("attachments: gun %08X has %s; silenced %d", g.key, all(g, w.want).c_str(), quiet));
        if (quiet != g_wasQuiet) say(quiet ? "Suppressor on" : "Suppressor off");
        g_wasQuiet = quiet;
        return;
    }
    w.since = 0;
    if (w.tries > 14) return;
    if (++w.tries > 14) {
        note(format("attachments: gun %08X stays as it is: %s; %d too many, %d missing", g.key, all(g, look(h)).c_str(), int(wrong.size()), int(missing.size())));
        if (w.told) return say("The game didn't put every attachment back");
        say(std::string("The game didn't change the ") + kSlotNames[slot(g, g_lastSlot < g.count ? g_lastSlot : 0).kind]);
        w.want = look(h);  // what the game refused isn't asked again each time the gun comes out
        for (int s = 0; s < g.count; ++s) if (w.want[size_t(s)] < 0 && logic::standard(g, s) >= 0) w.want[size_t(s)] = w.base[size_t(s)];
        w.told = true;
        w.tries = 0;
        return write();
    }
    // The new part first, so that no gun is ever without a barrel. If the old one keeps it off, that goes first.
    if (!missing.empty() && (w.tries % 3 || wrong.empty())) ask(kPut, h.object, missing);
    else ask(kTake, h.object, wrong);
}

const char* helpFor(const char* kind) {
    const std::string k = kind;
    return k == "Magazine" ? "How many rounds go in before you reload."
         : k == "Muzzle" ? "Suppressors, brakes and compensators."
         : k == "Optic" ? "What you aim through."
         : k == "Light / Laser" ? "What it needs to hold on is put on with it."
         : k == "Foregrip" ? "What it needs to hold on is put on with it." : "";
}

const Gun* g_shown = nullptr;

void fill(menu::Page& p) {
    const Held h = inHand();
    g_shown = h.gun;
    if (!h.gun) return void(p.text(weapons::held(game::me()) ? "This weapon takes no attachments" : "Take a gun in your hands first"));
    const Gun* g = h.gun;
    for (int s = 0; s < g->count; ++s) {
        if (logic::choices(*g, s).size() < 2) continue;
        const char* kind = kSlotNames[slot(*g, s).kind];
        menu::Row& r = p.button(kind, helpFor(kind), [g, s] { turn(g, s, 1); });
        r.turn = [g, s](int by) { turn(g, s, by); };
        r.value = [g, s] {
            static Build s_seen = {};  // a hundred questions to the game: not on every frame for every row
            static double s_until = 0;
            const Held in = inHand();
            if (in.gun != g) return std::string("-");
            const auto w = g_wishes.find(g->key);
            if (w != g_wishes.end()) return std::string(name(*g, s, w->second.want[size_t(s)]));
            if (seconds() >= s_until || s_until > seconds() + 1) {
                s_seen = look(in);
                s_until = seconds() + 0.25;
            }
            return std::string(name(*g, s, s_seen[size_t(s)]));
        };
    }
    p.button("Put Back as It Was", "The parts this gun had before you changed any.", putBack);
}

}  // namespace

void rows(menu::Page& page) {
    static menu::Page s_page;
    s_page.title = "Attachments";
    s_page.fill = fill;
    menu::Row& r = page.button("Suppressor", "Puts one on the gun in your hands, or takes it off. Octane remembers it for this gun.", [] { turnQuiet(1); });
    r.turn = turnQuiet;
    r.value = quietValue;
    r.fresh = "suppressor";
    page.open("Attachments", &s_page, "Scopes, magazines, grips, stocks and more for the gun in your hands. Octane remembers them.").fresh = "attachments";
}

void tick(double time) {
    if (!g_step.due(time)) return;
    read();
    const Held h = inHand();
    if (h.gun != g_shown) {  // another gun: the page shows its slots
        g_shown = h.gun;
        menu::refresh();
    }
    const auto w = h.gun ? g_wishes.find(h.gun->key) : g_wishes.end();
    if (w != g_wishes.end()) step(h, w->second, time);
}

}  // namespace attach
