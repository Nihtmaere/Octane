// Octane - Rewind: hold a button and you, or the vehicle you drive, go back along the way you came, up to 30 seconds. Let go, and you
// carry on from there as fast as you were. Only you and the vehicle go back: traffic, police and everything else stay as they are.
#include "features.h"
#include "guard.h"
#include "rewind_logic.h"

#include <algorithm>
#include <cstring>

#ifdef OCTANE_TEST
bool testMission();
#endif

namespace goback {
namespace {

using logic::Moment;
using logic::Point;

constexpr double kWaitAtStart = 3;  // seconds you are held at the end of the tape before you go on, in case a release got lost
constexpr double kWaitForGround = 4;
constexpr uint32_t kPurple = 0x7B2CFFFF, kCyan = 0x19F0FFFF, kWhite = 0xF2F6FFFF, kDim = 0x9AA3B8FF;

logic::Tape g_tape;
Entity g_body;
float g_speed = 2;               // times as fast as it happened
bool g_floating = false;         // saved: a reload in the middle must not leave you frozen
bool g_back = false;             // going back right now
bool g_held = false;             // the button, last frame
double g_at = 0, g_rate = 0;     // where on the tape, and how fast it runs
double g_last = 0, g_again = 0, g_atStart = 0;
double g_landing = 0;            // until when you are held still for the ground to load; 0: not landing
int g_push = 0;                  // frames left in which your speed is given back
Point g_pushing;

// How smoothly the game runs meanwhile, for the log.
int g_frames = 0;
double g_time = 0, g_worst = 0;

Vector3 vec(const Point& p) { return game::vec(p.x, p.y, p.z); }
Point point(const Vector3& v) { return {v.x, v.y, v.z}; }

// The game has a function that sets "a mission is running" and none that tells. The setter is `cmp [flag], cl; je; mov [flag], cl; ret`:
// both name the flag's place, and it is only believed when they agree.
bool onMission() {
#ifdef OCTANE_TEST
    return testMission();
#else
    static const volatile uint8_t* const s_flag = []() -> const volatile uint8_t* {
        const auto base = static_cast<const uint8_t*>(getGameBase());
        const volatile uint8_t* flag = nullptr;
        if (base && getGameVersion() == 1794606036) {
            const uint8_t* code = base + 0x3E95DE0;
            int32_t compared = 0, written = 0;
            std::memcpy(&compared, code + 2, sizeof compared);
            std::memcpy(&written, code + 10, sizeof written);
            if (code[0] == 0x38 && code[1] == 0x0D && code[6] == 0x74 && code[7] == 0x06 && code[8] == 0x88 && code[9] == 0x0D &&
                code[14] == 0xC3 && compared == written + 8)
                flag = code + 6 + compared;
        }
        note(flag ? "rewind: off while a mission runs" : "rewind: this game build doesn't tell when a mission runs");
        return flag;
    }();
    return s_flag && *s_flag;
#endif
}

// What goes back: the vehicle you drive, or you on foot. Not a vehicle somebody else drives.
Entity subject() {
    const Vehicle v = game::myVehicle();
    if (!v.valid()) return game::me();
    return game::driving();
}

// Why there can be no rewind now; null: there can.
const char* refused(const Entity& body) {
    if (onMission()) return "No rewind during a mission";
    if (noclip::flying()) return "Turn Noclip off first";
    if (teleport::busy()) return "Not while you teleport";
    if (race::busy()) return "No rewind in a race";
    if (perf::busy()) return "No rewind during the performance test";
    if (!body.valid()) return "Only the driver can rewind";
    if (PED::IS_PED_DEAD_OR_DYING(game::me(), TRUE)) return "Too late for a rewind";
    if (body != game::me() && ENTITY::IS_ENTITY_DEAD(body)) return "This vehicle is beyond a rewind";
    if (ENTITY::IS_ENTITY_ATTACHED(body)) return "No rewind while something carries you";
    if (CAM::IS_SCREEN_FADED_OUT()) return "Not now";
    return nullptr;
}

bool isVehicle() { return g_body != game::me(); }
bool burst(const Vehicle& v) {
    for (int tyre = 0; tyre < 8; ++tyre) if (VEHICLE::IS_VEHICLE_TYRE_BURST(v, tyre, FALSE)) return true;
    return false;
}

void record(double now, double dt) {
    static Timer tyres{0.5};
    static bool s_burst = false;
    Moment m;
    m.at = point(game::position(g_body));
    // Another place all at once: a teleport, a cutscene or a loaded save. After a pause you are still where you were.
    if (!g_tape.empty() && logic::apart(g_tape.at(g_tape.end()).at, m.at) > (dt > 1 ? 3.f : 3.f + 150.f * float(dt))) g_tape.clear();
    m.turn = logic::fromAngles(point(ENTITY::GET_ENTITY_ROTATION(g_body, 2)));
    if (isVehicle()) {
        if (tyres.due(now) || g_tape.empty()) s_burst = burst(g_body);
        m.engine = VEHICLE::GET_VEHICLE_ENGINE_HEALTH(g_body);
        m.body = VEHICLE::GET_VEHICLE_BODY_HEALTH(g_body);
        m.burst = s_burst;
    }
    g_tape.add(std::min(dt, 0.1), m);
}

void setFloating(const Entity& e, bool on) {
    ENTITY::FREEZE_ENTITY_POSITION(e, on);
    ENTITY::SET_ENTITY_COLLISION(e, !on, !on, FALSE);
}

void place(const Moment& m) {
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(g_body, vec(m.at), FALSE, FALSE, FALSE, -1.f);
    ENTITY::SET_ENTITY_ROTATION(g_body, vec(logic::toAngles(m.turn)), 2, TRUE);
}

void begin(double now) {
    if (g_tape.length() < 0.5) return say("Nothing to rewind yet");
    g_back = g_floating = true;
    g_at = g_tape.end();
    g_rate = g_atStart = 0;
    g_again = now + 0.5;
    g_push = 0;
    g_frames = 0;
    g_time = g_worst = 0;
    if (!isVehicle() && PED::IS_PED_RAGDOLL(g_body)) TASK::CLEAR_PED_TASKS_IMMEDIATELY(g_body, TRUE, TRUE);  // on your feet again
    setFloating(g_body, true);
}

// What broke on the way is whole again, and what was broken before it is not.
void mend(const Moment& m) {
    if (!isVehicle()) return;
    const float engine = VEHICLE::GET_VEHICLE_ENGINE_HEALTH(g_body), body = VEHICLE::GET_VEHICLE_BODY_HEALTH(g_body);
    if (engine >= m.engine * 0.995f && body >= m.body * 0.995f && (m.burst || !burst(g_body))) return;
    VEHICLE::SET_VEHICLE_FIXED(g_body);
    VEHICLE::SET_VEHICLE_ENGINE_HEALTH(g_body, m.engine);
    VEHICLE::SET_VEHICLE_BODY_HEALTH(g_body, m.body);
    note("rewind: the damage of the way is undone");
}

void letGo() {
    if (ENTITY::DOES_ENTITY_EXIST(g_body)) {
        setFloating(g_body, false);
        g_push = 3;              // the game may take a frame to let go of it
    }
    g_floating = false;
    g_landing = 0;
}

void finish(double now) {
    g_back = false;
    const Moment m = g_tape.at(g_at);
    g_pushing = g_tape.speed(g_at);
    const double went = g_tape.end() - g_at;
    g_tape.cut(g_at);
    if (ENTITY::DOES_ENTITY_EXIST(g_body)) {
        place(m);
        mend(m);
    }
    note(format("rewind: %.1f s back %s, on at %.1f m/s, %.0f frames a second, slowest %.0f ms", went, isVehicle() ? "in a vehicle" : "on foot",
                logic::apart(g_pushing, {}), g_time > 0 ? g_frames / g_time : 0., g_worst * 1000));
    g_landing = now + kWaitForGround;
}

void draw() {
    const float w = 0.24f / hud::shape(), x = 0.5f - w / 2, y = 0.035f, line = 3 / 1080.f;
    const double length = std::max(0.1, g_tape.length());
    drawRect(x, y, w, 0.072f, 0x0B0B10D8);
    hud::write("REWIND", 0.5f, y + 0.020f, 0.016f, kDim);
    hud::write(format("-%.1f s", g_tape.end() - g_at), 0.5f, y + 0.046f, 0.028f, kWhite);
    drawRect(x, y + 0.072f - line, w, line, kPurple);
    drawRect(x, y + 0.072f - line, w * float((g_at - g_tape.start()) / length), line, kCyan);  // what is left of the tape
}

void goBack(double now, double dt, bool wanted) {
    if (!ENTITY::DOES_ENTITY_EXIST(g_body) || subject() != g_body) {  // it is gone, or you were taken out of it
        g_tape.clear();
        g_back = false;
        return letGo();
    }
    ++g_frames;
    g_time += dt;
    g_worst = std::max(g_worst, dt);
    if (onMission() || menu::isOpen() || noclip::flying() || teleport::busy() || PED::IS_PED_DEAD_OR_DYING(game::me(), TRUE)) wanted = false;
    if (g_at <= g_tape.start()) {
        if (!g_atStart) g_atStart = now;
        if (now - g_atStart > kWaitAtStart) wanted = false;
    }
    if (!wanted) return finish(now);
    dt = std::min(dt, 0.1);
    g_rate = std::min(double(g_speed), g_rate + g_speed * dt / 0.3);  // it winds up instead of jerking back
    g_at = std::max(g_tape.start(), g_at - g_rate * dt);
    if (now >= g_again) {        // the game's scripts sometimes let go of you
        setFloating(g_body, true);
        g_again = now + 0.5;
    }
    const Moment m = g_tape.at(g_at);
    place(m);
    STREAMING::REQUEST_COLLISION_AT_COORD(vec(m.at));
    guard::hold(guard::kButtons | guard::kTriggers | guard::kMove);
    blockGameInput(VH_BLOCK_KEYBOARD);
    draw();
}

}  // namespace

void start() {
    config::bind("rewind.speed", &g_speed, 1.f, 4.f);
    config::bind("rewind.floating", &g_floating);
}

void rows(menu::Page& p) {
    shortcuts::rewindRow(p);
    p.number("Rewind Speed", &g_speed, 1.f, 4.f, 0.5f, "%.1fx", "How fast you go back: 1x is as fast as it happened.");
}

void tick(double now) {
    const double dt = g_last > 0 ? now - g_last : 0;
    g_last = now;
    const bool held = shortcuts::rewindHeld(), pressed = held && !g_held;
    g_held = held;
    if (g_back) return goBack(now, dt, held);
    if (g_landing > 0) {
        if (now < g_landing && ENTITY::DOES_ENTITY_EXIST(g_body) && !ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(g_body)) return;
        letGo();
    }
    if (g_push > 0) {            // last, as turning a vehicle stops it
        --g_push;
        if (ENTITY::DOES_ENTITY_EXIST(g_body)) ENTITY::SET_ENTITY_VELOCITY(g_body, vec(g_pushing));
    }
    const Entity body = subject();
    if (g_floating) {            // left over from before a reload
        if (body.valid()) setFloating(body, false);
        g_floating = false;
    }
    if (!shortcuts::rewindSet()) return g_tape.clear();  // no button, no tape
    if (const char* why = refused(body)) {
        g_tape.clear();
        if (pressed) say(why);
        return;
    }
    if (body != g_body) {
        g_tape.clear();
        g_body = body;
        g_push = 0;
    }
    record(now, dt);
    if (pressed) begin(now);
}

}  // namespace goback
