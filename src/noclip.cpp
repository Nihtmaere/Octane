// Octane - Noclip: you, or the vehicle you're in, float through everything in the direction the camera looks.
#include "features.h"
#include "guard.h"
#include "pad.h"

#include <algorithm>
#include <cmath>

namespace noclip {
namespace {

constexpr float kPi = 3.14159265f;  // angles are in radians in this game

bool g_on = false;
bool g_floating = false;        // saved: a reload in the middle must not leave you frozen
int g_key = VK_PRIOR;           // Page Up
float g_speed = 20.f;           // metres a second
enum { kHidden, kSeeThrough, kNormal };
int g_look = kHidden;           // how you are drawn meanwhile: moving a character about this way is heavy work for the game
int g_shown = kNormal;          // how you are drawn now
Entity g_body;
Vector3 g_at, g_velocity;
double g_last = 0, g_again = 0;

// Our own camera, circling you. The game's one stays behind you while you are moved around, so the right stick can't turn it; as
// soon as you push that stick, this one takes over until Noclip ends.
struct Orbit {
    int cam = 0;
    bool failed = false;
    float yaw = 0, pitch = 0, distance = 4, height = 0.6f;
} g_orbit;

Vector3 facing(float yaw, float pitch) {
    return game::vec(-std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch));
}

Vector3 focus() { return game::vec(g_at.x, g_at.y, g_at.z + g_orbit.height); }
Vector3 eyeOfOrbit() {
    const Vector3 f = facing(g_orbit.yaw, g_orbit.pitch), at = focus();
    return game::vec(at.x - f.x * g_orbit.distance, at.y - f.y * g_orbit.distance, at.z - f.z * g_orbit.distance);
}

void stopOrbit() {
    if (!g_orbit.cam) return;
    CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
    CAM::DESTROY_CAM(g_orbit.cam, FALSE);
    g_orbit.cam = 0;
}

void startOrbit() {
    const bool car = game::myVehicle().valid();
    const Vector3 look = CAM::GET_GAMEPLAY_CAM_ROT(2), eye = CAM::GET_GAMEPLAY_CAM_COORD();
    const float dx = eye.x - g_at.x, dy = eye.y - g_at.y, dz = eye.z - g_at.z;
    g_orbit.yaw = look.z;
    g_orbit.pitch = std::clamp(look.x, -1.4f, 1.4f);
    g_orbit.height = car ? 1.2f : 0.6f;
    g_orbit.distance = std::clamp(std::sqrt(dx * dx + dy * dy + dz * dz), car ? 7.f : 3.5f, 30.f);  // planes are seen from further away
    g_orbit.cam = CAM::CREATE_CAMERA_WITH_PARAMS(joaat("DEFAULT_SCRIPTED_CAMERA"), eyeOfOrbit(), Vector3{}, 50.f, TRUE, 2);
    if (!CAM::DOES_CAM_EXIST(g_orbit.cam)) {
        g_orbit.cam = 0;
        g_orbit.failed = true;
        return note("noclip: the game made no camera for the right stick");
    }
    CAM::POINT_CAM_AT_COORD(g_orbit.cam, focus());
    CAM::SET_CAM_ACTIVE(g_orbit.cam, TRUE);
    CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
    note("noclip: the right stick has the camera");
}

// Even across the whole stick, and gentle near the middle.
void stick(SHORT rawX, SHORT rawY, float* x, float* y) {
    const float sx = float(rawX) / 32767.f, sy = float(rawY) / 32767.f, length = std::sqrt(sx * sx + sy * sy);
    if (length < 0.15f) return;
    const float strength = std::min(1.f, (length - 0.15f) / 0.8f);
    *x += sx / length * strength * strength;
    *y += sy / length * strength * strength;
}

void setFloating(const Entity& e, bool on) {
    ENTITY::FREEZE_ENTITY_POSITION(e, on);
    ENTITY::SET_ENTITY_COLLISION(e, !on, !on, FALSE);
}

void draw(const Entity& e, int look) {
    if (look == kSeeThrough) ENTITY::SET_ENTITY_ALPHA(e, 60, FALSE);
    else ENTITY::RESET_ENTITY_ALPHA(e);
    ENTITY::SET_ENTITY_VISIBLE(e, look != kHidden);
}

// You, and the vehicle you fly in.
void drawAll(int look) {
    const Ped me = game::me();
    if (g_body.valid() && ENTITY::DOES_ENTITY_EXIST(g_body)) draw(g_body, look);
    if (me.valid() && me != g_body) draw(me, look);
    g_shown = look;
}

// How smoothly the game runs, with Noclip and without, for the log.
struct Pace {
    int frames = 0;
    double time = 0, worst = 0;
    void add(double dt) { ++frames, time += dt, worst = std::max(worst, dt); }
    std::string text() const { return format("%.0f frames a second, slowest %.0f ms", time > 0 ? frames / time : 0., worst * 1000); }
} g_before, g_flying;

void release() {
    stopOrbit();
    if (g_body.valid()) {
        if (g_shown != kNormal) drawAll(kNormal);
        note("noclip: off, " + g_flying.text());
    }
    if (g_body.valid() && ENTITY::DOES_ENTITY_EXIST(g_body)) setFloating(g_body, false);
    g_body = Entity{};
    g_floating = false;
}

}  // namespace

