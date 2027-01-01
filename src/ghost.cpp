// Octane - the ghost of Street Races: your fastest run of a route drives it again beside you, as a see-through vehicle that nothing can
// touch. Octane\ghosts has one file per route and number of laps.
//   - The vehicle is a real one, held still by the game and put where it was, every frame, with nothing to bump into.
//   - It is made high above the start during the countdown, so that it can't push yours before it is out of its way.
#include "features.h"
#include "ghost_logic.h"

#include <filesystem>
#include <fstream>
#include <iterator>

namespace ghost {
namespace {

using logic::Ghost;
using logic::Moment;
using logic::Point;

constexpr float kAbove = 60.f;     // metres over the start, where it is made

bool g_on = true;
Ghost g_mine;                      // this run, as it is driven
Ghost g_best;                      // the one that drives along; not usable(): none
Vehicle g_car;
uint64_t g_id = 0;                 // the race and laps g_best is for
int g_laps = 0;
bool g_making = false;             // a later:: job is at work on g_car
bool g_wanted = false;             // it should be there. Dropped meanwhile, the job takes it away again
bool g_waiting = false;            // to be made as soon as later:: is free
double g_giveUp = 0;
int g_look = -1;                   // as it was last set
bool g_shown = false;
double g_again = 0;
Point g_at;
Vector3 g_start;
float g_heading = 0;

std::filesystem::path folder() { return std::filesystem::path(hook::home() + L"ghosts"); }
std::filesystem::path file(uint64_t id, int laps) { return folder() / format("%016llX-%d.txt", static_cast<unsigned long long>(id), laps); }

bool there() { return g_car.valid() && ENTITY::DOES_ENTITY_EXIST(g_car); }

void untouchable() {
    ENTITY::FREEZE_ENTITY_POSITION(g_car, TRUE);
    ENTITY::SET_ENTITY_COLLISION(g_car, FALSE, FALSE, FALSE);
}

void show(int look) {
    if (look == g_look) return;
    if ((look > 0) != g_shown) {
        g_shown = look > 0;
        ENTITY::SET_ENTITY_VISIBLE(g_car, g_shown);
    }
    if (look > 0) ENTITY::SET_ENTITY_ALPHA(g_car, look, FALSE);
    g_look = look;
}

void place(const Moment& m) {
    g_at = m.at;
    const Point turn = goback::logic::toAngles(m.turn);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(g_car, game::vec(m.at.x, m.at.y, m.at.z), FALSE, FALSE, FALSE, -1.f);
    ENTITY::SET_ENTITY_ROTATION(g_car, game::vec(turn.x, turn.y, turn.z), 2, TRUE);
}

void takeAway() {
    if (there()) spawner::erase(g_car);
    g_car = Vehicle();
    g_look = -1;
}

// In a later:: job.
void make() {
    const std::vector<uint32_t> parts = g_best.parts;
    const Vehicle v = spawner::create(g_best.car, game::vec(g_start.x, g_start.y, g_start.z + kAbove), g_heading);
    g_car = v;
    g_at = {g_start.x, g_start.y, g_start.z};  // until GO, not where the last one was
    if (there()) {
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(v, TRUE, TRUE);  // the game doesn't tidy it up when it is far away
        untouchable();
        ENTITY::SET_ENTITY_INVINCIBLE(v, TRUE);
        VEHICLE::SET_VEHICLE_DOORS_LOCKED(v, 2);
        g_shown = true;
        g_look = -1;
        show(logic::kLook);
        if (g_wanted && hook::canChangeParts() && !parts.empty()) {
            const int off = shop::wear(v, parts);
            note(format("ghost: dressed, %d parts differ", off));
            g_look = -1;                                       // new parts may come solid
        }
    } else {
        note("ghost: the game didn't make its vehicle");
        if (!g_waiting) g_wanted = false;
    }
    g_making = false;
    if (!g_wanted || g_waiting) takeAway();  // waiting: another race was started meanwhile, with a ghost of its own
}

void tryMaking(double now) {
    if (!g_waiting || g_making) return;
    if (now > g_giveUp) {
        g_waiting = false;
        return note("ghost: something else was being made, so none this time");
    }
    if (later::busy()) return;
    g_waiting = false;
    g_making = true;
    later::run(make);
}

}  // namespace

bool head(uint64_t id, int laps, Ghost* g, double* time) {
    std::ifstream in(file(id, laps), std::ios::binary);
    std::string line;
    if (!std::getline(in, line)) return false;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    return logic::readHead(line, g, time);
}

bool load(uint64_t id, int laps, Ghost* g) {
    std::ifstream in(file(id, laps), std::ios::binary);
    if (!in) return false;
    if (logic::read(std::string(std::istreambuf_iterator<char>(in), {}), g)) return true;
    note("ghost: its file is damaged, so none this time");
    return false;
}

void start() { config::bind("race.ghost", &g_on); }

void row(menu::Page& p) {
    p.toggle("Ghost", &g_on, "Your fastest run drives along as a see-through vehicle you can't bump into. A race gets its ghost the next time you finish it.").fresh = "ghost";
}

std::string about(uint64_t id, int laps) {
    Ghost g;
    double time = 0;
    return head(id, laps, &g, &time) ? race::logic::timeText(time) : std::string("None yet");
}

void forget(uint64_t id) {
    std::error_code wrong;
    for (int laps = 1; laps <= 20; ++laps) std::filesystem::remove(file(id, laps), wrong);
    if (g_id == id) drop();
}

void ready(uint64_t id, int laps, const Vector3& at, float heading, const Vehicle& mine) {
    g_mine = Ghost();
    g_mine.car = vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, mine);
    if (hook::canChangeParts()) g_mine.parts = hook::parts(mine);
    if (g_on && g_wanted && g_id == id && g_laps == laps && (g_making || there())) {  // the race again: it is still here
        if (there()) show(0);
        return;
    }
    drop();
    if (!g_on) return;
    if (!load(id, laps, &g_best)) return void(g_best = Ghost());
    g_id = id;
    g_laps = laps;
    g_start = at;
    g_heading = heading;
    g_wanted = g_waiting = true;
    g_giveUp = seconds() + 20;
}

