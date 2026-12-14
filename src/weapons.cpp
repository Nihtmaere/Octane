// Octane - Weapons: one at a time, as you would pick them up. A character has room for 2 long guns, 2 handguns and 1 melee weapon;
// when that is full, the one of the same kind you have had the longest makes way.
#include "features.h"
#include "arms.h"

#include <algorithm>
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

// The weapons of that kind you carry now.
std::vector<const Weapon*> carried(const Ped& me, Carry kind) {
    std::vector<const Weapon*> out;
    for (const Rack& rack : kRacks)
        for (int i = 0; rack.carry == kind && i < rack.count; ++i)
            if (carries(me, rack.weapons[i].key)) out.push_back(&rack.weapons[i]);
    return out;
}

std::vector<uint32_t> g_given;  // what this page gave you, the newest last

// What you have had the longest: what you already had comes before what this page gave you.
const Weapon* oldest(const std::vector<const Weapon*>& of) {
    const auto age = [](const Weapon* w) {
        const auto at = std::find(g_given.begin(), g_given.end(), w->key);
        return at == g_given.end() ? -1 : int(at - g_given.begin());
    };
    return *std::min_element(of.begin(), of.end(), [&age](const Weapon* a, const Weapon* b) { return age(a) < age(b); });
}

// Takes exactly this one away, by the number the game gave it. Both natives count the places on the body alike: 0 and 1 the hands,
// 2 and 3 the handguns, 9 and 10 the long guns. False: the game didn't say where it is.
bool takeThis(const Ped& me, uint32_t key) {
    for (const BOOL pending : {FALSE, TRUE})
        for (const int place : {9, 10, 2, 3, 0, 1}) {
            uint64_t what[2] = {0, 0};  // whole cells: the game may write more than the key
            if (!vh::invoke<BOOL>(0x465FE2ABC5781BB4ull, me, reinterpret_cast<uint64_t>(what), place, pending) || uint32_t(what[0]) != key) continue;
            alignas(16) uint64_t number[4] = {0, 0, 0, 0};
            if (!vh::invoke<BOOL>(0xA71ADD9A96D61DDEull, me, reinterpret_cast<uint64_t>(number), place, pending) || !number[0]) continue;
            vh::invoke<int>(0x6E7EEB7AAE3C48EAull, me, reinterpret_cast<uint64_t>(number), uint64_t(kReason));
            for (int i = 0; i < 30; ++i) {
                if (!carries(me, key)) return true;
                WAIT(0);
            }
        }
    return false;
}

// Takes one carried weapon of that kind away, the newest first: removed, not dropped.
void takeOne(const Ped& me, Carry kind) {
    vh::invoke<void>(0xEA2BB98924C11E6Cull, me, int(kind), uint64_t(kReason));
    for (int i = 0; i < 20; ++i) WAIT(0);
}

void give(const Weapon& w, Carry kind) {
    const Ped me = game::me();
    const bool had = carries(me, w.key);
    bool got = had, accepted = false;
    const Weapon* gone = nullptr;
    const char* how = "";
    if (!had) {
        const auto before = kind == Carry::Free ? std::vector<const Weapon*>() : carried(me, kind);
        if (kind != Carry::Free && int(before.size()) >= room(kind)) {
            gone = oldest(before);
            how = takeThis(me, gone->key) ? " by its number" : " in turn";
            for (size_t i = 0; i < before.size() && carries(me, gone->key); ++i) takeOne(me, kind);
            for (const Weapon* b : before)  // the newer one went as well: you get it back
                if (b != gone && !carries(me, b->key) && hook::giveWeapon(me, b->key)) arrives(me, b->key);
            if (carries(me, gone->key)) gone = nullptr;
        }
        accepted = hook::giveWeapon(me, w.key);  // the game says yes even when there is no room
        got = accepted && arrives(me, w.key);
        if (!got && gone) hook::giveWeapon(me, gone->key);  // you keep what you had
    }
    const bool owned = got || WEAPON::HAS_PED_GOT_WEAPON(me, w.key, 0, FALSE);
    note(format("weapon %s: %s, %s made way%s", w.name, had ? "already there" : got ? "given" : owned ? "owned but not carried" : accepted ? "no room" : "refused",
                gone ? gone->name : "nothing", how));
    if (got && !had) {
        g_given.erase(std::remove(g_given.begin(), g_given.end(), w.key), g_given.end());
        g_given.push_back(w.key);
    }
    if (!owned) return say(accepted ? std::string("No room for the ") + w.name + ": remove a weapon first"
                                    : std::string("The game refused the ") + w.name);
    WEAPON::SET_CURRENT_PED_WEAPON(me, w.key, TRUE, 0, FALSE, FALSE, 0);
    say(std::string(had ? "You already carry the " : "You got the ") + w.name);
}

void refill() {
    const Ped me = game::me();
    say(WEAPON::_REFILL_AMMO_IN_CURRENT_PED_WEAPON(me) ? "Refilled" : "Take a gun in your hands first");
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

menu::Page* page() {
    static menu::Page s_page;
    s_page.title = "Weapons";
    s_page.fill = [](menu::Page& p) {
        player::ammoRow(p);
        p.button("Refill Ammo", "Fills up the gun in your hands.", refill);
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
