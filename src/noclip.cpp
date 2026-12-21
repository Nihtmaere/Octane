// Octane - Noclip: a camera of our own flies through everything. You, or the vehicle you're in, are hidden and brought along a few
// times a second, so the map around you stays loaded, and you are put where the camera is when it ends.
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
int g_combo = 0;                // a pad button that, with R1 / RB held, does the same; 0: none
float g_speed = 20.f;           // metres a second
Entity g_body;
Vector3 g_start, g_at, g_velocity;  // where the camera began and is
Vector3 g_placed;               // where the body was put last
float g_yaw = 0, g_pitch = 0;
int g_cam = 0;
bool g_stick = false;           // the right stick looks around; until a pad is seen, the game's camera (the mouse) does
double g_last = 0, g_again = 0, g_bring = 0;
double g_landing = 0;           // until when you are held still for the ground to load; 0: not landing

Vector3 facing(float yaw, float pitch) {
    return game::vec(-std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch));
}
float distance(const Vector3& a, const Vector3& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}
void lookAhead() {
    const Vector3 f = facing(g_yaw, g_pitch);
    CAM::POINT_CAM_AT_COORD(g_cam, game::vec(g_at.x + f.x * 20, g_at.y + f.y * 20, g_at.z + f.z * 20));
}

// Starts exactly where the game's camera is, so nothing jumps.
bool startCamera() {
    const Vector3 look = CAM::GET_GAMEPLAY_CAM_ROT(2);
    g_start = g_at = CAM::GET_GAMEPLAY_CAM_COORD();
    g_yaw = look.z;
    g_pitch = std::clamp(look.x, -1.5f, 1.5f);
    const float view = CAM::GET_GAMEPLAY_CAM_FOV();
    g_cam = CAM::CREATE_CAMERA_WITH_PARAMS(joaat("DEFAULT_SCRIPTED_CAMERA"), g_at, Vector3{}, view > 20 && view < 100 ? view : 50.f, TRUE, 2);
    if (!CAM::DOES_CAM_EXIST(g_cam)) {
        g_cam = 0;
        return false;
    }
    lookAhead();
    CAM::SET_CAM_ACTIVE(g_cam, TRUE);
    CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
    return true;
}

void stopCamera() {
    if (!g_cam) return;
    CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
    CAM::DESTROY_CAM(g_cam, FALSE);
    g_cam = 0;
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

// You, and the vehicle you fly in. A character that is drawn while it is moved about like this is heavy work for the game.
void show(const Entity& body, bool on) {
    const Ped me = game::me();
    if (ENTITY::DOES_ENTITY_EXIST(body)) ENTITY::SET_ENTITY_VISIBLE(body, on);
    if (me.valid() && me != body) ENTITY::SET_ENTITY_VISIBLE(me, on);
}

void bring() {
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(g_body, g_at, FALSE, FALSE, FALSE, -1.f);
    g_placed = g_at;
}

// How smoothly the game runs, with Noclip and without, for the log.
struct Pace {
    int frames = 0;
    double time = 0, worst = 0;
    void add(double dt) { ++frames, time += dt, worst = std::max(worst, dt); }
    std::string text() const { return format("%.0f frames a second, slowest %.0f ms", time > 0 ? frames / time : 0., worst * 1000); }
} g_before, g_flying;

void begin(const Entity& body, double time) {
    g_body = body;
    g_velocity = Vector3{};
    g_stick = false;
    g_landing = 0;
    if (!startCamera()) {
        g_on = false;
        g_body = Entity{};
        return say("The game made no camera for Noclip");
    }
    note("noclip: on, before it " + g_before.text());
    g_flying = g_before = Pace{};
    g_placed = g_at;
    g_floating = true;
    g_last = time;
    g_again = g_bring = 0;
    show(body, false);
}

void letGo() {
    if (ENTITY::DOES_ENTITY_EXIST(g_body)) setFloating(g_body, false);
    g_body = Entity{};
    g_floating = false;
    g_landing = 0;
}

// Off: you stand where the camera is, or where you were if it hardly moved. The ground may still be loading.
void land(double time) {
    if (distance(g_at, g_start) > 1 && ENTITY::DOES_ENTITY_EXIST(g_body)) {
        bring();
        ENTITY::SET_ENTITY_ROTATION(g_body, game::vec(0, 0, g_yaw), 2, TRUE);
    }
    show(g_body, true);
    stopCamera();
    g_landing = time + 4;
    note("noclip: off, " + g_flying.text());
}

}  // namespace

void start() {
    config::bind("noclip.key", &g_key, 0, 254);
    config::bind("noclip.combo", &g_combo, 0, 255);
    config::bind("noclip.speed", &g_speed, 5.f, 200.f);
    config::bind("noclip.floating", &g_floating);
}

bool flying() { return g_on; }

void rows(menu::Page& p) {
    static const char* const kHow[] = {
        "W A S D to fly, the mouse to look, Space up, Ctrl down, Shift to go faster.",
        "Left stick to fly, right stick to look, RT up, LT down, hold A to go faster.",
        "Left stick to fly, right stick to look, R2 up, L2 down, hold cross to go faster.",
    };
    p.toggle("Noclip", &g_on, std::string("The camera flies through walls, and you follow when you switch it off. ") + kHow[int(menu::input())]);
    p.number("Noclip Speed", &g_speed, 5.f, 200.f, 5.f, "%.0f m/s", "How fast you fly. Faster is four times this.");
    shortcutRows(p);
}

