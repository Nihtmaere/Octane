// Octane - Weapons: one at a time, as you would pick them up. A character has room for 2 long guns, 2 handguns and 1 melee weapon;
// when that is full, one of the same kind makes way.
#include "features.h"
#include "arms.h"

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

// Takes one carried weapon of that kind away: removed, not dropped.
void takeOne(const Ped& me, Carry kind) {
    vh::invoke<void>(0xEA2BB98924C11E6Cull, me, int(kind), uint64_t(kReason));
    for (int i = 0; i < 20; ++i) WAIT(0);
}

void give(const Weapon& w, Carry kind) {
    const Ped me = game::me();
    const bool had = carries(me, w.key);
    bool got = had, accepted = false;
    const Weapon* gone = nullptr;
    if (!had) {
        const auto before = kind == Carry::Free ? std::vector<const Weapon*>() : carried(me, kind);
        if (kind != Carry::Free && int(before.size()) >= room(kind)) {
            takeOne(me, kind);
            for (const Weapon* b : before)
                if (!carries(me, b->key)) gone = b;
        }
        accepted = hook::giveWeapon(me, w.key);  // the game says yes even when there is no room
        got = accepted && arrives(me, w.key);
        if (!got && gone) hook::giveWeapon(me, gone->key);  // you keep what you had
    }
    const bool owned = got || WEAPON::HAS_PED_GOT_WEAPON(me, w.key, 0, FALSE);
    note(format("weapon %s: %s, %s made way", w.name, had ? "already there" : got ? "given" : owned ? "owned but not carried" : accepted ? "no room" : "refused",
                gone ? gone->name : "nothing"));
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
