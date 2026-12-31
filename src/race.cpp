// Octane - Street Races: drive a route once to record it, then race it against the clock. The arithmetic (checkpoints, crossings,
// best times, races.txt) is race_logic.h.
//   - The vehicle is held on the start line by setting its speed to 0 until GO. Nothing is frozen, so nothing can stay frozen.
//   - Times come from the game's own clock, which stands while the game is paused, and are worked out between two frames: the frame
//     rate doesn't change them.
#include "features.h"
#include "race_logic.h"

#include <filesystem>
#include <fstream>

namespace race {
namespace {

using logic::Race;
using logic::Record;

enum class State { Idle, Recording, Placing, Countdown, Racing, Finished };
constexpr double kCountdown = 3, kShowSplit = 3, kShowResult = 10, kAway = 2;  // seconds; kAway: out of the driver's seat
constexpr float kPost = 8.f;           // metres from the middle of the road to each post; passing wider still counts
constexpr int kMaxLaps = 20;
constexpr uint32_t kPurple = 0x7B2CFF00, kCyan = 0x19F0FF00, kGreen = 0x3CF5BE00, kRed = 0xFF4D6D00, kWhite = 0xF2F6FF00, kDim = 0x9AA3B800;

std::vector<Race> g_races;
State g_state = State::Idle;
double g_since = 0;                    // when this state began
int g_shown = -1;                      // the race its page shows
int g_current = -1;                    // the one being run, or run last
int g_key = 0;
volatile bool g_keyPressed = false;    // by the key handler, for tick(): natives may only run there
int g_sure = 0;                        // which button was pressed once and wants a second press
double g_sureUntil = 0;

logic::Recorder g_recorder;
logic::Run g_run;
Record g_before;                       // the best time before this run (time 0: none)
bool g_newBest = false;
Vehicle g_car;
bool g_moving = false;                 // g_at and the clocks are of the frame before
Vector3 g_at;
double g_atTime = 0, g_atClock = 0;
double g_awaySince = 0, g_go = 0, g_clockMoved = 0;
double g_splitAt = 0, g_gap = 0;       // the last checkpoint, and how far behind the best run you were there
bool g_hasGap = false;
int g_marker = 0;                      // on the map
struct { Vector3 at, turn; float speed = 0; } g_checkpoint;  // you, as you passed the last one
bool g_missed = false;                 // you went by the next one
double g_returning = 0;                // until when you are held at the last one for the ground to load; 0: not going back
int g_returnFrames = 0, g_push = 0;    // g_push: frames left in which your speed is given back

bool valid(int i) { return i >= 0 && i < int(g_races.size()); }
bool running() { return g_state == State::Placing || g_state == State::Countdown || g_state == State::Racing; }
double gameClock() { return double(MISC::GET_GAME_TIMER()) / 1000.0; }
std::string lengthText(float m) { return m < 1000 ? format("%.0f m", m) : format("%.2f km", m / 1000); }
uint32_t tone(uint32_t color, double strength) { return color | uint32_t(std::clamp(strength, 0.0, 1.0) * 255); }

// ---- races.txt -----------------------------------------------------------------------------------------------------------------
std::filesystem::path file() { return std::filesystem::path(hook::home() + L"races.txt"); }
// Octane 1.x used Kerosene's folder, which is beside Octane's.
std::filesystem::path oldFile() { return std::filesystem::path(hook::home()).parent_path().parent_path() / L"Kerosene" / L"races.txt"; }

void save() {
    std::ofstream out(file(), std::ios::binary | std::ios::trunc);
    out << logic::write(g_races);
    out.close();
    if (!out) say("Couldn't save races.txt");
}

// Told apart by the moment they were made.
void number(Race& r) {
    static uint64_t s_last = 0;
    FILETIME t{};
    GetSystemTimeAsFileTime(&t);
    r.id = s_last = std::max(s_last + 1, uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime);
}

void load() {
    bool old = false;
    std::ifstream in(file(), std::ios::binary);
    if (!in) {  // Octane 1.x kept them in Kerosene's folder: yours come along, and the old file stays as it is
        in.open(oldFile(), std::ios::binary);
        old = bool(in);
    }
    std::vector<std::string> lines;
    for (std::string line; std::getline(in, line);) lines.push_back(line);
    int dropped = 0;
    g_races = logic::read(lines, &dropped);
    if (!g_races.empty() || dropped) note(format("race: %d loaded%s, %d damaged entries left out", int(g_races.size()), old ? " from Octane 1.x" : "", dropped));
    bool fresh = false;  // from before races had an id
    for (Race& r : g_races) if (!r.id) number(r), fresh = true;
    if ((old || fresh) && !g_races.empty()) save();
}

// ---- the marker on the map -----------------------------------------------------------------------------------------------------
void dropMarker() {
    if (!g_marker) return;
    alignas(16) uint64_t cell[2] = {uint64_t(uint32_t(g_marker)), 0};  // the native takes its address
    HUD::REMOVE_BLIP(reinterpret_cast<Any>(cell));
    g_marker = 0;
}

void mark(const Vector3& at) {
    if (g_marker && HUD::SET_BLIP_COORDS(g_marker, at)) return;
    dropMarker();
    g_marker = MAP::BLIP_ADD_FOR_COORDS(joaat("blip_style_waypoint"), at);
}

// ---- from one state to the next --------------------------------------------------------------------------------------------------
void become(State s) {
    g_state = s;
    g_since = seconds();
    g_awaySince = 0;
    g_moving = g_missed = false;
    g_returning = 0;
    g_push = 0;
    menu::refresh();
}

void stop(const char* why) {  // without a time
    if (!running()) return;
    dropMarker();
    ghost::drop();
    rivals::drop();
    g_run = logic::Run();
    become(State::Idle);
    say(std::string("Race stopped") + (why ? std::string(": ") + why : ""));
}

void discard(const char* why) {
    if (g_state != State::Recording) return;
    become(State::Idle);
    say(std::string("Recording discarded") + (why ? std::string(": ") + why : ""));
}

std::string freeName() {
    for (size_t n = g_races.size() + 1;; ++n) {
        const std::string name = format("Race %d", int(n));
        if (std::none_of(g_races.begin(), g_races.end(), [&name](const Race& r) { return r.name == name; })) return name;
    }
}

bool canDrive() {
    if (!game::driving().valid()) return say("Get in the driver's seat first"), false;
    if (noclip::flying()) return say("Turn Noclip off first"), false;
    if (teleport::busy()) return say("Still teleporting"), false;
    return true;
}

void record() {
    if (!canDrive()) return;
    const Vehicle v = game::driving();
    become(State::Recording);
    g_at = game::position(v);
    g_atTime = seconds();
    g_moving = true;
    g_recorder.start(g_at, ENTITY::GET_ENTITY_HEADING(v));
    say("Recording: drive your route, then pick Finish Recording");
}

void finishRecording() {
    Race r;
    const bool ok = g_recorder.finish(g_at, &r);
    become(State::Idle);
    if (!ok) return say(format("Too short for a race: drive at least %d m", int(logic::kMinLength)));
    r.name = freeName();
    number(r);
    g_races.push_back(r);
    save();
    note(format("race: recorded %s, %.0f m, %d checkpoints, %s", r.name.c_str(), r.length(), r.perLap(), r.loop ? "a circuit" : "point to point"));
    say(format("Saved %s: %s, %s", r.name.c_str(), r.loop ? "a circuit" : "point to point", lengthText(r.length()).c_str()));
}

void race(int index, bool again) {
    if (!valid(index) || !canDrive()) return;
    if (g_state == State::Recording) return say("Finish the recording first");
    const Race& r = g_races[size_t(index)];
    const Vehicle v = game::driving();
    if (!teleport::toSpot(r.gates[0].p, r.heading, !again)) return;
    dropMarker();
    g_current = index;
    g_car = v;
    g_run = logic::Run();
    g_run.race = &r;  // the list doesn't change while a race runs: see locked()
    g_run.laps = r.lapCount();
    const Record* best = r.best(g_run.laps);
    g_before = best ? *best : Record();
    g_splitAt = 0;
    g_newBest = false;
    rivals::ready(r, g_run.laps, v);
    ghost::ready(r.id, g_run.laps, r.gates[0].p, r.heading, v);
    become(State::Placing);
    menu::close();
}

// The clock goes on: missing one costs what it costs.
void backToCheckpoint() {
    if (g_state != State::Racing) return say(running() ? "The race hasn't begun yet" : "You're not in a race");
    if (g_returning > 0) return;
    const Vehicle v = game::driving();
    if (!v.valid() || v != g_car) return say("Get back in first");
    if (g_run.next() == 0) return race(g_current, true);  // none yet: the start line it is
    g_returning = seconds() + 4;
    g_returnFrames = 0;
    note(format("race: back to checkpoint %d%s", g_run.next(), g_missed ? ", the next one was missed" : ""));
    menu::close();
}

void finishRace() {
    Race& r = g_races[size_t(g_current)];
    Record mine;
    mine.laps = g_run.laps;
    mine.car = vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, g_car);  // the model's whole key
    mine.carName = spawner::nameOf(mine.car);
    if (mine.carName.empty()) mine.carName = "Another vehicle";
    mine.splits = g_run.splits;
    mine.time = g_run.splits.back();
    g_newBest = g_before.time <= 0 || mine.time < g_before.time;
    if (r.put(mine)) save();
    dropMarker();
    rivals::finished();
    ghost::finished(r.id, mine.laps, mine.carName);
    ghost::drop();
    note(format("race: %s finished in %.3f s, %d laps, %s%s", r.name.c_str(), mine.time, mine.laps, mine.carName.c_str(), g_newBest ? ", the best so far" : ""));
    become(State::Finished);
}

// ---- every frame ---------------------------------------------------------------------------------------------------------------
// Further than a vehicle gets in that time: you were teleported.
bool jumped(const Vector3& at, double now) { return g_moving && logic::dist(at, g_at) > 30.f + 200.f * float(std::max(0.0, now - g_atTime)); }

void tickRecording(double now) {
    const Vehicle v = game::driving();
    if (!v.valid()) {  // on foot for a moment: it goes on when you drive again, from about there
        g_awaySince = now;
        return;
    }
    const Vector3 at = game::position(v);
    const bool returned = g_awaySince > 0;
    g_awaySince = 0;
    if (returned ? logic::dist(at, g_at) > 100 : jumped(at, now)) return discard("you were moved somewhere else");
    g_at = at;
    g_atTime = now;
    g_recorder.add(at);
    if (g_recorder.full()) finishRecording();
}

void passed(double now) {
    const size_t i = g_run.splits.size() - 1;
    g_hasGap = g_before.splits.size() == size_t(g_run.race->total(g_run.laps));
    g_gap = g_hasGap ? g_run.splits[i] - g_before.splits[i] : 0;
    g_splitAt = now;
    if (g_run.done()) return finishRace();
    const logic::Gate& g = g_run.race->target(int(i));
    const Vector3 turn = ENTITY::GET_ENTITY_ROTATION(g_car, 2);
    const bool along = std::cos(turn.z) * g.dy - std::sin(turn.z) * g.dx > 0.7f;  // not in a spin
    g_checkpoint.at = game::position(g_car);
    g_checkpoint.turn = along ? game::vec(turn.x, 0, turn.z) : game::vec(0, 0, std::atan2(-g.dx, g.dy));
    g_checkpoint.speed = ENTITY::GET_ENTITY_SPEED(g_car);
    g_missed = false;
    mark(g_run.race->target(g_run.next()).p);
}

// On the line until GO. In the air speed 0 would stop the fall as well.
void hold(const Vehicle& v) {
    if (!ENTITY::IS_ENTITY_IN_AIR(v) && ENTITY::GET_ENTITY_SPEED(v) > 0.2f) VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, 0.f, FALSE);
}

