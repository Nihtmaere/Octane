// Octane - Performance Test: 0-60 mph, 0-100 km/h, 0-100 mph and the quarter mile of the vehicle you drive, timed from a standstill
// on the game's clock, so slow motion doesn't change the times. A time falls between two frames: it is worked out from the speeds
// either side, as a stopwatch would have stopped.
#include "features.h"

#include <algorithm>
#include <cmath>

namespace perf {
namespace {

constexpr float kMph = 0.44704f;                      // metres a second
constexpr float kQuarter = 402.336f;                  // a quarter mile, in metres
constexpr float kMoving = 0.3f;                       // faster than this, the car has left
constexpr double kLongest = 60, kShowFor = 10;        // seconds
constexpr uint32_t kPurple = 0x7B2CFF00, kCyan = 0x19F0FF00, kGreen = 0x3CF5BE00, kWhite = 0xF2F6FF00, kDim = 0x9AA3B800;

struct Mark { const char* name; float speed; };       // a speed to time, in metres a second
const Mark kMarks[] = {{"0-60 mph", 60 * kMph}, {"0-100 km/h", 100 / 3.6f}, {"0-100 mph", 100 * kMph}};
constexpr int kMarkCount = 3;

struct Result {
    double marks[kMarkCount] = {-1, -1, -1};          // seconds; -1: not reached
    double quarter = -1;
    float trap = 0;                                   // the speed at the quarter mile
};

enum class State { Off, Waiting, Ready, Running, Done };
State g_state = State::Off;
Vehicle g_car;
uint64_t g_model = 0;
double g_go = 0, g_last = 0, g_doneAt = 0;           // the game's clock, seconds
float g_speed = 0, g_top = 0, g_dist = 0;
Result g_run, g_lastRun, g_best;
bool g_haveLast = false;

double gameClock() { return double(MISC::GET_GAME_TIMER()) / 1000.0; }
uint64_t modelOf(const Vehicle& v) { return vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, v); }  // its full model key
uint32_t tone(uint32_t color, double strength) { return color | uint32_t(std::clamp(strength, 0.0, 1.0) * 255); }
float down(float pixels) { return pixels / 1080.f; }

std::string timeText(double t) { return t < 0 ? std::string("-") : format("%.2f s", t); }
std::string speedText(float metres) {
    return speedo::metric() ? format("%.0f km/h", metres * 3.6f) : format("%.0f mph", metres / kMph);
}

void stop(const std::string& why) {
    g_state = State::Off;
    say("Performance test stopped: " + why);
}

void finish(double now) {
    g_state = State::Done;
    g_doneAt = now;
    g_lastRun = g_run;
    g_haveLast = true;
    for (int i = 0; i < kMarkCount; ++i)
        if (g_run.marks[i] >= 0 && (g_best.marks[i] < 0 || g_run.marks[i] < g_best.marks[i])) g_best.marks[i] = g_run.marks[i];
    if (g_run.quarter >= 0 && (g_best.quarter < 0 || g_run.quarter < g_best.quarter)) {
        g_best.quarter = g_run.quarter;
        g_best.trap = g_run.trap;
    }
    note(format("performance: %s %s, %s %s, %s %s, quarter mile %s at %.1f m/s", kMarks[0].name, timeText(g_run.marks[0]).c_str(),
                kMarks[1].name, timeText(g_run.marks[1]).c_str(), kMarks[2].name, timeText(g_run.marks[2]).c_str(),
                timeText(g_run.quarter).c_str(), g_run.trap));
}

void begin() {
    if (g_state == State::Waiting || g_state == State::Ready || g_state == State::Running) return stop("you stopped it");
    if (noclip::flying()) return say("Turn Noclip off first");
    const Vehicle v = game::driving();
    if (!v.valid()) return say("Drive a vehicle first");
    const uint64_t model = modelOf(v);
    if (v != g_car || model != g_model) g_best = Result{};  // bests are for one vehicle
    g_car = v;
    g_model = model;
    g_state = State::Waiting;
    say("Performance test: stop, close the menu, then go flat out");
}

void run(double now) {
    if (g_state == State::Off) return;
    if (g_state == State::Done) {
        if (now - g_doneAt > kShowFor) g_state = State::Off;
        return;
    }
    if (noclip::flying()) return stop("Noclip is on");
    if (game::driving() != g_car || !ENTITY::DOES_ENTITY_EXIST(g_car)) return stop("you left the vehicle");
    const float raw = ENTITY::GET_ENTITY_SPEED(g_car);
    const float speed = std::isfinite(raw) && raw >= 0 && raw < 1000 ? raw : g_speed;
    if (g_state == State::Waiting || g_state == State::Ready) {
        if (speed < kMoving) g_state = State::Ready;
        else if (g_state == State::Ready) {
            g_state = State::Running;
            g_run = Result{};
            g_go = g_last = now;
            g_speed = g_top = g_dist = 0;
        }
        if (g_state != State::Running) {
            g_speed = speed;
            return;
        }
    }
    const double dt = now - g_last;
    if (dt <= 0) return;  // paused: the game's clock stands still
    const double before = g_last - g_go;
    for (int i = 0; i < kMarkCount; ++i) {
        const float mark = kMarks[i].speed;
        if (g_run.marks[i] < 0 && speed >= mark) g_run.marks[i] = before + dt * std::clamp((mark - g_speed) / std::max(speed - g_speed, 0.001f), 0.f, 1.f);
    }
    const float step = float(dt) * (g_speed + speed) / 2;
    if (g_run.quarter < 0 && g_dist + step >= kQuarter) {
        const float part = std::clamp((kQuarter - g_dist) / std::max(step, 0.001f), 0.f, 1.f);
        g_run.quarter = before + dt * part;
        g_run.trap = g_speed + (speed - g_speed) * part;
    }
    g_dist += step;
    g_speed = speed;
    g_last = now;
    g_top = std::max(g_top, speed);
    const bool allDone = g_run.quarter >= 0 && g_run.marks[kMarkCount - 1] >= 0;
    const bool easing = g_run.quarter >= 0 && speed < g_top - 2.f;  // past the line, and braking or lifting off
    if (allDone || easing || now - g_go > kLongest || (now - g_go > 1 && speed < kMoving)) finish(now);
}

void draw(double now) {
    if (g_state == State::Off) return;
    const float w = 0.30f / hud::shape(), y = 0.035f, h = g_state == State::Running || g_state == State::Done ? 0.150f : 0.062f;
    drawRect(0.5f - w / 2, y, w, h, 0x0B0B10D8);
    drawRect(0.5f - w / 2, y, w / 2, down(3), tone(kPurple, 1));
    drawRect(0.5f, y, w / 2, down(3), tone(kCyan, 1));
    if (g_state == State::Waiting) return hud::write("STOP TO START THE TEST", 0.5f, y + 0.032f, 0.022f, tone(kWhite, 1));
    if (g_state == State::Ready) return hud::write("READY   GO FLAT OUT", 0.5f, y + 0.032f, 0.022f, tone(kGreen, std::fmod(now, 1.0) < 0.6 ? 1 : 0.5));
    const Result& r = g_run;
    const double t = g_state == State::Running ? now - g_go : r.quarter >= 0 ? r.quarter : g_last - g_go;
    hud::write(g_state == State::Done ? "RESULT" : "PERFORMANCE TEST", 0.5f, y + 0.020f, 0.016f, tone(kDim, 1));
    hud::write(format("%.2f", t), 0.5f, y + 0.050f, 0.036f, tone(kWhite, 1));
    float line = y + 0.084f;
    for (int i = 0; i < kMarkCount; ++i, line += 0.020f) {
        const bool best = g_state == State::Done && r.marks[i] >= 0 && r.marks[i] <= g_best.marks[i];
        hud::write(format("%s   %s", kMarks[i].name, timeText(r.marks[i]).c_str()), 0.5f, line, 0.017f, tone(best ? kGreen : r.marks[i] >= 0 ? kWhite : kDim, 1));
    }
    const std::string quarter = r.quarter >= 0 ? timeText(r.quarter) + " at " + speedText(r.trap) : format("%.0f m to go", std::max(0.f, kQuarter - g_dist));
    hud::write("1/4 mile   " + quarter, 0.5f, line, 0.017f, tone(r.quarter >= 0 ? kCyan : kDim, 1));
}

std::string resultText(const Result& r, int i) { return i < kMarkCount ? timeText(r.marks[i]) : r.quarter < 0 ? "-" : timeText(r.quarter) + ", " + speedText(r.trap); }

}  // namespace

