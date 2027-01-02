// Octane - Vehicle: the one you're in.
#include "features.h"

#include "pad.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef OCTANE_TEST
float* testCharge(const Vehicle& v);  // an electric car's boost: what is left, its size, and whether it is in use
#endif

namespace vehicle {
namespace {

Switch g_unbreakable, g_fuel, g_boost, g_stayOn, g_noKey, g_autoRepair;
int g_brakes = 0;               // Brake Power: an index into kBrakes
const char* const kBrakes[] = {"Stock", "1.25x", "1.5x", "2x", "3x", "5x", "Instant"};  // 2x already slides at speed
const float kBrakeTimes[] = {1, 1.25f, 1.5f, 2, 3, 5, 0};  // 0: a dead stop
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

// Dust and mud, inside too, and then the marks left on it, such as blood.
void clean(const Vehicle& v) {
    vh::invoke<void>(0x64F3F1110638A77Eull, v);  // _RESET_ALL_VEHICLE_DIRT
    GRAPHICS::WASH_DECALS_FROM_VEHICLE(v, 1.f);
}
void wash() {
    const Vehicle v = mine();
    if (!v.valid()) return;
    clean(v);
    say("Washed");
}

void repair() {
    const Vehicle v = mine();
    if (!v.valid()) return;
    VEHICLE::SET_VEHICLE_FIXED(v);
    if (v == g_protected) g_best = healthOf(v);
    clean(v);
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

// An electric car's boost isn't nitrous: it has a charge of its own, which braking fills again. The game has no native for it, but keeps
// it beside the nitrous, in the vehicle's powertrain: what is left at +0xB0, its size at +0xB4 and whether it is in use at +0xB8.
#ifdef OCTANE_TEST
bool fillCharge(const Vehicle& v, bool* used) {
    float* charge = testCharge(v);
    if (!(charge[1] > 0)) return false;
    *used = charge[2] != 0;
    charge[0] = charge[1];
    return true;
}
#else
constexpr uint32_t kObject = 0xD35050, kPowertrain = 0x50572A0;

bool fillCharge(const Vehicle& v, bool* used) {
    static uint8_t* const base = static_cast<uint8_t*>(getGameBase());
    static const bool s_known = [] {
        static const uint8_t object[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x76, 0x22, 0x70, 0xFF, 0x48, 0x85, 0xC0, 0x74};
        static const uint8_t powertrain[] = {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x04, 0x00, 0x75, 0x3A,
                                             0x81, 0xE1, 0xFF, 0xFF, 0x01, 0x00, 0x0F, 0xAF, 0x0D, 0x29, 0x6D, 0xB6, 0x05};
        const bool ok = base && getGameVersion() == 1794606036 && !std::memcmp(base + kObject, object, sizeof object) &&
                        !std::memcmp(base + kPowertrain, powertrain, sizeof powertrain);
        note(ok ? "boost: this build's electric boost is known" : "boost: this game build's electric boost is unknown");
        return ok;
    }();
    if (!s_known || !ENTITY::DOES_ENTITY_EXIST(v)) return false;
    alignas(16) Vehicle ref = v;
    const uint8_t* object = reinterpret_cast<const uint8_t* (*)(const Vehicle*)>(base + kObject)(&ref);
    if (!object) return false;
    uint32_t handle = 0;
    std::memcpy(&handle, object + 0x9C, sizeof handle);
    uint8_t* powertrain = reinterpret_cast<uint8_t* (*)(uint32_t)>(base + kPowertrain)(handle);
    if (!powertrain) return false;
    float left = 0, size = 0;
    std::memcpy(&left, powertrain + 0xB0, sizeof left);
    std::memcpy(&size, powertrain + 0xB4, sizeof size);
    if (!std::isfinite(left) || !std::isfinite(size) || size <= 0) return false;
    *used = powertrain[0xB8] != 0;
    if (left < size) std::memcpy(powertrain + 0xB0, &size, sizeof size);
    return true;
}
#endif

// Every frame, so that a small bottle doesn't run dry in between.
void boost() {
    static Vehicle s_in;     // the vehicle the log has told about
    static bool s_used = false;
    const bool asked = g_boost.step() == Change::On;
    if (!g_boost.on) return;
    const Vehicle v = game::myVehicle();
    if (!v.valid()) return;
    bool used = false;
    const bool has = hasBottle(v), electric = fillCharge(v, &used);
    if (asked && !has && !electric) say("This vehicle has no boost: the Mod Shop has nitrous, under Performance");
    if (asked || v != s_in) {
        s_in = v;
        s_used = false;
        note(electric ? "boost: electric, kept full" : has ? "boost: kept full" : "boost: this vehicle has none");
    }
    if (has) fillBottle(v);
    if (!s_used && (used || (has && boosting(v)))) {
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

// No key, no lock: the doors open, and the engine starts without hot-wiring or a cloned key. Unlocked is lock state 1; the two flags
// are the immobilizer's (oakboat/gta6master and VISE clear them the same way). The car you are getting into is done before you reach
// its door, and the one you are in too, since some cars only ask once you sit in them.
void unlock(const Vehicle& v) {
    VEHICLE::SET_VEHICLE_DOORS_LOCKED(v, 1);
    vh::invoke<void>(0xE0EF4FFB6A7C23C7ull, v, FALSE);
    vh::invoke<void>(0xEF7185CF3B34C7C6ull, v, FALSE);
}

void noKey(double now) {
    static Timer timer{0.25};
    static Vehicle s_told;
    if (g_noKey.step() == Change::On) s_told = Vehicle{};
    if (!g_noKey.on || !timer.due(now)) return;
    const Ped me = game::me();
    for (const Vehicle v : {Vehicle(PED::GET_VEHICLE_PED_IS_ENTERING(me, FALSE)), game::myVehicle()}) {
        if (!v.valid() || !ENTITY::DOES_ENTITY_EXIST(v)) continue;
        unlock(v);
        if (v != s_told) note("no key: unlocked the vehicle you're getting into or sit in");
        s_told = v;
    }
}

// Repairs the vehicle you're in when anything of it is below what it was at its best, or a tyre burst: not all the time, which
// would turn a turret back to the front every half second. A vehicle is repaired once as you get in, so its best is full.
void autoRepair(double now) {
    static Timer timer{0.5};
    static Vehicle s_in;
    static Health s_best;
    g_autoRepair.step();
    const Vehicle v = g_autoRepair.on ? game::myVehicle() : Vehicle{};
    if (!v.valid()) {
        s_in = Vehicle{};
        return;
    }
    if (v == g_protected || (!timer.due(now) && v == s_in)) return;  // Unbreakable already keeps it whole
    const Health h = healthOf(v);
    bool fix = v != s_in || h.below(s_best);
    for (int tyre = 0; tyre < 8 && !fix; ++tyre) fix = VEHICLE::IS_VEHICLE_TYRE_BURST(v, tyre, FALSE) != FALSE;
    if (fix) {
        VEHICLE::SET_VEHICLE_FIXED(v);
        if (v == s_in) note("auto repair: repaired");
    }
    s_in = v;
    if (fix) s_best = healthOf(v);
    else s_best = Health{std::max(s_best.engine, h.engine), std::max(s_best.body, h.body), std::max(s_best.tank, h.tank)};
}

// Stronger brakes: while you brake (S, or the left trigger) and roll forwards on the ground, the vehicle you drive loses speed that
// many times as fast as a car's own brakes, about 7 m/s each second. Reversing is left alone, and so is anything in the air or water.
void brakes() {
    if (!g_brakes) return;
    const Vehicle v = game::driving();
    if (!v.valid() || !VEHICLE::IS_VEHICLE_ON_ALL_WHEELS(v) || ENTITY::IS_ENTITY_IN_AIR(v)) return;
    VhPad pad{};
    const bool held = hook::keyDown('S') || (pad::state(&pad) && pad.leftTrigger > 60);
    if (!held) return;
    const Vector3 speed = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, v, TRUE);  // GET_ENTITY_SPEED_VECTOR, the vehicle's own way round
    if (speed.y < 0.5f) return;
    const float times = kBrakeTimes[g_brakes];
    const float slower = times == 0 ? 0.f : std::max(0.f, speed.y - (times - 1) * 7.f * MISC::GET_FRAME_TIME());
    VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, slower, FALSE);
}

}  // namespace

void start() {
    config::bind("vehicle.unbreakable", &g_unbreakable.on);
    config::bind("vehicle.infinite_fuel", &g_fuel.on);
    config::bind("vehicle.infinite_boost", &g_boost.on);
    config::bind("vehicle.stay_on_bikes", &g_stayOn.on);
    config::bind("vehicle.no_key", &g_noKey.on);
    config::bind("vehicle.auto_repair", &g_autoRepair.on);
    config::bind("vehicle.brake_power", &g_brakes, 0, 6);
}

void repairIt() { repair(); }
void flipIt() { flip(); }

menu::Page* page() {
    static menu::Page s_page;
    s_page.title = "Vehicle";
    s_page.news = {"fuel", "boost", "bike", "nokey", "autorepair", "brakes", "speedo_move", "wash", "perf"};
    s_page.fill = [](menu::Page& p) {
        p.button("Repair", "Fixes and washes the vehicle you're in.", repair);
        p.button("Wash", "Cleans it inside and out: dust, mud and blood. Damage stays.", wash).fresh = "wash";
        p.button("Flip Upright", "Puts it back on its wheels.", flip);
        p.toggle("Unbreakable", &g_unbreakable.on, "Any vehicle you drive takes no damage. It stays protected until you get in another one.");
        p.toggle("Auto Repair", &g_autoRepair.on, "The vehicle you're in fixes itself as soon as it is damaged or a tyre bursts, and when you get in.").fresh = "autorepair";
        p.toggle("No Key Needed", &g_noKey.on, "Any vehicle opens and starts for you: no locked doors, no hot-wiring, no cloned key. Switched off, those you opened stay open.").fresh = "nokey";
        p.choice("Brake Power", &g_brakes, {std::begin(kBrakes), std::end(kBrakes)}, "Stronger brakes while you brake rolling forwards. Instant stops you dead.").fresh = "brakes";
        p.toggle("Infinite Fuel", &g_fuel.on, "The tank of any vehicle you drive is full and stays full.").fresh = "fuel";
        p.toggle("Infinite Boost", &g_boost.on, "Nitrous and the boost of electric cars never run out. The Mod Shop fits nitrous, under Performance.").fresh = "boost";
        p.toggle("Never Fall Off Bikes", &g_stayOn.on, "Crashes and bumps don't throw you off.").fresh = "bike";
        if (!hook::canChangeParts()) p.open("License Plate", plate::page(), "Your own text on the plates.");  // there is no Mod Shop then
        p.open("Speedometer", speedo::page(), "A dial with your speed.");
        p.open("Performance Test", perf::page(), "Times 0-60 mph, 0-100 km/h, 0-100 mph and the quarter mile from a standstill.").fresh = "perf";
    };
    return &s_page;
}

// The vehicle you drove last stays protected when you get out, until you get in another one.
void tick(double now) {
    fuel(now);
    noKey(now);
    autoRepair(now);
    brakes();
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
