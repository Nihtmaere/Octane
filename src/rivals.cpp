// Octane - the rivals of Street Races: other drivers on your route. They know the road from your fastest run, the one the ghost drives.
//   - Near you they are real: a driver at the wheel is told, a few times a second, which point ahead to steer for and how fast to go.
//     He steers; the speed is held for him, as the game's drivers are slower than you and yours has parts and nitrous theirs doesn't.
//   - Far from you the game has no road under them. There they are held still and moved along the line, and let go again as you come near.
//   - They look for the traffic ahead of them and drive round it, or brake when there is no room.
//   - They start ahead of you, one behind the other: the road there is known to be free, what is behind the start line isn't.
#include "features.h"
#include "models.h"
#include "rivals_logic.h"

#include <cstring>

namespace rivals {
namespace {

using logic::Point;
using logic::Spot;

constexpr int kMost = 5;
constexpr float kFar = 220, kNear = 170;     // metres from you: held still beyond the one, let go within the other
constexpr double kOrder = 0.25;              // seconds between two orders to a driver
constexpr double kStuck = 3.5;               // seconds standing still, or upside down, before one is put back on the road
const char* const kNames[] = {"RICO", "VERA", "DUKE", "MARISOL", "ACE", "TANYA", "BISHOP", "LOLA", "CRUZ", "ROXY"};
const char* const kDrivers[] = {"a_m_y_aa_streetwear_casual_mixed_mid_00", "a_f_y_aa_streetwear_casual_mixed_mid_00",
                                "a_m_x_aa_motocrossrace_sport_mixed_mid_00", "a_f_x_aa_motocrossrace_sport_mixed_mid_00",
                                "a_m_x_aa_racewayambrosia_sport_mixed_mid_00"};
const char* const kNoWay[] = {"Planes", "Helicopters", "Boats", "Trailers"};

struct Rival {
    Vehicle car;
    Ped driver;
    std::string name;
    logic::Car now;
    float skill = 1;
    int index = 0;                           // 0: the nearest to you at the start
    bool held = false, out = false, done = false;
    double order = 0, slowSince = 0, doneAt = 0;
    Point aim;                               // of the last order
    float want = 0, pace = 0;                // the speed of the last order, and the one it is held at on the way there
    bool dodging = false;
    int dodges = 0;
    Point start;                             // where it stands until GO
    double braked = 0;
    float drove = 0, wanted = 0, seconds = 0, helped = 0;  // for the log: metres done and asked for, and for how long
};

int g_count = 0, g_level = 1, g_cars = 0;    // the settings; g_cars: 0 the same as yours, 1 sports cars
std::vector<Rival> g_all;
logic::Line g_line;
uint64_t g_id = 0, g_model = 0;              // what g_all was made for
int g_laps = 0, g_madeCars = 0;
float g_gap = 10;                            // metres between two of them at the start
bool g_wanted = false, g_waiting = false, g_making = false, g_toPlace = false;
unsigned g_round = 0;                        // a new one with every drop(): a job of an older one takes away what it made
double g_giveUp = 0, g_clock = 0;
float g_mine = 0;                            // how far along you are
int g_result = 0;
bool g_told = false;                         // how many vehicles there are, once a race
int g_seen = 0;                              // the most vehicles one of them saw at once, for the log

bool there(const Entity& e) { return e.valid() && ENTITY::DOES_ENTITY_EXIST(e); }
Vector3 vec(const Point& p) { return game::vec(p.x, p.y, p.z); }
Point point(const Vector3& v) { return {v.x, v.y, v.z}; }

void erase(const std::vector<Rival>& all) {
    const Vehicle inside = game::myVehicle();
    for (const Rival& r : all) {
        if (r.car.valid() && r.car == inside) {  // you took it: it is yours now
            Vehicle v = r.car;
            spawner::erase(r.driver);
            ENTITY::FREEZE_ENTITY_POSITION(v, FALSE);
            ENTITY::SET_VEHICLE_AS_NO_LONGER_NEEDED(reinterpret_cast<Any>(&v));
        } else {
            spawner::erase(r.driver);
            spawner::erase(r.car);
        }
    }
}

void hold(Rival& r, bool on) {
    ENTITY::FREEZE_ENTITY_POSITION(r.car, on);
    ENTITY::SET_ENTITY_COLLISION(r.car, !on, !on, FALSE);
    r.held = on;
}

void put(const Rival& r, const Spot& at, float up) {
    const Point turn = goback::logic::toAngles(at.turn);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(r.car, game::vec(at.at.x, at.at.y, at.at.z + up), FALSE, FALSE, FALSE, -1.f);
    ENTITY::SET_ENTITY_ROTATION(r.car, game::vec(turn.x, turn.y, turn.z), 2, TRUE);
}

void brake(const Rival& r) { TASK::TASK_VEHICLE_TEMP_ACTION(r.driver, r.car, 27, 4000); }  // a driver without any order brakes for good

void line(Rival& r) {  // on its place at the start
    r.now = {g_gap * float(r.index + 1), logic::lane(r.index), 0};
    r.done = r.dodging = false;
    r.dodges = 0;
    r.braked = 0;
    r.order = r.slowSince = r.doneAt = 0;
    r.want = r.pace = r.drove = r.wanted = r.seconds = r.helped = 0;
    hold(r, false);
    r.start = g_line.at(r.now.s, r.now.side).at;
    put(r, g_line.at(r.now.s, r.now.side), 0.4f);
    VEHICLE::SET_VEHICLE_FORWARD_SPEED(r.car, 0.f, FALSE);
    brake(r);
}

uint64_t pickModel(int i) {
    if (g_model) return g_model;
    const int sports = kKinds[0].count + kKinds[1].count;
    const int at = int((GetTickCount64() / 7 + uint64_t(i) * 7) % uint64_t(sports));
    return spawner::modelKey(at < kKinds[0].count ? kKinds[0].models[at].model : kKinds[1].models[at - kKinds[0].count].model);
}

// In a later:: job.
void make(unsigned round, int count) {
    std::vector<Rival> all;
    const int first = int(GetTickCount64() / 1000 % std::size(kNames));
    for (int i = 0; i < count && round == g_round; ++i) {
        Rival r;
        r.index = i;
        r.name = kNames[size_t(first + i) % std::size(kNames)];
        r.skill = logic::skill(g_level, i);
        const Spot at = g_line.at(g_gap * float(i + 1), logic::lane(i));
        const Vector3 spot = game::vec(at.at.x, at.at.y, at.at.z + 0.4f);
        const float heading = goback::logic::toAngles(at.turn).z;
        r.car = spawner::create(pickModel(i), spot, heading);
        if (!there(r.car)) {
            note("rivals: the game didn't make a vehicle");
            continue;
        }
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(r.car, TRUE, TRUE);  // the game doesn't tidy it up when it is far away
        for (size_t k = 0; k < std::size(kDrivers) && !there(r.driver); ++k)
            r.driver = spawner::person(spawner::modelKey(kDrivers[(size_t(i) + k) % std::size(kDrivers)]), game::vec(spot.x, spot.y, spot.z + 3), heading);
        if (!there(r.driver)) {
            note("rivals: the game didn't make a driver");
            spawner::erase(r.car);
            continue;
        }
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(r.driver, TRUE, TRUE);
        ENTITY::SET_ENTITY_VISIBLE(r.driver, TRUE);                  // ViceHook 0.9.0 leaves them hidden
        PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(r.driver, TRUE);  // shots and bumps don't make them run
        PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(r.driver, 1);
        PED::SET_DRIVER_ABILITY(r.driver, 1.f);
        PED::SET_DRIVER_RACING_MODIFIER(r.driver, 1.f);
        PED::SET_PED_INTO_VEHICLE(r.driver, r.car, -1);
        VEHICLE::SET_VEHICLE_ENGINE_ON(r.car, TRUE, TRUE, FALSE);
        brake(r);
        all.push_back(r);
    }
    g_making = false;
    if (round != g_round) return erase(all);
    g_all = all;
    g_toPlace = true;
    if (all.empty()) g_wanted = false, say("The rivals couldn't be made");
    note(format("rivals: %d of %d at the start, %.0f m to drive", int(all.size()), count, g_line.length()));
}

bool racer(const Vehicle& v) { return std::any_of(g_all.begin(), g_all.end(), [&](const Rival& r) { return r.car == v; }); }

// The traffic near you: one list for all of them, a few times a second. Not GET_CLOSEST_VEHICLE: that fails inside the game near some
// vehicles (1.0.2.1, 2026-12-31), and leaves out others.
struct Moving { Point at; float x = 0, y = 0; };  // metres a second, in the world
std::vector<Moving> g_traffic;
double g_looked = 0;

void look(double now, const Point& me, const Vehicle& mine) {
    if (now - g_looked < 0.1 && now >= g_looked) return;
    g_looked = now;
    g_traffic.clear();
    std::vector<Vehicle> all;
    const int count = hook::vehicles(&all);
    if (!g_told) g_told = true, note(count < 0 ? std::string("rivals: this ViceHook doesn't list the vehicles: they don't see the traffic") : format("rivals: %d vehicles around", count));
    for (const Vehicle& v : all) {
        if (!v.valid() || v == mine || racer(v) || ghost::is(v) || !there(v)) continue;
        Moving m;
        m.at = point(game::position(v));
        if (logic::apart(m.at, me) > kFar + 130) continue;
        const Vector3 own = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, v, TRUE);  // GET_ENTITY_SPEED_VECTOR, its own way round
        const float z = ENTITY::GET_ENTITY_ROTATION(v, 2).z;
        m.x = own.x * std::cos(z) - own.y * std::sin(z);
        m.y = own.x * std::sin(z) + own.y * std::cos(z);
        g_traffic.push_back(m);
    }
}

// Something that isn't racing stands or drives there.
bool taken(const Point& at, float within) {
    return std::any_of(g_traffic.begin(), g_traffic.end(), [&](const Moving& m) { return logic::apart(m.at, at) < within; });
}

// What of it is on the road ahead of r, or about to be.
std::vector<logic::Other> trafficOf(const Rival& r) {
    std::vector<logic::Other> list;
    const float sight = logic::sight(r.now.speed);
    const Point from = g_line.at(r.now.s).at;
    for (const Moving& m : g_traffic) {
        if (logic::apart(m.at, from) > sight + 10) continue;
        logic::Other o;
        o.s = g_line.find(m.at, r.now.s - 5, r.now.s + sight, &o.side);
        const Spot on = g_line.at(o.s);
        if (std::fabs(o.side) > 15 || logic::apart(m.at, on.at) > std::fabs(o.side) + 3 || std::fabs(m.at.z - on.at.z) > 4) continue;  // also: on a bridge, or under it
        const logic::Heading h = logic::ahead(on.turn);
        o.speed = m.x * h.x + m.y * h.y;
        o.across = m.x * h.y - m.y * h.x;
        list.push_back(o);
    }
    g_seen = std::max(g_seen, int(list.size()));
    return list;
}

// Before GO: on its place, whatever its driver was told before.
void wait(Rival& r, double now) {
    if (r.out || r.held || !there(r.car) || !there(r.driver)) return;
    if (now - r.braked > 1) r.braked = now, brake(r);
    const Point at = point(game::position(r.car));
    if (std::hypot(at.x - r.start.x, at.y - r.start.y) > 1.5f) {
        note(format("rivals: %s left before GO: back to its place", r.name.c_str()));
        put(r, g_line.at(r.now.s, r.now.side), 0.4f);
        VEHICLE::SET_VEHICLE_FORWARD_SPEED(r.car, 0.f, FALSE);
    } else if (!ENTITY::IS_ENTITY_IN_AIR(r.car) && ENTITY::GET_ENTITY_SPEED(r.car) > 0.05f) {
        VEHICLE::SET_VEHICLE_FORWARD_SPEED(r.car, 0.f, FALSE);
    }
}

// Puts it back on the road where it was, or further on when there is traffic. False: someone is in the way.
bool rescue(Rival& r, const Point& me) {
    float on = r.now.s + 3;
    for (int i = 0; i < 6 && taken(g_line.at(on).at, 6); ++i) on += 9;
    const Spot at = g_line.at(on, 0);
    if (logic::apart(at.at, me) < 12) return false;
    for (const Rival& o : g_all)
        if (&o != &r && !o.out && logic::apart(g_line.at(o.now.s, o.now.side).at, at.at) < 9) return false;
    note(format("rivals: %s is put back on the road at %.0f m of %.0f (%.1f m/s, wanted %.1f, %.1f m to the side%s)", r.name.c_str(), at.s, g_line.length(),
                r.now.speed, r.want, r.now.side, ENTITY::IS_ENTITY_UPSIDEDOWN(r.car) ? ", upside down" : ""));
    VEHICLE::SET_VEHICLE_FIXED(r.car);
    put(r, at, 0.4f);
    VEHICLE::SET_VEHICLE_FORWARD_SPEED(r.car, 8.f, FALSE);
    r.now.s = on;
    r.now.side = 0;
    r.pace = 8;
    r.slowSince = r.order = 0;
    return true;
}

// Every frame: at the speed it should have. Only on its wheels, and facing the way it should go.
void keepPace(Rival& r, const Point& at, float dt) {
    if (dt <= 0) return;
    r.drove += r.now.speed * dt;
    r.wanted += r.want * dt;
    r.seconds += dt;
    const float z = ENTITY::GET_ENTITY_ROTATION(r.car, 2).z, dx = r.aim.x - at.x, dy = r.aim.y - at.y;
    if (ENTITY::IS_ENTITY_IN_AIR(r.car) || ENTITY::IS_ENTITY_UPSIDEDOWN(r.car) || dy * std::cos(z) - dx * std::sin(z) < 0.7f * std::sqrt(dx * dx + dy * dy)) {
        r.pace = r.now.speed;
        return;
    }
    r.pace = logic::pace(r.pace, r.now.speed, r.want, dt);
    if (std::fabs(r.pace - r.now.speed) < 0.2f) return;
    r.helped += dt;
    VEHICLE::SET_VEHICLE_FORWARD_SPEED(r.car, r.pace, FALSE);
}

void tell(const Rival& r, const char* what) {
    const float t = std::max(0.1f, r.seconds);
    note(format("rivals: %s %s; near you %.0f s at %.1f m/s, wanted %.1f, helped %.0f%% of the time; went round traffic %d times, saw up to %d vehicles", r.name.c_str(), what, r.seconds, r.drove / t, r.wanted / t, r.helped / t * 100, r.dodges, g_seen));
}

void drive(Rival& r, double now, float dt, const Point& me, const logic::Car& mine, double time) {
    if (r.out) return;
    if (!there(r.car) || !there(r.driver) || ENTITY::IS_ENTITY_DEAD(r.car) || PED::IS_PED_DEAD_OR_DYING(r.driver, TRUE)) {
        r.out = true;
        return note(format("rivals: %s is out at %.0f m: %s", r.name.c_str(), r.now.s, !there(r.car) ? "no car" : !there(r.driver) ? "no driver" :
                           ENTITY::IS_ENTITY_DEAD(r.car) ? "the car is wrecked" : "the driver is dead"));
    }
    const float end = g_line.length();
    if (r.held) {
        if (!r.done || r.now.s < end + 25) r.now.s += (r.now.speed = std::max(8.f, g_line.at(r.now.s).speed * r.skill)) * dt;
        const Spot at = g_line.at(r.now.s, logic::lane(r.index));
        put(r, at, 0);
        float ground = 0;
        if (logic::apart(at.at, me) < kNear && game::ground(game::vec(at.at.x, at.at.y, at.at.z + 2), &ground) && at.at.z - ground < 5 &&
            (logic::apart(at.at, me) < kNear / 2 || !taken(at.at, 7))) {
            hold(r, false);
            VEHICLE::SET_VEHICLE_FORWARD_SPEED(r.car, r.now.speed, FALSE);
            r.pace = r.now.speed;
            r.order = r.slowSince = 0;
        }
    } else {
        const Point at = point(game::position(r.car));
        r.now.speed = ENTITY::GET_ENTITY_SPEED(r.car);
        if (!r.done) r.now.s = g_line.find(at, std::max(0.f, r.now.s - 15), r.now.s + 25 + r.now.speed, &r.now.side);
        const bool lost = logic::apart(at, g_line.at(r.now.s).at) > 30;
        if (!r.done && (lost || r.now.speed < 1 || ENTITY::IS_ENTITY_UPSIDEDOWN(r.car))) {
            if (r.slowSince <= 0) r.slowSince = now;
            if (now - r.slowSince > (lost ? 0.5 : kStuck) && rescue(r, me)) return;
        } else {
            r.slowSince = 0;
        }
        if (logic::apart(at, me) > kFar) return hold(r, true);
    }
    if (!r.done && r.now.s >= end) {
        r.done = true;
        r.doneAt = now;
        r.order = 0;
        tell(r, format("finished in %.2f s", time).c_str());
    }
    if (r.held) return;
    const Point at = point(game::position(r.car));
    if (now < r.order) {
        if (!r.done) keepPace(r, at, dt);
        return;
    }
    if (r.done && now - r.doneAt > 1.5) {
        r.order = now + 3;
        return brake(r);
    }
    r.order = now + kOrder;
    std::vector<logic::Car> others = {mine};
    for (const Rival& o : g_all) if (&o != &r && !o.out) others.push_back(o.now);
    const float s = r.done ? end + 40 : r.now.s + logic::Line::reach(r.now.speed);
    logic::Way way{logic::pass(r.now, logic::lane(r.index), others), r.done ? 15.f : logic::behind(r.now, g_line.speed(r.now.s, r.now.speed, r.skill), others)};
    way = logic::around(r.now, way.side, way.want, trafficOf(r), others, [&](float side) { return PATHFIND::IS_POINT_ON_ROAD(vec(g_line.at(s, side).at), r.car) != FALSE; });
    if (way.dodge && !r.dodging) ++r.dodges;
    r.dodging = way.dodge;
    const Spot to = g_line.at(s, way.side);
    r.want = way.want;
    r.aim = logic::beyond(at, to.at, r.want);
    TASK::TASK_VEHICLE_DRIVE_STRAIGHT_TO_POINT(r.driver, r.car, vec(r.aim), r.want, 2.f, 0, FALSE);
    if (!r.done) keepPace(r, at, dt);
}

bool known(uint64_t id, int laps) {
    ghost::logic::Ghost run;
    double time = 0;
    return ghost::head(id, laps, &run, &time);
}

std::string settingText() { return g_count ? format("%d", g_count) : std::string("Off"); }

void fill(menu::Page& p) {
    menu::Row& many = p.button("How Many", "They start ahead of you. A race gets its rivals once you have finished it: they learn the road from your fastest run.", {});
    many.turn = [](int by) { g_count = (g_count + by + kMost + 1) % (kMost + 1); };
    many.value = settingText;
    p.choice("Skill", &g_level, {"Easy", "Medium", "Hard"}, "How fast they are, measured by your own fastest run: well below it, close to it, or a little faster.");
    p.choice("Vehicles", &g_cars, {"Same as Yours", "Sports Cars"}, "What they drive: the model you're in, without your parts, or a mix of super and sports cars.");
}

}  // namespace