int keyCode() { return g_key; }
int combo() { return g_combo; }

void shortcutRows(menu::Page& p) {
    p.button("Noclip Key", "Switches Noclip on and off without the menu.", [] {
        menu::askKey("Noclip", [](int code) {
            if (!code || code == g_key) return;
            if (code == menu::menuKey()) return say("That key opens the menu");
            const std::string why = shortcuts::refused(code, false);
            if (!why.empty()) return say(why);
            g_key = code;
        });
    }).value = [] { return menu::keyName(g_key); };
    p.button("Noclip Combo", "Hold " + menu::padName(VK_GAMEPAD_RIGHT_SHOULDER) + " and press a button of your choice to switch "
             "Noclip on and off with the menu closed. The game doesn't get that button.", [] {
        menu::askCombo("Noclip", [](int code) {
            if (code == -1) return g_combo = 0, say("Noclip has no combo now");
            if (!code) return;
            if (code == VK_GAMEPAD_DPAD_LEFT) return say("That one opens the menu");
            if (code == VK_GAMEPAD_MENU || !guard::bitOf(DWORD(code))) return say("That button can't be part of a combo");
            const std::string why = shortcuts::refused(code, true);
            if (!why.empty() && code != g_combo) return say(why);
            g_combo = code;
        });
    }).value = [] { return g_combo ? menu::padName(VK_GAMEPAD_RIGHT_SHOULDER) + " + " + menu::padName(g_combo) : std::string("None"); };
}

bool key(DWORD code) {
    if (menu::isPad(code) ? !g_combo || int(code) != g_combo || !menu::shoulder() || menu::isOpen() : !g_key || int(code) != g_key)
        return false;
    g_on = !g_on;
    return true;
}

void tick(double time) {
    static double s_frame = 0;
    const double frame = s_frame > 0 ? time - s_frame : 0;
    s_frame = time;
    if (frame > 0) (g_cam ? g_flying : g_before).add(frame);
    if (!g_cam && g_before.time > 10) g_before = Pace{};

    const Entity body = game::mover();
    if (g_floating && !g_on && !g_body.valid()) {  // left over from before a reload
        setFloating(body, false);
        show(body, true);
        CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);  // our camera may have been left behind as well
        g_floating = false;
    }
    if (!g_on) {
        if (g_cam) land(time);
        if (g_landing > 0 && (time >= g_landing || !ENTITY::DOES_ENTITY_EXIST(g_body) || ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(g_body)))
            letGo();
        return;
    }
    if (!g_cam || body != g_body) {
        if (g_body.valid() && body != g_body) {  // the game took you out of the vehicle, or gave you another body
            show(g_body, true);
            stopCamera();
            letGo();
        }
        if (!body.valid()) return;
        begin(body, time);
        if (!g_cam) return;
    }
    if (time >= g_again) {  // the game's scripts sometimes let go of you
        setFloating(body, true);
        show(body, false);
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
    float turn = 0, tilt = 0;
    if (pad::state(&now)) {
        g_stick = true;
        stick(now.thumbLX, now.thumbLY, &side, &ahead);
        stick(now.thumbRX, now.thumbRY, &turn, &tilt);
        up += float(now.rightTrigger - now.leftTrigger) / 255.f;
        fast = fast || (!menu::isOpen() && (now.buttons & 0x1000));  // cross picks while the menu is open
    }
    guard::hold(guard::kButtons | guard::kTriggers | guard::kMove | guard::kLook);
    ahead = std::clamp(ahead, -1.f, 1.f);
    side = std::clamp(side, -1.f, 1.f);
    up = std::clamp(up, -1.f, 1.f);

    if (g_stick) {
        g_yaw = std::remainder(g_yaw - turn * 2.4f * dt, 2 * kPi);
        g_pitch = std::clamp(g_pitch + tilt * 1.8f * dt, -1.5f, 1.5f);
    } else {
        const Vector3 look = CAM::GET_GAMEPLAY_CAM_ROT(2);
        g_yaw = look.z;
        g_pitch = std::clamp(look.x, -1.5f, 1.5f);
    }
    const Vector3 front = facing(g_yaw, g_pitch);
    const float speed = g_speed * (fast ? 4.f : 1.f);
    const float ease = std::min(1.f, dt * 10.f);  // a short start and stop instead of a jerk
    g_velocity.x += ((front.x * ahead + std::cos(g_yaw) * side) * speed - g_velocity.x) * ease;
    g_velocity.y += ((front.y * ahead + std::sin(g_yaw) * side) * speed - g_velocity.y) * ease;
    g_velocity.z += ((front.z * ahead + up) * speed - g_velocity.z) * ease;
    g_at.x += g_velocity.x * dt;
    g_at.y += g_velocity.y * dt;
    g_at.z += g_velocity.z * dt;
    CAM::SET_CAM_COORD(g_cam, g_at, FALSE);
    lookAhead();
    if (time >= g_bring && distance(g_at, g_placed) > 1) {
        bring();
        g_bring = time + 0.4;
    }
}

}  // namespace noclip