void record(const Vehicle& mine, const Vector3& at, double time, bool last) {
    const Vector3 a = ENTITY::GET_ENTITY_ROTATION(mine, 2);
    g_mine.add({time, {at.x, at.y, at.z}, goback::logic::fromAngles({a.x, a.y, a.z})}, last);
}

void finished(uint64_t id, int laps, const std::string& carName) {
    g_mine.carName = carName;
    Ghost before;
    double time = 0;
    if (!g_mine.usable() || (head(id, laps, &before, &time) && time <= g_mine.time())) return;
    std::error_code wrong;
    std::filesystem::create_directories(folder(), wrong);
    if (keep(file(id, laps).wstring(), logic::write(g_mine))) note(format("ghost: this run is the one to beat, %d moments", int(g_mine.moments.size())));
    else say("Couldn't save the ghost");
}

void drop() {
    g_wanted = g_waiting = false;
    g_best = Ghost();
    g_id = 0;
    if (!g_making) takeAway();  // else the job does it
}

void tick(double now, double time, const Vector3& me) {
    tryMaking(now);
    if (g_wanted && !g_on) drop();
    if (!g_wanted || g_waiting || !g_best.usable() || !g_car.valid() || time < 0) return;
    if (!there()) {
        note("ghost: its vehicle is gone");
        return drop();
    }
    if (now >= g_again) {        // something may have let go of it
        untouchable();
        g_look = -1;
        g_again = now + 1;
    }
    place(g_best.at(time));
    show(time > g_best.time() + 3 ? 0 : logic::look(race::logic::dist(game::vec(g_at.x, g_at.y, g_at.z), me)));
}

bool is(const Vehicle& v) { return g_car.valid() && v == g_car; }

bool visible(Vector3* at) {
    if (!g_wanted || g_waiting || !g_shown || g_look <= 0 || !g_car.valid()) return false;
    *at = game::vec(g_at.x, g_at.y, g_at.z);
    return true;
}

}  // namespace ghost
