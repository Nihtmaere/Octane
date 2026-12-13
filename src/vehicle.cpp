// Octane - Vehicle: the one you're in.
#include "features.h"

namespace vehicle {
namespace {

Switch g_unbreakable;
Vehicle g_protected;            // the vehicle Unbreakable is on

Vehicle mine() {
    const Vehicle v = game::myVehicle();
    if (!v.valid()) say("Get in a vehicle first");
    return v;
}

void repair() {
    const Vehicle v = mine();
    if (!v.valid()) return;
    VEHICLE::SET_VEHICLE_FIXED(v);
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

void protect(const Vehicle& v, bool on) {
    ENTITY::SET_ENTITY_INVINCIBLE(v, on);
    VEHICLE::SET_VEHICLE_CAN_BE_VISIBLY_DAMAGED(v, !on);
}

}  // namespace

void start() { config::bind("vehicle.unbreakable", &g_unbreakable.on); }

menu::Page* page() {
    static menu::Page s_page;
    s_page.title = "Vehicle";
    s_page.fill = [](menu::Page& p) {
        p.button("Repair", "Fixes and washes the vehicle you're in.", repair);
        p.button("Flip Upright", "Puts it back on its wheels.", flip);
        p.toggle("Unbreakable", &g_unbreakable.on, "Any vehicle you drive takes no damage and no dents.");
    };
    return &s_page;
}

void tick(double now) {
    static Timer timer{0.5};
    const bool changed = g_unbreakable.step() != Change::None;
    if (!timer.due(now) && !changed) return;
    const Vehicle v = g_unbreakable.on ? game::myVehicle() : Vehicle{};
    if (g_protected.valid() && g_protected != v && ENTITY::DOES_ENTITY_EXIST(g_protected)) protect(g_protected, false);
    g_protected = v;
    if (v.valid()) protect(v, true);
}

}  // namespace vehicle
