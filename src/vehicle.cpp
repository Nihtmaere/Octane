// Octane - Vehicle: the one you're in.
#include "features.h"

#include <cstring>

namespace vehicle {
namespace {

Switch g_unbreakable, g_fuel, g_boost, g_stayOn;
Vehicle g_fuelled;              // the vehicle Infinite Fuel is on
Vehicle g_protected;            // the vehicle Unbreakable is on
int g_proofs = 0;               // what the game itself had made it proof against

struct Health {
    float engine = 0, body = 0, tank = 0;
    // The game counts from 0 to 1; a share of the whole works for any scale.
    bool below(const Health& h) const { return engine < h.engine * 0.995f || body < h.body * 0.995f || tank < h.tank * 0.995f; }
};
Health g_best;                  // what it is kept at
bool g_lost = false;            // it broke all the same: said once in the log

Health healthOf(const Vehicle& v) {
    Health h;
    h.engine = VEHICLE::GET_VEHICLE_ENGINE_HEALTH(v);
    h.body = VEHICLE::GET_VEHICLE_BODY_HEALTH(v);
    h.tank = VEHICLE::GET_VEHICLE_PETROL_TANK_HEALTH(v);
    return h;
}

Vehicle mine() {
    const Vehicle v = game::myVehicle();
    if (!v.valid()) say("Get in a vehicle first");
    return v;
}

void repair() {
    const Vehicle v = mine();
    if (!v.valid()) return;
    VEHICLE::SET_VEHICLE_FIXED(v);
    if (v == g_protected) g_best = healthOf(v);
    VEHICLE::SET_VEHICLE_DIRT_LEVEL(v, 0.f);
    say("Repaired");
}

void flip() {
    const Vehicle v = mine();
    if (!v.valid()) return;
    Vector3 at = game::position(v);
    at.z += 1.f;
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(v, at, FALSE, FALSE, FALSE, -1.f);
    ENTITY::SET_ENTITY_ROTATION(v, game::vec(0, 0, ENTITY::GET_ENTITY_ROTATION(v, 2).z), 2, TRUE);
}

// No single switch of the game's covers everything, so all of them are used.
void protect(const Vehicle& v, bool on) {
    ENTITY::SET_ENTITY_INVINCIBLE(v, on);
    ENTITY::SET_ENTITY_CAN_BE_DAMAGED(v, !on);
    ENTITY::SET_ENTITY_PROOFS(v, on ? g_proofs | 0xFF : g_proofs, FALSE);  // bullets, fire, explosions, crashes and the rest
    VEHICLE::SET_VEHICLE_CAN_BE_VISIBLY_DAMAGED(v, !on);
    VEHICLE::SET_VEHICLE_STRONG(v, on);
    VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(v, !on);
    VEHICLE::SET_VEHICLE_WHEELS_CAN_BREAK(v, !on);
    VEHICLE::SET_VEHICLE_EXPLODES_ON_HIGH_EXPLOSION_DAMAGE(v, !on);
    VEHICLE::SET_DISABLE_VEHICLE_PETROL_TANK_DAMAGE(v, on);
}

void state(const char* what, const Vehicle& v, const Health& h) {
    note(format("unbreakable: %s, engine %.2f body %.2f tank %.2f, proofs %X, can be damaged %d", what, h.engine, h.body, h.tank,
                unsigned(ENTITY::GET_ENTITY_PROOFS(v)), ENTITY::GET_ENTITY_CAN_BE_DAMAGED(v) ? 1 : 0));
}

// Damage that got through is undone at once, before it adds up to a fire.
void undoDamage(const Vehicle& v, double now) {
    static double s_fixed = -10, s_noted = -100;
    const Health h = healthOf(v);
    if (!g_lost && ENTITY::IS_ENTITY_DEAD(v)) {
        g_lost = true;
        state("broke all the same", v, h);
    }
    if (g_lost || !h.below(g_best)) return;
    if (now - s_noted > 30) {
        s_noted = now;
        state("damage undone", v, h);
    }
    if (now - s_fixed > 0.5) {  // dents and lost parts
        s_fixed = now;
        VEHICLE::SET_VEHICLE_FIXED(v);
    }
    VEHICLE::SET_VEHICLE_ENGINE_HEALTH(v, g_best.engine);
    VEHICLE::SET_VEHICLE_BODY_HEALTH(v, g_best.body);
    VEHICLE::SET_VEHICLE_PETROL_TANK_HEALTH(v, g_best.tank);
}

// The least that is in its tanks, from 0 to 1: the game keeps the level above it, so 1 is a tank that is always full.
void leastFuel(const Vehicle& v, float part) { vh::invoke<void>(0x6B5AE56CDDA2D72Aull, v, part); }

void tellFuel(const char* when, const Vehicle& v) {
    uint64_t holds[2] = {}, level[2] = {};  // whole cells: the game may write more than the float
    vh::invoke<void>(0x9D3825FF88C2ACF0ull, v, reinterpret_cast<uint64_t>(holds), reinterpret_cast<uint64_t>(level));
    float most = 0, now = 0;
    std::memcpy(&most, holds, sizeof most);
    std::memcpy(&now, level, sizeof now);
    note(format("fuel: %s, %.1f of %.1f", when, now, most));
}

// On the vehicle you're in, and the one you left until you get in another: a stop doesn't cost you the full tank.
void fuel(double now) {
    static Timer timer{1.0};
    g_fuel.step();
    Vehicle v = g_fuel.on ? game::myVehicle() : Vehicle{};
    if (g_fuel.on && !v.valid()) v = g_fuelled;
    const bool fresh = v != g_fuelled;
    if (fresh) {
        if (g_fuelled.valid() && ENTITY::DOES_ENTITY_EXIST(g_fuelled)) leastFuel(g_fuelled, 0.f);
        g_fuelled = v;
        if (v.valid()) tellFuel("on", v);
    }
    if (!v.valid() || (!timer.due(now) && !fresh)) return;
    if (!ENTITY::DOES_ENTITY_EXIST(v)) {
        g_fuelled = Vehicle{};
        return;
    }
    leastFuel(v, 1.f);
    if (fresh) tellFuel("kept full", v);
}

// A vehicle's nitrous bottle has a size, what is left in it, and whether it is in use. Without a bottle its size is 0.
bool hasBottle(const Vehicle& v) { return vh::invoke<BOOL>(0xCAC43A3DF62352DDull, v) != FALSE; }
bool boosting(const Vehicle& v) { return vh::invoke<BOOL>(0x6A3A984C13B3B0E7ull, v) != FALSE; }
void fillBottle(const Vehicle& v) { vh::invoke<void>(0xF8608BD96BB7A1E7ull, v, 1.f); }  // a share of the size

// Every frame, so that a small bottle doesn't run dry in between.
void boost() {
    static Vehicle s_in;     // the vehicle the log has told about
    static bool s_used = false;
    const bool asked = g_boost.step() == Change::On;
    if (!g_boost.on) return;
    const Vehicle v = game::myVehicle();
    if (!v.valid()) return;
    const bool has = hasBottle(v);
    if (asked && !has) say("This vehicle has no nitrous: the Mod Shop has it, under Performance");
    if (asked || v != s_in) {
        s_in = v;
        s_used = false;
        note(has ? "boost: kept full" : "boost: this vehicle has no nitrous");
    }
    if (!has) return;
    fillBottle(v);
    if (!s_used && boosting(v)) {
        s_used = true;
        note("boost: in use, and kept full");
    }
}

// How easily you come off a bike: 0 is the game's own, 1 is never. It belongs to you, not to the bike.
void stayOn(double now) {
    static Timer timer{0.5};
    const Change change = g_stayOn.step();
    if (change == Change::None && (!g_stayOn.on || !timer.due(now))) return;
    PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(game::me(), g_stayOn.on ? 1 : 0);
}

}  // namespace

void start() {
    config::bind("vehicle.unbreakable", &g_unbreakable.on);
    config::bind("vehicle.infinite_fuel", &g_fuel.on);
    config::bind("vehicle.infinite_boost", &g_boost.on);
    config::bind("vehicle.stay_on_bikes", &g_stayOn.on);
}

menu::Page* page() {
    static menu::Page s_page;
    s_page.title = "Vehicle";
    s_page.news = {"fuel", "boost", "bike"};
    s_page.fill = [](menu::Page& p) {
        p.button("Repair", "Fixes and washes the vehicle you're in.", repair);
        p.button("Flip Upright", "Puts it back on its wheels.", flip);
        p.toggle("Unbreakable", &g_unbreakable.on, "Any vehicle you drive takes no damage. It stays protected until you get in another one.");
        p.toggle("Infinite Fuel", &g_fuel.on, "The tank of any vehicle you drive is full and stays full.").fresh = "fuel";
        p.toggle("Infinite Boost", &g_boost.on, "Nitrous never runs out, in any vehicle that has it. The Mod Shop fits it, under Performance.").fresh = "boost";
        p.toggle("Never Fall Off Bikes", &g_stayOn.on, "Crashes and bumps don't throw you off.").fresh = "bike";
        p.open("Speedometer", speedo::page(), "A dial with your speed.");
    };
    return &s_page;
}

// The vehicle you drove last stays protected when you get out, until you get in another one.
void tick(double now) {
    fuel(now);
    boost();
    stayOn(now);
    static Timer timer{0.5};
    g_unbreakable.step();
    Vehicle v = g_unbreakable.on ? game::myVehicle() : Vehicle{};
    if (g_unbreakable.on && !v.valid()) v = g_protected;
    if (v != g_protected) {
        if (g_protected.valid() && ENTITY::DOES_ENTITY_EXIST(g_protected)) protect(g_protected, false);
        g_protected = v;
        if (!v.valid()) return;
        g_proofs = int(ENTITY::GET_ENTITY_PROOFS(v));
        g_best = healthOf(v);
        g_lost = false;
        protect(v, true);
        state("on", v, g_best);
    }
    if (!v.valid()) return;
    if (!ENTITY::DOES_ENTITY_EXIST(v)) {
        g_protected = Vehicle{};
        return;
    }
    if (timer.due(now)) protect(v, true);
    undoDamage(v, now);
}

}  // namespace vehicle