// Put there every frame until the road is loaded, then let go as fast as you were.
void tickReturn(const Vehicle& v, double now) {
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(v, g_checkpoint.at, FALSE, FALSE, FALSE, -1.f);
    ENTITY::SET_ENTITY_ROTATION(v, g_checkpoint.turn, 2, TRUE);
    VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, 0.f, FALSE);
    STREAMING::REQUEST_COLLISION_AT_COORD(g_checkpoint.at);
    if (now < g_returning && (++g_returnFrames < 3 || !ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(v))) return;
    g_returning = 0;
    g_missed = false;
    g_push = 3;
}

void tickRun(double now) {
    if (noclip::flying()) return stop("Noclip is on");
    const Vehicle v = game::driving();
    const bool mine = v.valid() && v == g_car;
    if (g_state == State::Placing) {
        if (teleport::busy()) return;
        if (!mine) return stop("you left the vehicle");
        if (logic::dist2d(game::position(v), g_run.race->gates[0].p) > 15) return stop("the start didn't load");
        if (rivals::coming(now)) return hold(v);
        become(State::Countdown);
        g_go = gameClock() + kCountdown;
        g_clockMoved = now;
        mark(g_run.race->target(0).p);
    }
    if (!mine) {
        if (g_awaySince <= 0) g_awaySince = now;
        if (g_state == State::Countdown || now - g_awaySince > kAway) stop("you left the vehicle");
        return;
    }
    g_awaySince = 0;
    const double clock = gameClock();
    if (g_returning > 0 && !teleport::busy()) {
        if (g_atClock > 0 && clock < g_atClock - 1) return stop("the game was loaded again");
        if (clock <= g_atClock) return;  // paused
        tickReturn(v, now);
        rivals::tick(now, clock, clock - g_run.go, g_run.next(), v);
        ghost::tick(now, clock - g_run.go, g_checkpoint.at);
        g_clockMoved = now;
        g_atClock = clock;
        g_moving = false;                // where you were before doesn't count as driven
        return;
    }
    if (g_push > 0) {
        --g_push;
        VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, g_checkpoint.speed, FALSE);
    }
    const Vector3 at = game::position(v);
    if (teleport::busy() || jumped(at, now)) return stop("you were moved somewhere else");
    if (g_moving && clock < g_atClock - 1) return stop("the game was loaded again");
    if (g_moving && clock <= g_atClock) return;  // paused
    g_clockMoved = now;
    if (g_state == State::Countdown) {
        if (clock < g_go) {
            hold(v);
        } else {
            g_run.go = g_go;
            become(State::Racing);
        }
    } else if (g_moving) {
        const bool any = g_run.step(g_at, at, g_atClock, clock) > 0;
        if (g_run.done()) ghost::record(v, at, g_run.splits.back(), true);
        else ghost::record(v, at, clock - g_run.go, false);
        if (any) passed(now);
        if (g_state != State::Racing) return;
        const logic::Gate& gate = g_run.race->target(g_run.next());
        if (logic::wentBy(gate, g_at, at)) g_missed = true;
        else if (logic::past(gate, at) < 0) g_missed = false;  // on your way to it again
    }
    const double time = g_state == State::Racing ? clock - g_run.go : -1;
    rivals::tick(now, clock, time, g_run.next(), v);
    ghost::tick(now, time, at);
    g_at = at;
    g_atClock = clock;
    g_atTime = now;
    g_moving = true;
}