void start() {
    config::bind("race.rivals", &g_count, 0, kMost);
    config::bind("race.rivals_skill", &g_level, 0, 2);
    config::bind("race.rivals_vehicles", &g_cars, 0, 1);
}

void row(menu::Page& p) {
    static menu::Page s_page;
    s_page.title = "Rivals";
    s_page.fill = fill;
    menu::Row& row = p.open("Rivals", &s_page, "Other drivers to race against: how many, how good they are and what they drive.");
    row.value = settingText;
    row.fresh = "rivals";
}

std::string about(uint64_t id, int laps) { return !g_count ? "Off" : known(id, laps) ? format("%d", g_count) : std::string("After your first finish"); }

void ready(const race::logic::Race& race, int laps, const Vehicle& mine) {
    g_result = g_seen = 0;
    g_told = false;
    g_mine = 0;
    g_clock = 0;
    if (!g_count) return drop();
    const uint64_t yours = vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, mine);
    float room = 7;
    const std::string kind = spawner::kindOf(yours, &room);
    for (const char* no : kNoWay)
        if (kind == no) return drop(), say("Rivals only race on the road");
    const uint64_t model = g_cars == 0 ? yours : 0;
    ghost::logic::Ghost run;
    logic::Line road;
    if (!ghost::load(race.id, laps, &run)) return drop(), say("No rivals yet: finish this race once, so they know the road");
    if (!road.make(run, race, laps)) {
        drop();
        note("rivals: the fastest run doesn't pass every checkpoint once cleaned up");
        return say("The rivals can't follow your fastest run here");
    }
    const bool same = g_wanted && !g_waiting && !g_making && g_id == race.id && g_laps == laps && g_madeCars == g_cars && g_model == model && int(g_all.size()) == g_count &&
                      std::all_of(g_all.begin(), g_all.end(), [](const Rival& r) { return !r.out && there(r.car) && there(r.driver); });
    if (!same) drop();
    g_line = road;
    g_wanted = true;
    if (same) {  // the race again: they are still here
        for (Rival& r : g_all) r.skill = logic::skill(g_level, r.index);
        g_toPlace = true;
        return;
    }
    g_id = race.id;
    g_laps = laps;
    g_model = model;
    g_madeCars = g_cars;
    g_gap = g_cars ? 10 : room + 3;
    g_waiting = true;
    g_giveUp = seconds() + 25;
}

