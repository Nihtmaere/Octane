// Octane - Noclip: you, or the vehicle you're in, float through everything in the direction the camera looks.
#include "features.h"
#include "guard.h"
#include "pad.h"

#include <algorithm>
#include <cmath>

namespace noclip {
namespace {

constexpr float kPi = 3.14159265f;

bool g_on = false;
bool g_floating = false;        // saved: a reload in the middle must not leave you frozen
int g_key = VK_PRIOR;           // Page Up
float g_speed = 20.f;           // metres a second
Entity g_body;
Vector3 g_at, g_velocity;
double g_last = 0, g_again = 0;
float g_unit = 1.f;             // what turns the camera's angles into radians: this game gives radians already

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

void release() {
    if (g_body.valid() && ENTITY::DOES_ENTITY_EXIST(g_body)) setFloating(g_body, false);
    g_body = Entity{};
    g_floating = false;
}

float apart(float a, float b) { return std::fabs(std::remainder(a - b, 2 * kPi)); }

// The camera looks at you, so where it stands shows which way it really faces: that settles whether its angles are in radians.
void learnUnit() {
    const Vector3 look = CAM::GET_GAMEPLAY_CAM_ROT(2), eye = CAM::GET_GAMEPLAY_CAM_COORD();
    const float dx = g_at.x - eye.x, dy = g_at.y - eye.y;
    if (dx * dx + dy * dy < 0.5f) return;  // first person: nothing to see from here
    const float yaw = std::atan2(-dx, dy);
    g_unit = apart(look.z, yaw) <= apart(look.z * kPi / 180, yaw) ? 1.f : kPi / 180;
    note(format("noclip: camera %.2f %.2f %.2f, seen from where it stands %.2f %.2f, taken as %s", look.x, look.y, look.z,
                std::atan2(g_at.z - eye.z, std::sqrt(dx * dx + dy * dy)), yaw, g_unit == 1.f ? "radians" : "degrees"));
}

}  // namespace

void start() {
    config::bind("noclip.key", &g_key, 0, 254);
    config::bind("noclip.speed", &g_speed, 5.f, 200.f);
    config::bind("noclip.floating", &g_floating);
}

void row(menu::Page& page) {
    static menu::Page s_page;
    s_page.title = "Noclip";
    s_page.fill = [](menu::Page& p) {
        p.toggle("Noclip", &g_on, "Look where you want to go and push forward. Pad: left stick, R2 up, L2 down, hold cross (A) to go "
                 "faster. Keyboard: W A S D, Space up, Ctrl down, Shift faster.");
        p.number("Speed", &g_speed, 5.f, 200.f, 5.f, "%.0f m/s", "How fast you fly. Faster is four times this.");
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
    const Entity body = game::mover();
    if (g_floating && !g_on && !g_body.valid()) {  // left over from before a reload
        setFloating(body, false);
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
        g_at = game::position(body);
        g_velocity = Vector3{};
        g_floating = true;
        g_last = time;
        g_again = 0;
        learnUnit();
    }
    if (time >= g_again) {  // the game's scripts sometimes let go of you
        setFloating(body, true);
        g_again = time + 0.5;
    }
    const float dt = float(std::min(0.1, time - g_last));
    g_last = time;

    using hook::keyDown;
    float ahead = float(keyDown('W')) - float(keyDown('S')), side = float(keyDown('D')) - float(keyDown('A'));
    float up = float(keyDown(VK_SPACE)) - float(keyDown(VK_CONTROL));
    bool fast = keyDown(VK_SHIFT);
    if (ahead != 0 || side != 0 || up != 0 || fast) blockGameInput(VH_BLOCK_KEYBOARD);
    VhPad now{};
    if (pad::state(&now)) {
        stick(now.thumbLX, now.thumbLY, &side, &ahead);
        up += float(now.rightTrigger - now.leftTrigger) / 255.f;
        fast = fast || (!menu::isOpen() && (now.buttons & 0x1000));  // cross picks while the menu is open
    }
    guard::hold(guard::kButtons | guard::kTriggers | guard::kMove);
    ahead = std::clamp(ahead, -1.f, 1.f);
    side = std::clamp(side, -1.f, 1.f);
    up = std::clamp(up, -1.f, 1.f);

    const Vector3 look = CAM::GET_GAMEPLAY_CAM_ROT(2);
    const float yaw = look.z * g_unit, pitch = look.x * g_unit, speed = g_speed * (fast ? 4.f : 1.f);
    const float ease = std::min(1.f, dt * 10.f);  // a short start and stop instead of a jerk
    g_velocity.x += ((-std::sin(yaw) * std::cos(pitch) * ahead + std::cos(yaw) * side) * speed - g_velocity.x) * ease;
    g_velocity.y += ((std::cos(yaw) * std::cos(pitch) * ahead + std::sin(yaw) * side) * speed - g_velocity.y) * ease;
    g_velocity.z += ((std::sin(pitch) * ahead + up) * speed - g_velocity.z) * ease;
    g_at.x += g_velocity.x * dt;
    g_at.y += g_velocity.y * dt;
    g_at.z += g_velocity.z * dt;
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(body, g_at, FALSE, FALSE, FALSE, -1.f);
    ENTITY::SET_ENTITY_ROTATION(body, game::vec(0, 0, yaw), 2, TRUE);  // upright, facing where you look
}

}  // namespace noclip