// ---- on the screen -------------------------------------------------------------------------------------------------------------
float across(float pixels) { return pixels / 1080.f / hud::shape(); }  // pixels of a 1080p window
float down(float pixels) { return pixels / 1080.f; }

void shadowed(const std::string& text, float x, float middle, float size, uint32_t color, double strength) {
    hud::write(text, x + across(2), middle + down(2), size, tone(0, strength * 0.75));
    hud::write(text, x, middle, size, tone(color, strength));
}

void panel(float w, float y, float h) {
    drawRect(0.5f - w / 2, y, w, h, 0x0B0B10D8);
    drawRect(0.5f - w / 2, y, w / 2, down(3), tone(kPurple, 1));
    drawRect(0.5f, y, w / 2, down(3), tone(kCyan, 1));
}

bool onScreen(const Vector3& at, float* x, float* y) {
    alignas(16) float sx[4] = {}, sy[4] = {};  // the game may write more than the float
    if (!GRAPHICS::GET_SCREEN_COORD_FROM_WORLD_COORD(at, reinterpret_cast<Any>(sx), reinterpret_cast<Any>(sy))) return false;
    *x = sx[0];
    *y = sy[0];
    return *x >= 0 && *x <= 1 && *y >= 0 && *y <= 1;
}

// A post on each side of the road, and a dotted line between their tops.
void drawGate(const logic::Gate& g, uint32_t color, double strength, const Vector3& from, bool named) {
    const float away = logic::dist(g.p, from), thick = std::clamp(500.f / std::max(20.f, away), 2.f, 9.f);
    float x[2], y[2];
    int seen = 0;
    for (int i = 0; i < 2; ++i) {
        const float side = i ? kPost : -kPost, px = g.p.x + g.dy * side, py = g.p.y - g.dx * side;
        float footX, footY;
        if (!onScreen(game::vec(px, py, g.p.z + 5.2f), &x[i], &y[i])) continue;
        ++seen;
        if (!onScreen(game::vec(px, py, g.p.z - 0.8f), &footX, &footY) || footY <= y[i]) continue;
        drawRect(x[i] - across(thick / 2 + 1), y[i], across(thick + 2), footY - y[i], tone(0, strength / 2));
        drawRect(x[i] - across(thick / 2), y[i], across(thick), footY - y[i], tone(color, strength));
    }
    if (seen < 2) return;
    constexpr int kDots = 21;
    for (int i = 0; i < kDots; ++i) {
        const float f = float(i) / float(kDots - 1);
        drawRect(x[0] + (x[1] - x[0]) * f - across(thick / 2), y[0] + (y[1] - y[0]) * f - down(thick / 2), across(thick), down(thick), tone(color, strength));
    }
    if (named) shadowed(lengthText(away), (x[0] + x[1]) / 2, std::min(y[0], y[1]) - 0.018f, 0.02f, kWhite, strength);
}