bool coming(double now) {
    if (!g_wanted) return false;
    if (now > g_giveUp && (g_waiting || g_making)) {
        drop();
        say("The rivals took too long: racing without them");
        return false;
    }
    if (g_waiting && !g_making && !later::busy()) {
        g_waiting = false;
        g_making = true;
        later::run([round = g_round, count = g_count] { make(round, count); });
    }
    if (g_waiting || g_making) return true;
    if (g_toPlace) {
        g_toPlace = false;
        for (Rival& r : g_all) {
            VEHICLE::SET_VEHICLE_FIXED(r.car);
            line(r);
        }
    }
    return false;
}

void tick(double now, double clock, double time, int passed, const Vehicle& mine) {
    if (!racing() || !there(mine)) return;
    const float dt = g_clock > 0 ? float(std::clamp(clock - g_clock, 0.0, 0.25)) : 0;
    g_clock = clock;
    if (time < 0) {
        for (Rival& r : g_all) wait(r, now);
        return;
    }
    logic::Car me;
    const Point at = point(game::position(mine));
    g_mine = me.s = g_line.find(at, g_line.gate(passed - 1), g_line.gate(passed), &me.side);
    me.speed = ENTITY::GET_ENTITY_SPEED(mine);
    look(now, at, mine);
    for (Rival& r : g_all) drive(r, now, dt, at, me, time);
}

