// Octane - Weapons: one at a time, as you would pick them up. A character has room for 2 long guns, 2 handguns and 1 melee weapon;
// when that is full, the one of the same kind you have had the longest makes way.
#include "features.h"
#include "arms.h"

#include <algorithm>
#include <iterator>
#include <vector>

namespace weapons {
namespace {

constexpr int kRackCount = int(sizeof kRacks / sizeof *kRacks);
constexpr uint32_t kReason = 0x8F86DE4F;  // the game's own reason for taking a weapon away

bool carries(const Ped& me, uint32_t key) { return WEAPON::IS_PED_CARRYING_WEAPON(me, key) != FALSE; }

bool arrives(const Ped& me, uint32_t key) {
    for (int i = 0; i < 30; ++i) {
        if (carries(me, key)) return true;
        WAIT(0);
    }
    return false;
}

int room(Carry kind) { return kind == Carry::Melee ? 1 : 2; }

bool isIn(const std::vector<uint32_t>& list, uint32_t key) { return std::find(list.begin(), list.end(), key) != list.end(); }

// Some SMGs go in a handgun's place. The list doesn't say which, so each one is remembered when it is seen there.
std::vector<uint32_t> g_holstered = {0x241C85A2};  // the Wortham W-10
Carry kindOf(uint32_t key, Carry listed) { return listed == Carry::LongGun && isIn(g_holstered, key) ? Carry::Handgun : listed; }

// The weapons of that kind you carry now.
std::vector<const Weapon*> carried(const Ped& me, Carry kind) {
    std::vector<const Weapon*> out;
    for (const Rack& rack : kRacks)
        for (int i = 0; (rack.carry == kind || rack.carry == Carry::LongGun) && i < rack.count; ++i)
            if (kindOf(rack.weapons[i].key, rack.carry) == kind && carries(me, rack.weapons[i].key)) out.push_back(&rack.weapons[i]);
    return out;
}

std::vector<uint32_t> g_given;  // what this page gave you, the newest last
std::vector<uint32_t> g_stuck;  // what the game doesn't let go: it stays with you, but not in a place where a gun goes

// What you have had the longest comes first: what you already had, then what this page gave you.
void byAge(std::vector<const Weapon*>& list) {
    const auto age = [](const Weapon* w) {
        const auto at = std::find(g_given.begin(), g_given.end(), w->key);
        return at == g_given.end() ? -1 : int(at - g_given.begin());
    };
    std::stable_sort(list.begin(), list.end(), [&age](const Weapon* a, const Weapon* b) { return age(a) < age(b); });
}

// A weapon in its place on the body, with the number the game gave it.
struct Worn { const Weapon* weapon; uint64_t number[2]; };

// Which of these weapons is in that place. Both natives count them alike: 0 and 1 the hands, 2 and 3 the handguns, 9 and 10 the long guns.
const Weapon* inPlace(const Ped& me, int place, BOOL pending, const std::vector<const Weapon*>& of) {
    uint64_t what[2] = {0, 0};  // whole cells: the game may write more than the key
    if (!vh::invoke<BOOL>(0x465FE2ABC5781BB4ull, me, reinterpret_cast<uint64_t>(what), place, pending)) return nullptr;
    for (const Weapon* w : of) if (w->key == uint32_t(what[0])) return w;
    return nullptr;
}

// What fills the places for that kind.
std::vector<Worn> worn(const Ped& me, Carry kind) {
    std::vector<Worn> out;
    auto of = carried(me, kind);
    for (const BOOL pending : {FALSE, TRUE})
        for (const int place : {2, 3})
            if (const Weapon* w = kind == Carry::LongGun ? inPlace(me, place, pending, of) : nullptr) {
                g_holstered.push_back(w->key);
                of.erase(std::find(of.begin(), of.end(), w));
            }
    for (const BOOL pending : {FALSE, TRUE})
        for (const int place : {9, 10, 2, 3, 0, 1}) {
            const Weapon* w = inPlace(me, place, pending, of);
            if (!w || std::any_of(out.begin(), out.end(), [w](const Worn& o) { return o.weapon == w; })) continue;
            alignas(16) uint64_t number[4] = {0, 0, 0, 0};
            if (!vh::invoke<BOOL>(0xA71ADD9A96D61DDEull, me, reinterpret_cast<uint64_t>(number), place, pending) || !number[0]) continue;
            out.push_back({w, {number[0], number[1]}});
        }
    return out;
}

bool leaves(const Ped& me, uint32_t key) {
    for (int i = 0; i < 30; ++i) {
        if (!carries(me, key)) return true;
        WAIT(0);
    }
    return false;
}

// Takes one carried weapon of that kind away, the newest first: removed, not dropped.
void takeOne(const Ped& me, Carry kind) {
    const size_t had = carried(me, kind).size();
    vh::invoke<void>(0xEA2BB98924C11E6Cull, me, int(kind), uint64_t(kReason));
    for (int i = 0; i < 20 && (!had || carried(me, kind).size() == had); ++i) WAIT(0);
}

// Takes the one you have had the longest away and nothing else, by its number. Null: the game let none of them go.
const Weapon* takeOldest(const Ped& me, const std::vector<Worn>& on) {
    std::vector<const Weapon*> list;
    for (const Worn& o : on) list.push_back(o.weapon);
    byAge(list);
    for (const Weapon* w : list) {
        if (isIn(g_stuck, w->key)) continue;
        for (const Worn& o : on) {
            if (o.weapon != w) continue;
            alignas(16) uint64_t number[4] = {o.number[0], o.number[1], 0, 0};
            vh::invoke<int>(0x6E7EEB7AAE3C48EAull, me, reinterpret_cast<uint64_t>(number), uint64_t(kReason));
        }
        if (leaves(me, w->key)) return w;
        g_stuck.push_back(w->key);
    }
    return nullptr;
}

// The same for when the places say nothing: the newest go until the oldest is gone, then you get them back.
const Weapon* takeInTurn(const Ped& me, Carry kind) {
    auto before = carried(me, kind);
    before.erase(std::remove_if(before.begin(), before.end(), [](const Weapon* w) { return isIn(g_stuck, w->key); }), before.end());
    if (int(before.size()) < room(kind)) return nullptr;
    byAge(before);
    const Weapon* gone = before.front();
    for (size_t i = 0; i < before.size() && carries(me, gone->key); ++i) takeOne(me, kind);
    for (const Weapon* b : before)
        if (b != gone && !carries(me, b->key) && hook::giveWeapon(me, b->key)) arrives(me, b->key);
    if (!carries(me, gone->key)) return gone;
    g_stuck.push_back(gone->key);
    return takeInTurn(me, kind);  // it doesn't count any more: the next oldest, if one has to go at all
}

std::string names(const std::vector<Worn>& on) {
    std::string out;
    for (const Worn& o : on) out += (out.empty() ? "" : ", ") + std::string(o.weapon->name);
    return out.empty() ? "nothing" : out;
}

struct Swap { bool accepted, got; const Weapon* gone; const char* how; std::string before; };

Swap put(const Ped& me, const Weapon& w, Carry kind) {
    Swap s = {false, false, nullptr, "", "nothing"};
    if (kind != Carry::Free) {
        const auto on = worn(me, kind);
        const bool full = int(on.size()) >= room(kind);
        s.before = names(on);
        if (full) {
            s.gone = takeOldest(me, on);
            s.how = " by its number";
        }
        if (!s.gone && (on.empty() || full)) {
            s.gone = takeInTurn(me, kind);
            s.how = " in turn";
        }
    }
    s.accepted = hook::giveWeapon(me, w.key);  // the game says yes even when there is no room
    s.got = s.accepted && arrives(me, w.key);
    if (!s.got && s.gone) {  // you keep what you had
        hook::giveWeapon(me, s.gone->key);
        s.gone = nullptr;
    }
    return s;
}

void give(const Weapon& w, Carry listed) {
    const Ped me = game::me();
    const Carry kind = kindOf(w.key, listed);
    const bool had = carries(me, w.key);
    const bool unsure = kind == Carry::LongGun && &w >= std::begin(kW2) && &w < std::end(kW2);  // an SMG not seen in its place yet
    g_stuck.erase(std::remove_if(g_stuck.begin(), g_stuck.end(), [&me](uint32_t key) { return !carries(me, key); }), g_stuck.end());
    Swap s = {true, had, nullptr, "", "not looked at"};
    if (!had && unsure) {  // it may fit as it is
        s.accepted = hook::giveWeapon(me, w.key);
        s.got = s.accepted && arrives(me, w.key);
    }
    if (!s.got && s.accepted) s = put(me, w, kind);
    if (!s.got && s.accepted && unsure) s = put(me, w, Carry::Handgun);
    const bool got = s.got, accepted = s.accepted;
    const Weapon* gone = s.gone;
    const bool owned = got || WEAPON::HAS_PED_GOT_WEAPON(me, w.key, 0, FALSE);
    note(format("weapon %s: %s, %s made way%s; worn before: %s", w.name,
                had ? "already there" : got ? "given" : owned ? "owned but not carried" : accepted ? "no room" : "refused",
                gone ? gone->name : "nothing", gone ? s.how : "", s.before.c_str()));
    if (got && !had) {
        g_given.erase(std::remove(g_given.begin(), g_given.end(), w.key), g_given.end());
        g_given.push_back(w.key);
    }
    if (!owned) return say(accepted ? std::string("No room for the ") + w.name + ": remove a weapon first"
                                    : std::string("The game refused the ") + w.name);
    WEAPON::SET_CURRENT_PED_WEAPON(me, w.key, TRUE, 0, FALSE, FALSE, 0);
    say(std::string(had ? "You already carry the " : "You got the ") + w.name);
}

// The game's own refill fills the magazine, the spare bullets are in your bag.
void refill() {
    const Ped me = game::me();
    const bool magazine = WEAPON::_REFILL_AMMO_IN_CURRENT_PED_WEAPON(me) != FALSE;
    say(fillSpare(me) || magazine ? "Refilled" : "Take a gun in your hands first");
}

// The weapon in your hands, also one the list doesn't have.
uint32_t inHands(const Ped& me) {
    for (const int place : {0, 1}) {
        uint64_t what[2] = {0, 0};
        if (vh::invoke<BOOL>(0x465FE2ABC5781BB4ull, me, reinterpret_cast<uint64_t>(what), place, FALSE) && uint32_t(what[0])) return uint32_t(what[0]);
    }
    return 0;
}

void removeCarried() {
    later::run([] {
        const Ped me = game::me();
        for (Carry kind : {Carry::LongGun, Carry::LongGun, Carry::Handgun, Carry::Handgun, Carry::Melee}) takeOne(me, kind);
        say("Your guns and melee weapon are gone");
    });
}

menu::Page g_pages[kRackCount];

}  // namespace

uint32_t held(const Ped& me) { return inHands(me); }

// The game keeps spare bullets by kind, not by gun, and says how many of a kind you can have.
bool fillSpare(const Ped& me) {
    static uint32_t s_gun = 0;
    static int s_had = -1, s_tries = 0;
    const uint32_t gun = inHands(me);
    const Hash kind = gun ? WEAPON::GET_PED_AMMO_TYPE_FROM_WEAPON(me, gun) : Hash(0);
    if (!kind) return false;
    uint64_t most[2] = {0, 0};  // whole cells: the game may write more than the number
    if (!vh::invoke<BOOL>(0x85DF36CC23E9EDD3ull, me, reinterpret_cast<uint64_t>(most), gun)) return false;
    const int full = int(uint32_t(most[0])), had = WEAPON::GET_PED_AMMO_BY_TYPE(me, kind);
    if (full <= 0) return false;
    if (gun != s_gun) {
        note(format("ammo: weapon %08X, kind %08X, %d of %d", gun, uint32_t(kind), had, full));
        s_tries = 0;
        s_had = -1;
    }
    s_gun = gun;
    if (had >= full) return true;
    s_tries = had == s_had ? s_tries + 1 : 0;
    s_had = had;
    if (s_tries == 5) note(format("ammo: it stays at %d of %d", had, full));
    if (s_tries < 5) WEAPON::SET_PED_AMMO_BY_TYPE(me, kind, full, 0);  // the game takes no more: wait until you fire
    return true;
}

void refillAmmo() { refill(); }

menu::Page* page() {
    static menu::Page s_page;
    s_page.title = "Weapons";
    s_page.news = {"ammo", "no_reload", "suppressor", "attachments"};
    s_page.fill = [](menu::Page& p) {
        player::ammoRows(p);
        p.button("Refill Ammo", "Fills the gun in your hands and your spare bullets for it.", refill);
        attach::rows(p);
        p.button("Remove Carried", "Takes away the guns and the melee weapon you carry. They don't come back.", removeCarried);
        if (!hook::canGiveWeapons()) return void(p.text("More weapons need a newer ViceHook"));
        p.heading("Get a weapon");
        for (int i = 0; i < kRackCount; ++i) {
            const Rack* rack = &kRacks[i];
            g_pages[i].title = rack->title;
            g_pages[i].fill = [rack](menu::Page& q) {
                for (int k = 0; k < rack->count; ++k) {
                    const Weapon* w = &rack->weapons[k];
                    q.button(w->name, "", [w, rack] { later::run([w, rack] { give(*w, rack->carry); }); });
                }
            };
            p.open(rack->title, &g_pages[i], rack->carry == Carry::LongGun ? "You can carry two long guns. A third replaces one." :
                                             rack->carry == Carry::Handgun ? "You can carry two handguns. A third replaces one." :
                                             rack->carry == Carry::Melee ? "You can carry one. The next replaces it." : "")
                .value = [rack] { return format("%d", rack->count); };
        }
    };
    return &s_page;
}

}  // namespace weapons