// Where the next checkpoint is from where you look: the middle of the strip is straight ahead.
void drawCompass(const Vector3& to, float y, float w) {
    const Vector3 eye = CAM::GET_FINAL_RENDERED_CAM_COORD();
    const float yaw = CAM::GET_FINAL_RENDERED_CAM_ROT(2).z, dx = to.x - eye.x, dy = to.y - eye.y;
    const float ahead = std::cos(yaw) * dy - std::sin(yaw) * dx, right = std::cos(yaw) * dx + std::sin(yaw) * dy;
    const float at = std::clamp(std::atan2(right, ahead) / 1.5707963f, -1.f, 1.f);
    drawRect(0.5f - w / 2, y, w, down(4), 0xFFFFFF30);
    drawRect(0.5f - across(1), y - down(2), across(2), down(8), 0xFFFFFF80);
    drawRect(0.5f + at * w / 2 - across(8), y - down(3), across(16), down(10), tone(kCyan, 1));
}

// Names over the others. The nearest one's is where it belongs; one that would cover it goes above.
struct Tag { std::string text; uint32_t color; float away, x, y; };
void drawTags(std::vector<Tag>& tags) {
    constexpr float kSize = 0.0165f, kLine = 0.021f;
    std::sort(tags.begin(), tags.end(), [](const Tag& a, const Tag& b) { return a.away < b.away; });
    for (size_t i = 0; i < tags.size(); ++i) {
        Tag& t = tags[i];
        for (bool again = true; again;) {
            again = false;
            for (size_t k = 0; k < i; ++k)
                if (std::fabs(t.y - tags[k].y) < kLine - 0.0001f && std::fabs(t.x - tags[k].x) < (hud::width(t.text, kSize) + hud::width(tags[k].text, kSize)) / 2 + 0.004f)
                    t.y = tags[k].y - kLine, again = true;
        }
        shadowed(t.text, t.x, t.y, kSize, t.color, 0.85);
    }
}

