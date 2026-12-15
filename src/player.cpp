// Octane - Player: the options that keep you alive, unseen and armed. The game's own scripts put some of these back, so what is
// on is set again twice a second.
#include "features.h"

namespace player {
namespace {

Switch g_god, g_stamina, g_noRagdoll, g_ignored, g_neverWanted, g_ammo, g_noReload, g_focus, g_regen;
Ped g_ped;                      // the ped the options are on: switching character gives another one
int g_maxWanted = 0;            // the game's own limit, from before Never Wanted
uint32_t g_held = 1;            // the weapon No Reload last looked at; 1 is no weapon, so the next look always sets it

// A molotov or C4 with an endless magazine never comes into your hand, so No Reload leaves those alone: the thrown
// ones, and any one-shot weapon that isn't a launcher.
bool oneShot(const Ped& me, uint32_t w) {
    const Hash group = WEAPON::GET_WEAPONTYPE_GROUP(w);
    if (group == joaat("GROUP_THROWN")) return true;
    return group != joaat("GROUP_HEAVY") && WEAPON::GET_MAX_AMMO_IN_CLIP(me, w) <= 1;
}

void noReload(const Ped& me, bool again) {
    const uint32_t w = weapons::held(me);
    if (w == g_held && !again) return;
    const bool skip = w && oneShot(me, w);
    if (w != g_held && w)
        note(format("no reload: weapon %08X, group %08X, clip %d%s", w, uint32_t(WEAPON::GET_WEAPONTYPE_GROUP(w)),
                    WEAPON::GET_MAX_AMMO_IN_CLIP(me, w), skip ? ", left alone" : ""));
    g_held = w;
    WEAPON::SET_PED_INFINITE_AMMO_CLIP(me, !skip);
}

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

void god(const Ped& me, bool on) {
    ENTITY::SET_ENTITY_INVINCIBLE(me, on);
    ENTITY::SET_ENTITY_CAN_BE_DAMAGED(me, !on);
}

void standFirm(const Ped& me, bool on) {
    constexpr int kEveryCause = 0x3EFFF;
    PED::SET_PED_CAN_RAGDOLL(me, !on);
    PED::SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT(me, !on);
    if (on) PED::SET_RAGDOLL_BLOCKING_FLAGS(me, kEveryCause);
    else PED::CLEAR_RAGDOLL_BLOCKING_FLAGS(me, Hash(kEveryCause));
}

void ignore(const Ped& me, bool on) {
    PLAYER::SET_EVERYONE_IGNORE_PLAYER(me, on);
    PLAYER::SET_POLICE_IGNORE_PLAYER(me, on);
}

// Focus is the special ability in place 0. The game adds only a little at a time and stops at a full meter, so it is topped up faster
// than it drains. Nothing to undo: what is in the meter stays, and drains as usual. A character who has no Focus yet is left alone.
void focus(const Ped& me, bool fresh) {
    constexpr int kFocus = 0;
    static int s_tell = 0;          // charges until the log says what came of it
    if (fresh) s_tell = 11;
    const bool has = PLAYER::IS_SPECIAL_ABILITY_ENABLED(me, kFocus);
    if (s_tell == 11 || s_tell == 1)
        note(format("focus: %s, meter %.2f, %s", s_tell == 1 ? "a second later" : "on", PLAYER::VI_GET_PLAYER_SPECIAL_ABILITY_AMOUNT(me, kFocus), has ? "available" : "not available"));
    if (s_tell) --s_tell;
    if (has) PLAYER::VI_CHARGE_SPECIAL_ABILITY(me, kFocus, 100.f, TRUE, FALSE);
}

// Health comes back by itself: 2 s after you were last hurt, as the game's own waits, then 4% of the most every quarter second (empty to
// full in about 6 s). Never while you are down. The game's recharge multiplier for the player did nothing in game (Kerosene's notes).
void regen(const Ped& me, double now) {
    static int s_was = 0;
    static double s_hurt = 0;
    static Timer step{0.25};
    static bool s_told = false;
    const int health = ENTITY::GET_ENTITY_HEALTH(me), most = ENTITY::GET_ENTITY_MAX_HEALTH(me, FALSE);
    if (health < s_was) s_hurt = now;
    s_was = health;
    if (health >= most || now - s_hurt < 2 || !step.due(now) || PED::IS_PED_DEAD_OR_DYING(me, TRUE)) return;
    const int next = std::min(most, health + std::max(1, most / 25));
    ENTITY::SET_ENTITY_HEALTH(me, next, Entity{}, FALSE, FALSE);
    s_was = next;
    if (!s_told) note(format("regen: %d of %d, coming back", health, most));
    s_told = true;
}

}  // namespace

void start() {
    config::bind("player.god_mode", &g_god.on);
    config::bind("player.infinite_stamina", &g_stamina.on);
    config::bind("player.no_ragdoll", &g_noRagdoll.on);
    config::bind("player.everyone_ignores", &g_ignored.on);
    config::bind("player.never_wanted", &g_neverWanted.on);
    config::bind("player.infinite_ammo", &g_ammo.on);
    config::bind("player.no_reload", &g_noReload.on);
    config::bind("player.infinite_focus", &g_focus.on);
    config::bind("player.health_regen", &g_regen.on);
}

menu::Page* page() {
    static menu::Page s_page, s_wanted, s_movement;
    s_wanted.title = "Wanted Level";
    s_wanted.fill = [](menu::Page& p) {
        p.toggle("Never Wanted", &g_neverWanted.on, "Crimes don't give you stars.");
        p.toggle("Everyone Ignores You", &g_ignored.on, "People, gangs and the police leave you alone.");
        p.button("Clear Wanted Level", "Ends the chase you're in.", clearWanted);
    };
    s_movement.title = "Movement";
    s_movement.fill = [](menu::Page& p) {
        p.toggle("Infinite Stamina", &g_stamina.on, "Sprint and swim without getting tired.");
        p.toggle("No Ragdoll", &g_noRagdoll.on, "Hits and falls don't knock you over.");
        p.heading("Fly");
        noclip::rows(p);
    };
    s_page.title = "Player";
    s_page.news = {"focus", "regen", "training"};
    s_page.fill = [](menu::Page& p) {
        p.toggle("God Mode", &g_god.on, "Nothing hurts you.");
        p.button("Heal", "Full health.", heal);
        p.toggle("Health Regen", &g_regen.on, "Your health comes back by itself, two seconds after you were last hurt: empty to full in about six seconds.").fresh = "regen";
        p.toggle("Infinite Focus", &g_focus.on, "The meter for slow motion while you aim stays full.").fresh = "focus";
        p.open("Wanted Level", &s_wanted, "The police and everyone else.");
        p.open("Movement", &s_movement, "Stamina, falling over, and Noclip.");
        p.open("Cash & Bank", cash::page(), "The wallet and the BuckMe account.");
        p.open("Jason & Lucia", story::page(), "Keep their criminal profiles and their relationship as they are.");
        p.open("Training", training::page(), "Jason's and Lucia's strength, cardio and focus levels.");
        p.open("Unlocks", unlocks::page(), "What the shops keep for challenges, races and the story.");
    };
    return &s_page;
}

void ammoRows(menu::Page& page) {
    page.toggle("Infinite Ammo", &g_ammo.on, "Your spare bullets never run out. You still empty the magazine and reload.").fresh = "ammo";
    page.toggle("No Reload", &g_noReload.on, "The magazine never empties, so you never reload. Thrown weapons such as molotovs and C4 work as usual.").fresh = "no_reload";
}

void tick(double now) {
    const Ped me = game::me();
    if (!me.valid()) return;
    const bool same = me == g_ped;
    g_ped = me;

    // Switched off: the game gets its own value back, once.
    if (g_god.step() == Change::Off) god(me, false);
    if (g_noRagdoll.step() == Change::Off) standFirm(me, false);
    if (g_ignored.step() == Change::Off) ignore(me, false);
    const Change reload = g_noReload.step();
    if (reload == Change::Off) WEAPON::SET_PED_INFINITE_AMMO_CLIP(me, FALSE);
    if (reload != Change::None || !same) g_held = 1;
    const Change wanted = g_neverWanted.step();
    if (wanted != Change::None) neverWanted(me, wanted == Change::On);

    const bool focusOn = g_focus.step() == Change::On;
    static Timer meter{0.1};
    if (g_focus.on && (meter.due(now) || focusOn)) focus(me, focusOn || !same);

    g_regen.step();
    if (g_regen.on) regen(me, now);
    if (g_noRagdoll.on) standFirm(me, true);  // every frame: one explosion in between is enough to fall
    static Timer timer{0.5};
    const bool due = timer.due(now) || !same;
    if (g_noReload.on) noReload(me, due);  // every frame: it must be off before a molotov reaches your hand
    if (!due) return;
    if (g_god.on) god(me, true);
    if (g_stamina.on) PED::_RESTORE_PED_STAMINA(me, 100.f);
    if (g_ignored.on) ignore(me, true);
    if (g_ammo.on) weapons::fillSpare(me);
    if (g_neverWanted.on) PLAYER::SET_MAX_WANTED_LEVEL(0);
}

}  // namespace player