bool busy() { return g_state == State::Waiting || g_state == State::Ready || g_state == State::Running; }

menu::Page* page() {
    static menu::Page s_page;
    s_page.title = "Performance Test";
    s_page.fill = [](menu::Page& p) {
        p.button("Start Test", "Stop, close the menu and go flat out: it times 0-60 mph, 0-100 km/h, 0-100 mph and the quarter mile. "
                 "Press again to stop it.", begin).value = [] {
            return g_state == State::Waiting || g_state == State::Ready ? std::string("waiting") : g_state == State::Running ? std::string("running") : std::string();
        };
        p.heading("Last run");
        const char* names[] = {"0-60 mph", "0-100 km/h", "0-100 mph", "Quarter Mile"};
        for (int i = 0; i <= kMarkCount; ++i) p.text(names[i], [i] { return g_haveLast ? resultText(g_lastRun, i) : std::string("-"); });
        p.heading("Best in this vehicle");
        for (int i = 0; i <= kMarkCount; ++i) p.text(names[i], [i] { return resultText(g_best, i); });
    };
    return &s_page;
}

void tick(double real) {
    static double s_clock = -1, s_moved = 0;
    const double now = gameClock();
    if (now != s_clock) s_moved = real;
    s_clock = now;
    run(now);
    if (real - s_moved < 0.3) draw(now);  // not over the pause menu
}

}  // namespace perf