void start() {
    config::bind("noclip.key", &g_key, 0, 254);
    config::bind("noclip.speed", &g_speed, 5.f, 200.f);
    config::bind("noclip.floating", &g_floating);
    config::bind("noclip.look", &g_look, kHidden, kNormal);
}

void row(menu::Page& page) {
    static menu::Page s_page;
    s_page.title = "Noclip";
    s_page.fill = [](menu::Page& p) {
        p.toggle("Noclip", &g_on, "Look where you want to go and push forward. Pad: left stick to fly, right stick to look, R2 up, L2 "
                 "down, hold cross (A) to go faster. Keyboard: W A S D, Space up, Ctrl down, Shift faster.");
        p.number("Speed", &g_speed, 5.f, 200.f, 5.f, "%.0f m/s", "How fast you fly. Faster is four times this.");
        p.choice("You Look", &g_look, {"Hidden", "See-through", "Normal"}, "How you and your vehicle are drawn while you fly. Hidden is the "
                 "lightest for the game.");
        p.button("Key", "Switches Noclip on and off without the menu.", [] {
            menu::askKey("Noclip", [](int code) { if (code) g_key = code; });
        }).value = [] { return menu::keyName(g_key); };
    };
    page.open("Noclip", &s_page, "Fly through walls, on foot or with your vehicle.").value = [] { return std::string(g_on ? "On" : "Off"); };
}

bool key(DWORD code) {
    if (!g_key || int(code) != g_key) return false;
    g_on = !g_on;
    return true;
}