void drawRun(double now, float w, float y) {
    const Race& r = *g_run.race;
    const int next = g_run.next(), total = r.total(g_run.laps);
    const Vector3 me = game::position(g_car);
    if (next + 1 < total) drawGate(r.target(next + 1), kPurple, 0.4, me, false);
    drawGate(r.target(next), next + 1 == total ? kGreen : kCyan, 0.95, me, true);

    std::vector<Tag> tags;
    const auto tag = [&](const std::string& name, Vector3 at, uint32_t color) {
        Tag t{name + "   " + lengthText(logic::dist(at, me)), color, logic::dist(at, me), 0, 0};
        at.z += 2.2f;
        if (t.away > 10 && onScreen(at, &t.x, &t.y)) tags.push_back(t);
    };
    Vector3 ghostAt;
    if (ghost::visible(&ghostAt)) tag("GHOST", ghostAt, kCyan);
    rivals::each([&](const std::string& name, const Vector3& at) { tag(name, at, kWhite); });
    drawTags(tags);

    panel(w, y, 0.098f);
    if (rivals::racing()) hud::write(rivals::placeText() + format(" / %d", rivals::field()), 0.5f - w / 2 + 0.012f / hud::shape(), y + 0.020f, 0.020f, tone(kCyan, 1), 0);
    hud::write(logic::timeText(g_state == State::Racing ? gameClock() - g_run.go : 0.0), 0.5f, y + 0.032f, 0.046f, tone(kWhite, 1));
    std::string line = format("CHECKPOINT %d / %d", next % r.perLap() + 1, r.perLap());
    if (g_run.laps > 1) line = format("LAP %d / %d     ", next / r.perLap() + 1, g_run.laps) + line;
    hud::write(line, 0.5f, y + 0.068f, 0.0165f, tone(kDim, 1));
    drawCompass(r.target(next).p, y + 0.086f, w * 0.86f);

    if (g_splitAt > 0 && now - g_splitAt < kShowSplit)
        shadowed(logic::timeText(g_run.splits.back()) + (g_hasGap ? "   " + logic::gapText(g_gap) : std::string()), 0.5f, y + 0.122f, 0.026f,
                 !g_hasGap ? kWhite : g_gap < 0 ? kGreen : kRed, (kShowSplit - (now - g_splitAt)) * 2);
    if (g_missed && g_state == State::Racing) {
        const std::string how = shortcuts::shownFor(backToLast);
        shadowed("CHECKPOINT MISSED", 0.5f, y + 0.156f, 0.026f, kRed, 1);
        shadowed(how.empty() ? "Last Checkpoint takes you back: put it on a button in Settings > Shortcuts" : how + " takes you back to the last one", 0.5f, y + 0.182f, 0.0165f, kWhite, 1);
    }
    if (g_state == State::Countdown) {
        const double left = g_go - gameClock();
        const int n = std::clamp(int(std::ceil(left)), 1, int(kCountdown));
        const double f = std::clamp(left - double(n - 1), 0.0, 1.0);  // from 1 to 0 in each second
        shadowed(format("%d", n), 0.5f, 0.36f, 0.12f + 0.05f * float(f), n == 1 ? kCyan : kPurple, 0.35 + 0.65 * f);
    } else if (now - g_since < 1) {
        shadowed("GO!", 0.5f, 0.36f, 0.17f, kGreen, 1 - (now - g_since));
    }
}

