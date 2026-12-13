// Octane - Player: the options that keep you alive, unseen and armed. The game's own scripts put some of these back, so what is
// on is set again twice a second.
#include "features.h"

namespace player {
namespace {

Switch g_god, g_stamina, g_noRagdoll, g_ignored, g_neverWanted, g_ammo;
Ped g_ped;                      // the ped the options are on: switching character gives another one
int g_maxWanted = 0;            // the game's own limit, from before Never Wanted

void heal() {
    const Ped me = game::me();
    ENTITY::SET_ENTITY_HEALTH(me, ENTITY::GET_ENTITY_MAX_HEALTH(me, FALSE), Entity{}, FALSE, FALSE);
    say("Healed");
}

void clearWanted() {
    PLAYER::CLEAR_PLAYER_WANTED_LEVEL(game::me());
    say("The police lost you");
}

void neverWanted(const Ped& me, bool on) {
    if (on) {
        if (const int limit = PLAYER::GET_MAX_WANTED_LEVEL()) g_maxWanted = limit;
        PLAYER::CLEAR_PLAYER_WANTED_LEVEL(me);
    } else {
        PLAYER::SET_MAX_WANTED_LEVEL(g_maxWanted ? g_maxWanted : 5);
    }
    PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(me, on);
}

}  // namespace

void start() {
    config::bind("player.god_mode", &g_god.on);
    config::bind("player.infinite_stamina", &g_stamina.on);
    config::bind("player.no_ragdoll", &g_noRagdoll.on);
    config::bind("player.everyone_ignores", &g_ignored.on);
    config::bind("player.never_wanted", &g_neverWanted.on);
    config::bind("player.infinite_ammo", &g_ammo.on);
}

menu::Page* page() {
    static menu::Page s_page;
    s_page.title = "Player";
    s_page.fill = [](menu::Page& p) {
        p.toggle("God Mode", &g_god.on, "Nothing hurts you.");
        p.button("Heal", "Full health.", heal);
        p.toggle("Infinite Stamina", &g_stamina.on, "Sprint and swim without getting tired.");
        p.toggle("No Ragdoll", &g_noRagdoll.on, "Hits and falls don't knock you over.");
        p.toggle("Infinite Ammo", &g_ammo.on, "Your weapons never run dry and never need a reload.");
        p.toggle("Everyone Ignores You", &g_ignored.on, "People, gangs and the police leave you alone.");
        p.toggle("Never Wanted", &g_neverWanted.on, "Crimes don't give you stars.");
        p.button("Clear Wanted Level", "Ends the chase you're in.", clearWanted);
        noclip::row(p);
    };
    return &s_page;
}

void tick(double now) {
    const Ped me = game::me();
    if (!me.valid()) return;
    const bool same = me == g_ped;
    g_ped = me;

    // Switched off: the game gets its own value back, once.
    if (g_god.step() == Change::Off) ENTITY::SET_ENTITY_INVINCIBLE(me, FALSE);
    if (g_noRagdoll.step() == Change::Off) PED::SET_PED_CAN_RAGDOLL(me, TRUE);
    if (g_ignored.step() == Change::Off) PLAYER::SET_EVERYONE_IGNORE_PLAYER(me, FALSE);
    if (g_ammo.step() == Change::Off) WEAPON::SET_PED_INFINITE_AMMO_CLIP(me, FALSE);
    const Change wanted = g_neverWanted.step();
    if (wanted != Change::None) neverWanted(me, wanted == Change::On);

    static Timer timer{0.5};
    if (!timer.due(now) && same) return;
    if (g_god.on) ENTITY::SET_ENTITY_INVINCIBLE(me, TRUE);
    if (g_stamina.on) PED::_RESTORE_PED_STAMINA(me, 100.f);
    if (g_noRagdoll.on) PED::SET_PED_CAN_RAGDOLL(me, FALSE);
    if (g_ignored.on) PLAYER::SET_EVERYONE_IGNORE_PLAYER(me, TRUE);
    if (g_ammo.on) WEAPON::SET_PED_INFINITE_AMMO_CLIP(me, TRUE);
    if (g_neverWanted.on) PLAYER::SET_MAX_WANTED_LEVEL(0);
}

}  // namespace player
