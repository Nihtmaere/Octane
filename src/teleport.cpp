// Octane - Teleport. The ground far away isn't loaded, so you are held still above the spot until it is; if it never comes, you
// go back to where you were.
#include "features.h"

#include <algorithm>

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
bool g_exact = false, g_remember = true;  // to a spot and a direction, instead of the ground at a waypoint
float g_heading = 0;

void place(const Entity& e, const Vector3& at) { ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, at, FALSE, FALSE, FALSE, -1.f); }

bool go(const Vector3& to) {
    if (g_going) return say("Already on the way"), false;
    g_body = game::mover();
    if (!g_body.valid()) return false;
    g_exact = false;
    g_remember = true;
    g_from = game::position(g_body);
    g_to = to;
    g_until = seconds() + kPatience;
    g_going = true;
    ENTITY::FREEZE_ENTITY_POSITION(g_body, TRUE);
    return true;
}

void arrive(const Vector3& at, const char* message) {
    place(g_body, at);
    ENTITY::FREEZE_ENTITY_POSITION(g_body, FALSE);
    g_going = false;
    if (message) say(message);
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

void goToWaypoint() { toWaypoint(); }
void goBack() { undo(); }

menu::Page* page() {
    static menu::Page s_page;
    s_page.title = "Teleport";
    s_page.news = {"places"};
    s_page.fill = [](menu::Page& p) {
        p.button("To Waypoint", "Takes you, and the vehicle you're in, to the waypoint on your map.", toWaypoint);
        p.button("Back", "Takes you to where you were before the last teleport.", undo);
        p.open("Saved Places", places::saved(), "Save where you are, name it, and come back to it.").fresh = "places";
        p.open("Places", places::page(), "Shops, landmarks, beaches and more, by area or by name.");
    };
    return &s_page;
}

bool busy() { return g_going; }

bool toGround(const Vector3& at) { return go(at); }

bool toSpot(const Vector3& at, float heading, bool remember) {
    if (!go(at)) return false;
    g_exact = true;
    g_remember = remember;
    g_heading = heading;
    return true;
}

void tick(double now) {
    if (!g_going) return;
    if (!ENTITY::DOES_ENTITY_EXIST(g_body)) {
        g_going = false;
        return;
    }
    float z = 0;
    if (g_exact) {
        place(g_body, g_to);
        ENTITY::SET_ENTITY_ROTATION(g_body, game::vec(0, 0, g_heading), 2, TRUE);
        STREAMING::REQUEST_COLLISION_AT_COORD(g_to);
        // The road right under it has to be there, not just any ground.
        if (ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(g_body) && game::ground(game::vec(g_to.x, g_to.y, g_to.z + 2), &z) && g_to.z - z < 5) {
            if (g_remember) g_back = g_from;
            g_haveBack = g_haveBack || g_remember;
            return arrive(g_to, nullptr);
        }
        if (now > g_until) arrive(g_from, nullptr);
        return;
    }
    const Vector3 hold = game::vec(g_to.x, g_to.y, std::max(kHold, g_to.z + 20.f));
    place(g_body, hold);
    STREAMING::REQUEST_COLLISION_AT_COORD(hold);
    if (ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(g_body) && game::ground(game::vec(hold.x, hold.y, hold.z + 200.f), &z)) {
        g_back = g_from;
        g_haveBack = true;
        return arrive(game::vec(g_to.x, g_to.y, z + 1.2f), "Teleported");
    }
    if (now > g_until) arrive(g_from, "No ground found there: you're back where you were");
}

}  // namespace teleport