void drawResult(float w, float y) {
    const double time = g_run.splits.back();
    panel(w, y, g_before.time > 0 ? 0.118f : 0.092f);
    hud::write((rivals::racing() ? rivals::placeText() + format(" OF %d     ", rivals::field()) : std::string()) + (g_newBest ? "NEW BEST TIME" : "FINISHED"), 0.5f, y + 0.022f, 0.02f, tone(g_newBest ? kGreen : kDim, 1));
    hud::write(logic::timeText(time), 0.5f, y + 0.060f, 0.048f, tone(kWhite, 1));
    if (g_before.time > 0)
        hud::write(logic::gapText(time - g_before.time) + "   Best " + logic::timeText(g_before.time), 0.5f, y + 0.100f, 0.018f, tone(time < g_before.time ? kGreen : kRed, 1));
}

void draw(double now) {
    const float shape = hud::shape(), w = 0.34f / shape, y = 0.035f;
    if (g_state == State::Finished) return drawResult(w, y);
    if (g_state == State::Recording) {
        panel(w, y, 0.050f);
        if (std::fmod(now, 1.0) < 0.6) drawRect(0.5f - w / 2 + 0.016f / shape, y + 0.020f, 0.012f / shape, 0.012f, tone(kRed, 1));
        return hud::write("RECORDING   " + lengthText(g_recorder.length()), 0.5f, y + 0.026f, 0.022f, tone(kWhite, 1));
    }
    if (g_state == State::Placing && !teleport::busy()) {
        panel(w, y, 0.050f);
        return hud::write("YOUR RIVALS ARE COMING", 0.5f, y + 0.026f, 0.022f, tone(kWhite, 1));
    }
    if ((g_state == State::Countdown || g_state == State::Racing) && now - g_clockMoved < 0.3) drawRun(now, w, y);  // not over the pause menu
}

