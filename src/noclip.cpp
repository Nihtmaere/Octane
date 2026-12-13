// Octane - Noclip: you, or the vehicle you're in, float through everything in the direction the camera looks.
#include "features.h"
#include "pad.h"

#include <algorithm>
#include <cmath>

namespace noclip {
namespace {

bool g_on = false;
bool g_floating = false;        // saved: a reload in the middle must not leave you frozen
int g_key = VK_PRIOR;           // Page Up
float g_speed = 20.f;           // metres a second
Entity g_body;
Vector3 g_at;
double g_last = 0;

bool held(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }

bool gameInFront() {
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId();
}

float stick(SHORT raw) {
    const float v = float(raw) / 32767.f;
    return std::fabs(v) < 0.2f ? 0.f : std::clamp(v, -1.f, 1.f);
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
        p.toggle("Noclip", &g_on, "Fly through walls. W A S D or the left stick to move, Space up, Ctrl down, Shift faster.");
        p.number("Speed", &g_speed, 5.f, 200.f, 5.f, "%.0f m/s", "How fast you fly. Shift makes it four times faster.");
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
        g_floating = true;
        g_last = time;
        setFloating(body, true);
    }
    const float dt = float(std::min(0.1, time - g_last));
    g_last = time;

    float ahead = 0, side = 0, up = 0, speed = g_speed;
    if (gameInFront()) {
        ahead = float(held('W')) - float(held('S'));
        side = float(held('D')) - float(held('A'));
        up = float(held(VK_SPACE)) - float(held(VK_CONTROL));
        if (held(VK_SHIFT)) speed *= 4;
        VhPad now{};
        if (pad::state(&now)) {
            ahead = std::clamp(ahead + stick(now.thumbLY), -1.f, 1.f);
            side = std::clamp(side + stick(now.thumbLX), -1.f, 1.f);
            up = std::clamp(up + float(now.rightTrigger - now.leftTrigger) / 255.f, -1.f, 1.f);
        }
    }
    const Vector3 look = CAM::GET_GAMEPLAY_CAM_ROT(2);
    constexpr float kRad = 3.14159265f / 180.f;
    const float yaw = look.z * kRad, pitch = look.x * kRad;
    const float fx = -std::sin(yaw) * std::cos(pitch), fy = std::cos(yaw) * std::cos(pitch), fz = std::sin(pitch);
    const float step = speed * dt;
    g_at.x += (fx * ahead + std::cos(yaw) * side) * step;
    g_at.y += (fy * ahead + std::sin(yaw) * side) * step;
    g_at.z += (fz * ahead + up) * step;
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(body, g_at, FALSE, FALSE, FALSE, -1.f);
    ENTITY::SET_ENTITY_HEADING(body, look.z);
}

}  // namespace noclip