void tick(double time) {
    static double s_frame = 0;
    const double frame = s_frame > 0 ? time - s_frame : 0;
    s_frame = time;
    if (frame > 0) (g_body.valid() ? g_flying : g_before).add(frame);
    if (!g_body.valid() && g_before.time > 10) g_before = Pace{};
    const Entity body = game::mover();
    if (g_floating && !g_on && !g_body.valid()) {  // left over from before a reload
        setFloating(body, false);
        draw(body, kNormal);
        draw(game::me(), kNormal);
        CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);  // our camera may have been left behind as well
        g_floating = false;
    }
    if (!g_on) {
        if (g_body.valid()) release();
        return;
    }
    if (body != g_body) {
        release();
        if (!body.valid()) return;
        g_body = body;
        note("noclip: on, before it " + g_before.text());
        g_flying = g_before = Pace{};
        g_at = game::position(body);
        g_velocity = Vector3{};
        g_floating = true;
        g_last = time;
        g_again = 0;
    }
    if (time >= g_again) {  // the game's scripts sometimes let go of you
        setFloating(body, true);
        g_again = time + 0.5;
    }
    if (g_look != g_shown) drawAll(g_look);
    const float dt = float(std::min(0.1, time - g_last));
    g_last = time;

    using hook::keyDown;
    float ahead = float(keyDown('W')) - float(keyDown('S')), side = float(keyDown('D')) - float(keyDown('A'));
    float up = float(keyDown(VK_SPACE)) - float(keyDown(VK_CONTROL));
    bool fast = keyDown(VK_SHIFT);
    if (ahead != 0 || side != 0 || up != 0 || fast) blockGameInput(VH_BLOCK_KEYBOARD);
    VhPad now{};
    float turn = 0, tilt = 0;
    if (pad::state(&now)) {
        stick(now.thumbLX, now.thumbLY, &side, &ahead);
        stick(now.thumbRX, now.thumbRY, &turn, &tilt);
        up += float(now.rightTrigger - now.leftTrigger) / 255.f;
        fast = fast || (!menu::isOpen() && (now.buttons & 0x1000));  // cross picks while the menu is open
    }
    if (!g_orbit.cam && !g_orbit.failed && (turn != 0 || tilt != 0)) startOrbit();
    guard::hold(guard::kButtons | guard::kTriggers | guard::kMove | (g_orbit.cam ? uint32_t(guard::kLook) : 0u));
    ahead = std::clamp(ahead, -1.f, 1.f);
    side = std::clamp(side, -1.f, 1.f);
    up = std::clamp(up, -1.f, 1.f);

    const Vector3 look = CAM::GET_GAMEPLAY_CAM_ROT(2);
    float yaw = look.z, pitch = look.x;
    if (g_orbit.cam) {
        yaw = g_orbit.yaw = std::remainder(g_orbit.yaw - turn * 2.8f * dt, 2 * kPi);
        pitch = g_orbit.pitch = std::clamp(g_orbit.pitch + tilt * 2.f * dt, -1.4f, 1.4f);
    }
    const Vector3 front = facing(yaw, pitch);
    const float speed = g_speed * (fast ? 4.f : 1.f);
    const float ease = std::min(1.f, dt * 10.f);  // a short start and stop instead of a jerk
    g_velocity.x += ((front.x * ahead + std::cos(yaw) * side) * speed - g_velocity.x) * ease;
    g_velocity.y += ((front.y * ahead + std::sin(yaw) * side) * speed - g_velocity.y) * ease;
    g_velocity.z += ((front.z * ahead + up) * speed - g_velocity.z) * ease;
    // Nothing is told twice: hanging still costs the game nothing.
    const bool moving = std::fabs(g_velocity.x) + std::fabs(g_velocity.y) + std::fabs(g_velocity.z) > 0.02f;
    static float s_yaw = 0, s_pitch = 0;
    static Entity s_told;
    const bool first = s_told != body, turned = first || std::fabs(yaw - s_yaw) + std::fabs(pitch - s_pitch) > 0.0005f;
    if (moving || first) {
        g_at.x += g_velocity.x * dt;
        g_at.y += g_velocity.y * dt;
        g_at.z += g_velocity.z * dt;
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(body, g_at, FALSE, FALSE, FALSE, -1.f);
    }
    if (turned) ENTITY::SET_ENTITY_ROTATION(body, game::vec(0, 0, yaw), 2, TRUE);  // upright, facing where you look
    if (turned) s_yaw = yaw, s_pitch = pitch, s_told = body;
    if (g_orbit.cam && (moving || turned)) {
        CAM::SET_CAM_COORD(g_orbit.cam, eyeOfOrbit(), FALSE);
        CAM::POINT_CAM_AT_COORD(g_orbit.cam, focus());
    }
}

}  // namespace noclip