// ---- the pages -----------------------------------------------------------------------------------------------------------------
// The list must not change under a running race.
bool locked() {
    if (g_state == State::Recording) return say("Finish the recording first"), true;
    if (running()) return say("Stop the race first"), true;
    return false;
}

bool sure(int what, const char* ask) {
    const double now = seconds();
    const bool yes = g_sure == what && now < g_sureUntil;
    g_sure = yes ? 0 : what;
    g_sureUntil = now + 3;
    if (!yes) say(ask);
    return yes;
}

menu::Naming g_naming;

void fillRename(menu::Page& p) {
    g_naming.fill(p, 20, [](const std::string& name) {
        if (!valid(g_shown)) return;
        g_races[size_t(g_shown)].name = name;
        save();
        menu::back();
    });
}

void fillRace(menu::Page& p) {
    static menu::Page s_rename;
    if (!valid(g_shown)) return;
    Race& r = g_races[size_t(g_shown)];
    p.title = r.name;
    p.button("Race", "Puts the vehicle you're driving on the start line and counts down from 3. Teleport > Back takes you back afterwards.", [] { race(g_shown, false); });
    if (r.loop) {
        menu::Row& laps = p.button("Laps", "How many times around. Each number of laps has its own best times.", {});
        laps.turn = [](int by) {
            if (locked()) return;
            int& n = g_races[size_t(g_shown)].laps;
            n = (n - 1 + by + kMaxLaps) % kMaxLaps + 1;
            save();
            menu::refresh();
        };
        laps.value = [] { return valid(g_shown) ? format("%d", g_races[size_t(g_shown)].laps) : std::string(); };
    }
    p.text(r.loop ? "Circuit" : "Point to point", [text = format("%s, %d checkpoints", lengthText(r.length()).c_str(), r.perLap())] { return text; });
    p.text("Ghost", [text = ghost::about(r.id, r.lapCount())] { return text; });
    p.text("Rivals", [text = rivals::about(r.id, r.lapCount())] { return text; });
    p.heading("Best times");
    std::vector<Record> best;
    for (const Record& x : r.records) if (x.laps == r.lapCount()) best.push_back(x);
    std::sort(best.begin(), best.end(), [](const Record& a, const Record& b) { return a.time < b.time; });
    if (best.empty()) p.text("None yet");
    for (size_t i = 0; i < best.size() && i < 5; ++i) {
        const std::string car = spawner::nameOf(best[i].car);
        p.text(format("%d. %s", int(i) + 1, (car.empty() ? best[i].carName : car).c_str()), [time = logic::timeText(best[i].time)] { return time; });
    }
    p.heading("This race");
    s_rename.title = "Rename";
    s_rename.fill = fillRename;
    p.open("Rename", &s_rename, "Give it another name.").pick = [] { g_naming.start(); };
    p.button("Clear Best Times", "Press twice. Forgets the best times and ghosts of this race, for every number of laps.", [] {
        if (locked() || !sure(1, "Press again to clear its best times")) return;
        g_races[size_t(g_shown)].records.clear();
        ghost::forget(g_races[size_t(g_shown)].id);
        save();
        menu::refresh();
    });
    p.button("Delete Race", "Press twice. The race, its best times and its ghosts are gone.", [] {
        if (locked() || !sure(2, "Press again to delete this race")) return;
        become(State::Idle);  // a result still on the screen belongs to the list
        g_run = logic::Run();
        say("Deleted " + g_races[size_t(g_shown)].name);
        ghost::forget(g_races[size_t(g_shown)].id);
        g_races.erase(g_races.begin() + g_shown);
        g_shown = g_current = -1;
        save();
        menu::back();
    });
}