void finished() {
    if (!racing()) return;
    g_result = 1 + int(std::count_if(g_all.begin(), g_all.end(), [](const Rival& r) { return r.done; }));
    note(format("rivals: you came in %d of %d", g_result, int(g_all.size()) + 1));
    for (const Rival& r : g_all) if (!r.done && !r.out) tell(r, format("is at %.0f m of %.0f", r.now.s, g_line.length()).c_str());
}

bool racing() { return g_wanted && !g_all.empty() && !g_waiting && !g_making; }
int field() { return int(g_all.size()) + 1; }

int place() {
    if (g_result) return g_result;
    return 1 + int(std::count_if(g_all.begin(), g_all.end(), [](const Rival& r) { return !r.out && (r.done || r.now.s > g_mine); }));
}

std::string placeText() { return logic::placeText(place()); }

void each(const std::function<void(const std::string&, const Vector3&)>& show) {
    if (!racing()) return;
    for (const Rival& r : g_all)
        if (!r.out && there(r.car)) show(r.name, game::position(r.car));
}

void drop() {
    ++g_round;
    g_wanted = g_waiting = g_toPlace = false;
    if (g_all.empty()) return;
    const std::vector<Rival> all = std::move(g_all);
    g_all.clear();
    erase(all);
}

}  // namespace rivals
