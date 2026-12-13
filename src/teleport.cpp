// Octane - Teleport. The ground far away isn't loaded, so you are held still above the spot until it is; if it never comes, you
// go back to where you were.
#include "features.h"

#include <algorithm>
#include <cstring>

namespace teleport {
namespace {

constexpr double kPatience = 10.0;
constexpr float kHold = 60.f;   // metres above sea level while the ground loads

bool g_going = false;
Entity g_body;
Vector3 g_from, g_to;
double g_until = 0;
bool g_haveBack = false;
Vector3 g_back;                 // where the last trip started

void place(const Entity& e, const Vector3& at) { ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, at, FALSE, FALSE, FALSE, -1.f); }

bool ground(const Vector3& under, float* z) {
    uint64_t height[2] = {0, 0};  // whole cells: the game may write more than the float
    Vector3 normal;
    if (!MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(under, reinterpret_cast<Any>(height), reinterpret_cast<Any>(&normal))) return false;
    std::memcpy(z, height, sizeof *z);
    return true;
}

void go(const Vector3& to) {
    if (g_going) return say("Already on the way");
    g_body = game::mover();
    if (!g_body.valid()) return;
    g_from = game::position(g_body);
    g_to = to;
    g_until = seconds() + kPatience;
    g_going = true;
    ENTITY::FREEZE_ENTITY_POSITION(g_body, TRUE);
}

void arrive(const Vector3& at, const char* message) {
    place(g_body, at);
    ENTITY::FREEZE_ENTITY_POSITION(g_body, FALSE);
    g_going = false;
    say(message);
}

void toWaypoint() {
    if (!HUD::IS_WAYPOINT_ACTIVE()) return say("Set a waypoint on the map first");
    go(MAP::_GET_WAYPOINT_COORDS());
}

void undo() {
    if (!g_haveBack) return say("You haven't teleported yet");
    go(g_back);
}

}  // namespace

menu::Page* page() {
    static menu::Page s_page;
    s_page.title = "Teleport";
    s_page.fill = [](menu::Page& p) {
        p.button("To Waypoint", "Takes you, and the vehicle you're in, to the waypoint on your map.", toWaypoint);
        p.button("Back", "Takes you to where you were before the last teleport.", undo);
    };
    return &s_page;
}

void tick(double now) {
    if (!g_going) return;
    if (!ENTITY::DOES_ENTITY_EXIST(g_body)) {
        g_going = false;
        return;
    }
    const Vector3 hold = game::vec(g_to.x, g_to.y, std::max(kHold, g_to.z + 20.f));
    place(g_body, hold);
    STREAMING::REQUEST_COLLISION_AT_COORD(hold);
    float z = 0;
    if (ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(g_body) && ground(game::vec(hold.x, hold.y, hold.z + 200.f), &z)) {
        g_back = g_from;
        g_haveBack = true;
        return arrive(game::vec(g_to.x, g_to.y, z + 1.2f), "Teleported");
    }
    if (now > g_until) arrive(g_from, "No ground found there: you're back where you were");
}

}  // namespace teleport