void fill(menu::Page& p) {
    static menu::Page s_race;
    s_race.fill = fillRace;
    if (g_state == State::Recording) {
        p.button("Finish Recording", "Where you are now becomes the finish. Close to the start, going the same way, it becomes a circuit.", finishRecording)
            .value = [] { return lengthText(g_recorder.length()); };
        p.button("Discard Recording", "Stops without saving the route.", [] { discard(nullptr); });
    } else if (running()) {
        p.button("Last Checkpoint", "Back to the last one you passed, as fast as you were there. The clock goes on. For a button of its own: Settings > Shortcuts.", backToCheckpoint);
        p.button("Restart Race", "Back to the start line. For a button of its own: Settings > Shortcuts.", [] { race(g_current, true); });
        p.button("Stop Race", "Ends it without a time. Leaving the vehicle, teleporting and Noclip end it too.", [] { stop(nullptr); });
    } else {
        p.button("Record a Route", "Pick this at the start, in the driver's seat, then drive the route. Checkpoints go in by themselves.", record);
        if (valid(g_current)) p.button("Race Again", "The last race, from its start line.", [] { race(g_current, true); }).value = [] {
            return valid(g_current) ? g_races[size_t(g_current)].name : std::string();
        };
    }
    p.button("Race Key", "With the menu closed: finishes a recording, or puts you back on the start line of the last race.", [] {
        menu::askKey("races", [](int code) { if (code) g_key = code; });
    }).value = [] { return menu::keyName(g_key); };
    ghost::row(p);
    rivals::row(p);
    p.heading("Your races");
    if (g_races.empty()) p.text("None yet: record a route");
    for (size_t i = 0; i < g_races.size(); ++i) {
        const Race& r = g_races[i];
        const Record* best = r.best(r.lapCount());
        menu::Row& row = p.open(r.name, &s_race, format("%s, %s, %d checkpoints.", r.loop ? "Circuit" : "Point to point", lengthText(r.length()).c_str(), r.perLap()));
        row.pick = [i] { g_shown = int(i); };
        row.value = [text = best ? logic::timeText(best->time) : std::string("-")] { return text; };
    }
}

}  // namespace

void start() {
    config::bind("race.key", &g_key, 0, 254);
    load();
}

menu::Page* page() {
    static menu::Page s_page;
    s_page.title = "Street Races";
    s_page.news = {"ghost", "rivals"};
    s_page.fill = fill;
    return &s_page;
}

int keyCode() { return g_key; }

void restart() {
    if (valid(g_current)) race(g_current, true);
    else say("Pick a race in the menu first");
}
void backToLast() { backToCheckpoint(); }

bool busy() { return running() || g_state == State::Recording; }

bool key(DWORD code) {
    if (!g_key || int(code) != g_key) return false;
    g_keyPressed = true;
    return true;
}

void tick(double now) {
    if (g_keyPressed) {
        g_keyPressed = false;
        if (g_state == State::Recording) finishRecording();
        else restart();
    }
    if (g_state == State::Recording) tickRecording(now);
    else if (running()) tickRun(now);
    else if (g_state == State::Finished && now - g_since > kShowResult) g_state = State::Idle;
    if (g_state == State::Finished) {  // the others drive on to the finish
        const double clock = gameClock();
        rivals::tick(now, clock, clock - g_run.go, g_run.next(), g_car);
    }
    if (g_state == State::Idle || g_state == State::Recording) rivals::drop();
    if (g_state != State::Idle) draw(now);
}

}  // namespace race
