// The whole trainer without the game: this file stands in for ViceHook.dll. Natives are answered from a table, keys are sent to
// the trainer's own handler, and what it draws is kept as text. Runs on GitHub with every build.
#include "../src/attach_logic.h"
#include "../src/colors.h"
#include "../src/common.h"
#include "../src/features.h"
#include "../src/guard.h"
#include "../src/look.h"
#include "../src/pad.h"
#include "../src/ghost_logic.h"
#include "../src/race_logic.h"
#include "../src/rivals_logic.h"
#include "../src/rewind_logic.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <sstream>
#include <vector>

extern double g_testClock;
BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved);

// ---- what you wear: a T-shirt, pants, shoes and hair ---------------------------------------------------------------------------------
namespace body {
constexpr uint32_t kVest = 0x63EEBFA8, kHair = 0x900, kTee = 0x101, kPants = 0x201, kShoes = 0x301;
std::vector<look::Worn> g_on = {{kHair, joaat("hair"), 0}, {kTee, joaat("tshirts"), 7}, {kPants, joaat("pants"), 0}, {kShoes, joaat("shoes"), 0}};
std::map<uint32_t, double> g_loading;
bool g_lucia = false;  // who you play
uint32_t g_stuck = 0;  // an item that loads, but doesn't go on
uint32_t place(uint32_t item) {
    switch (item) {
        case 0x110: return joaat("hoodies");
        case 0x120: return joaat("dress");
        case kPants: case 0x202: case 0x820C4204: return joaat("pants");
        case kShoes: return joaat("shoes");
        case 0x401: case 0x402: return joaat("hats");
        case kVest: case 0xAA9DECEF: return joaat("armortorso");
        case kHair: case 0x901: return joaat("hair");
        default: return joaat("tshirts");
    }
}
bool wears(uint32_t item) {
    return std::any_of(g_on.begin(), g_on.end(), [item](const look::Worn& w) { return w.item == item; });
}
void off(uint32_t item) {
    g_on.erase(std::remove_if(g_on.begin(), g_on.end(), [item](const look::Worn& w) { return w.item == item; }), g_on.end());
}
}  // namespace body
std::vector<look::Worn> testLook() { return body::g_on; }
bool testHasKey(uint32_t item) { return item != 0x103; }
bool testLoaded(uint32_t item) { return body::g_loading.count(item) && g_testClock > body::g_loading[item] + 0.3; }
void testLoad(uint32_t item) { if (item != 0x104) body::g_loading.emplace(item, g_testClock); }
void testClear(const std::vector<uint32_t>& categories) {
    auto& on = body::g_on;
    on.erase(std::remove_if(on.begin(), on.end(), [&](const look::Worn& w) { return std::count(categories.begin(), categories.end(), w.category); }), on.end());
}

namespace {

int g_failed = 0, g_passed = 0;
void check(bool ok, const char* what) {
    ++(ok ? g_passed : g_failed);
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

// ---- ViceHook -------------------------------------------------------------------------------------------------------------
using Cells = std::vector<uint64_t>;
std::map<uint64_t, std::function<void(const Cells&, uint64_t*)>> g_natives;
uint64_t g_id = 0, g_result[16];
Cells g_args;
std::vector<void (*)()> g_scripts;
KeyboardHandler g_keys = nullptr;
void* g_host = nullptr;
std::vector<void*> g_fibers;
std::vector<std::string> g_drawn, g_said, g_textures;
std::vector<std::string> g_strokes;  // this frame's drawing calls, for tools/picture.py

void CALLBACK fiberMain(void* script) { reinterpret_cast<void (*)()>(script)(); }

// ViceHook's window keeps its last picture while it is hidden, and shows it for a moment when it comes back.
int g_stale = 0, g_hidden = 0, g_blank = 0;
void overlay() {
    static bool s_shown = false;
    const bool empty = std::all_of(g_strokes.begin(), g_strokes.end(), [](const std::string& s) { return s.rfind("R\t0.000000\t0.000000\t0.000000\t0.000000", 0) == 0; });
    if (!g_strokes.empty()) g_blank = empty ? g_blank + 1 : 0;
    else if (s_shown) {
        ++g_hidden;
        if (g_blank < 20) ++g_stale;
    }
    s_shown = !g_strokes.empty();
}

void frames(int n) {
    for (int i = 0; i < n; ++i) {
        g_drawn.clear();
        g_strokes.clear();
        g_testClock += 1.0 / 60;
        for (void* f : g_fibers) SwitchToFiber(f);
        overlay();
    }
}
void tap(DWORD key) {
    g_keys(key, 1, 0, FALSE, FALSE, FALSE, FALSE);
    g_keys(key, 1, 0, FALSE, FALSE, TRUE, TRUE);
    frames(1);
}
// Where a text was written: false if it wasn't.
bool writtenAt(const char* text, float* x, float* y) {
    for (const std::string& s : g_strokes) {
        if (s[0] != 'T' || s.substr(s.rfind('\t') + 1) != text) continue;
        std::istringstream in(s.substr(2));
        in >> *x >> *y;
        return true;
    }
    return false;
}
bool drawn(const char* text) {
    for (const std::string& s : g_drawn) if (s == text) return true;
    return false;
}
bool saidAfter(size_t from, const char* text) {
    for (size_t i = from; i < g_said.size(); ++i) if (g_said[i] == text) return true;
    return false;
}
// The row the cursor is on: the one beside the bright edge.
std::string here();
int dots() {  // marks of new features
    int n = 0;
    for (const std::string& s : g_strokes) n += s[0] == 'R' && s.find("\t0.003500\t0.006200\t") != std::string::npos;
    return n;
}
std::string here() {
    float y = -1;
    for (const std::string& s : g_strokes) {
        std::istringstream in(s);
        char kind = 0;
        float left = 0, top = 0, width = 0;
        in >> kind >> left >> top >> width;
        if (kind == 'R' && std::fabs(width - 0.0025f) < 1e-5f) y = top;
        if (kind == 'T' && y >= 0 && top - y > 0.006f && top - y < 0.01f) return s.substr(s.rfind('\t') + 1);  // the first text in its row
    }
    return "";
}
// Moves to a row by its name.
void on(const char* label) {
    for (int i = 0; i < 90 && here() != label; ++i) tap(VK_DOWN);
    if (here() != label) check(false, format("no row called %s", label).c_str());
}
void pick(const char* label) { on(label); tap(VK_RETURN); }

bool pictured(const char* icon, bool bright = true) {  // a button in the footer
    for (const std::string& s : g_strokes) if (s[0] == 'I' && s.find(format("\\%s.png\t%s", icon, bright ? "1.0" : "0.3")) != std::string::npos) return true;
    return false;
}
bool savedFileHas(const char* text) {
    std::ifstream f(std::filesystem::path(hook::folder() + L"Octane\\saved_places.txt"), std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {}).find(text) != std::string::npos;
}
bool said(const char* text) {
    for (const std::string& s : g_said) if (s == text) return true;
    return false;
}

template <typename T>
T arg(const Cells& c, size_t i) {
    T v{};
    uint64_t raw[2] = {c.at(i), i + 1 < c.size() ? c[i + 1] : 0};
    std::memcpy(&v, raw, sizeof v);
    return v;
}
template <typename T>
void give(uint64_t* out, const T& v) { std::memcpy(out, &v, sizeof v); }

// ---- the world ---------------------------------------------------------------------------------------------------------------
float g_health[3] = {1, 0.9f, 0.8f};  // the car's engine, body and tank
uint32_t g_carProofs = 0x100;
VhPad g_padNow{};
int g_cash = 146;
int64_t g_bank = 50000;
bool g_cashRefused = false;
bool g_padOn = false;
bool g_visible = true;
int g_moves = 0;
Vector3 g_look, g_eye, g_camAt, g_camTo;
bool g_camOn = false;
const Entity kMe{0x11, 0x22}, kCar{0x33, 0x44};
Entity g_self = kMe;  // who you are: another after a load
std::vector<uint32_t> g_parts = {1, 2, 3, 0x8BC8BE8D};  // on every vehicle: a hood, a paint of two layers, a tracker
std::vector<uint32_t> g_carried;  // handguns, at most two
uint32_t g_hand = 0;
std::vector<uint64_t> g_spawned;  // model keys
int g_removed = 0;
Entity g_ride = {0x33, 0x44};     // the vehicle you are in while g_inCar
bool g_inCar = false, g_godMe = false, g_godCar = false, g_frozen = false, g_waypoint = false, g_loaded = false;
int g_fixed = 0, g_washed = 0, g_cleaned = 0, g_maxStars = 5;
float g_carSpeed = 0;
bool g_gameCam = true, g_cinematicCam = false;  // which of the game's cameras is shown
int g_room = 0;                 // the building the car is in, 0 for none
int g_clock = 5000, g_marks = 0;     // the game's clock in milliseconds; markers on the map
float g_held0 = 1;   // g_held0: the last speed the car was set to
Vector3 g_marked;
Vector3 g_pos;
struct { Vector3 at, turned; bool frozen = false, solid = true, visible = true; int look = 255, moves = 0; } g_ghost;  // the vehicle that isn't yours
Vehicle g_ghostCar;
bool isGhost(const Entity& e) { return e.valid() && e.a >= 0x100 && e != g_ride; }
// The vehicles of the rivals, by the first half of their reference: they do as their drivers are told, as the game's do. They need
// time to get faster, and slow down to stop at the point they are sent to.
struct Rolling { Vector3 at, to; float speed = 0, told = 0; bool frozen = false, solid = true; int orders = 0; };
std::map<uint64_t, Rolling> g_rolling;
int g_drivers = 0;
bool g_noDrivers = false, g_jammed = false;  // the game makes none; they stand still whatever they are told
void roll() {
    for (auto& [id, r] : g_rolling) {
        const float dx = r.to.x - r.at.x, dy = r.to.y - r.at.y, d = std::sqrt(dx * dx + dy * dy);
        if (r.frozen || g_jammed) continue;
        r.speed = std::max(0.f, r.speed + std::clamp(std::min(r.told, std::sqrt(20 * d)) - r.speed, -10.f / 60, 4.f / 60));
        if (d < 0.5f) continue;
        r.at.x += dx / d * r.speed / 60, r.at.y += dy / d * r.speed / 60;  // the ground keeps its height
    }
}
std::map<uint32_t, float> g_score;
int g_stars = 0, g_mostScore = 17010, g_raises = 0;  // the wanted level, the highest score, how often a level was set
bool g_noLowering = false, g_starsStuck = false;
int g_wantedCleared = 0, g_incidentGone = 0, g_heatCleared = 0, g_reportsCancelled = 0;  // Clear Wanted Level
// The story's script memory, as Training finds it: a character map with Jason and Lucia, and their records.
namespace fake {
uint8_t* g_arena = nullptr;
bool g_there = true;
constexpr uint64_t kType = 0x00007FF60ABC4750ull;
constexpr size_t kSize = 1 << 20;
std::map<int, std::map<int, int>> g_attr;  // a lead's id, an attribute: its rank
std::map<int, int> g_pedAttr;
std::vector<std::pair<uint32_t, int>> g_stats;  // the skill, the level
int32_t& field(int who, size_t at) { return *reinterpret_cast<int32_t*>(g_arena + (who ? 0x5000 : 0x4000) + 8 + at); }
template <class T> void put(size_t at, T v) { std::memcpy(g_arena + at, &v, sizeof v); }
void make() {
    if (!g_arena) g_arena = static_cast<uint8_t*>(VirtualAlloc(nullptr, kSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    std::memset(g_arena, 0, kSize);
    const uint64_t base = reinterpret_cast<uint64_t>(g_arena);
    put<uint64_t>(0x9000, kType);  // something else that starts the same: no map
    put<uint64_t>(0x1000, kType);
    put<uint32_t>(0x1008, 2);
    put<uint32_t>(0x100C, 4);
    put<uint64_t>(0x1010, 24);
    const uint32_t keys[2] = {0x072B3FF4, 0xD058819F}, scopes[2] = {0x25350E5C, 0xB3634B85};
    put<uint64_t>(0x1028 + 8, 0x1234);  // slot 0: someone else
    for (int who = 0; who < 2; ++who) {
        const size_t entry = 0x1028 + size_t(who ? 3 : 1) * 24, owner = who ? 0x3000u : 0x2000u, rec = who ? 0x5000u : 0x4000u;
        put<uint64_t>(entry + 8, keys[who]);
        put<uint64_t>(entry + 16, base + owner);
        put<uint32_t>(owner + 0x0C, keys[who]);
        put<uint32_t>(owner + 0x10, uint32_t(who));
        put<uint32_t>(owner + 0x14, scopes[who]);
        put<uint64_t>(owner + 0x50, base + rec);
        put<uint32_t>(rec + 8, keys[who]);
    }
    const int32_t jason[] = {6, 2, 0, 0, 1, 50, 2, 0, 10, 1, 2, 5}, lucia[] = {13, 1, 0, 0, 3, 0, 0, 3, 0, 0, 0, 0};
    for (int i = 0; i < 12; ++i) field(0, 4 + size_t(i) * 4) = jason[i], field(1, 4 + size_t(i) * 4) = lucia[i];
    g_attr = {{1, {{29, 60}, {30, 100}, {31, 100}}}, {2, {{29, 90}, {30, 130}, {31, 130}}}};
}
}  // namespace fake
std::map<uint32_t, int> g_condition;
float g_bondNow = 40;
float g_tank = 25, g_leastFuel = 0, g_focus = 4;  // a tank of 50, and a Focus meter of 13
bool g_hasFocus = true;
Entity g_fuelOf;
int g_myHealth = 200, g_myMost = 200;
float g_armor = 0;
bool g_vestWorks = true;
float armorRoom() { return g_vestWorks && (body::wears(body::kVest) || body::wears(0xAA9DECEF)) ? 150.f : 0.f; }  // only with a vest on
bool g_down = false;
float g_bottle = 0, g_nitrous = 0;  // its size, and what is left
float g_charge[3] = {0, 0, 0};       // an electric car's boost: what is left, its size, in use
bool g_boosting = false;
uint32_t g_inHands = 0;          // the gun in your hands, for the ammo
constexpr uint32_t kMolotov = 0x0B0B0B0B, kRocket = 0x0C0C0C0C;  // a thrown weapon, a one-shot launcher
int g_spare = 0, g_mostSpare = 200, g_spareSets = 0, g_offBike = 0;
bool g_noReload = false;
uint32_t g_weatherSet = 0;       // the last SET_WEATHER_TYPE: its type, now, persist and flags
int g_weatherNow = -1, g_weatherPersist = -1, g_weatherFlags = -1, g_persistCleared = 0;
uint32_t g_sky = 0x5ABC;         // the weather the game says it has
bool g_skyKnown = false;         // whether Octane knows where this build keeps its weather
int32_t g_skyNow[5] = {7, 7, -1, -1, -1};  // before, next, faded in, persistent, override: numbers of types
int32_t skyKind(uint32_t weather) { return int32_t(weather & 0xFFF); }
bool g_clockPaused = false;
int g_hour = 14, g_minute = 5;
float g_scale = 1, g_windSet = -5, g_carShare = 1, g_pedShare = 1;
Entity g_entering;               // the vehicle you are walking up to
int g_lockState = 2, g_immobilized = 2;  // the doors' lock (1: open), and the immobilizer's two flags still set
bool g_burst = false, g_onWheels = true;
float g_forward = 0;             // the car's speed along its nose
bool g_mission = false;
Vector3 g_turned, g_flung;       // how you, or the car, are turned; the speed given to it
int g_flings = 0;

bool g_places = true;            // the game says which weapon is where
uint32_t g_holster = 0;          // what is in a handgun's place
uint32_t g_phantom = 0;          // a weapon of your own that is carried in no place, and that the game keeps
int g_handed = 0;                // how often a weapon was given

// The gun in your hands as the game shows it: the parts on it. A part goes on a moment after it was asked for.
std::vector<uint32_t> g_gunParts;
uint64_t g_gunObject = 0x7100;
bool g_gunDeaf = false;          // the game takes no part
bool g_gunFull = false;          // it takes none while the gun has any
int g_partCalls = 0;
bool onGun(uint32_t part) { return std::count(g_gunParts.begin(), g_gunParts.end(), part) != 0; }

void stubs() {
    auto& n = g_natives;
    n[0x650F4A03C4C6F56Cull] = [](const Cells& a, uint64_t* r) { r[0] = g_inHands && a[2] == 0 ? g_gunObject : 0; r[1] = r[0] ? 7 : 0; };
    n[0x0BBE7D0D80981DB3ull] = [](const Cells& a, uint64_t* r) { r[0] = a[0] == g_gunObject && a[1] == 7 && onGun(uint32_t(a[2])); };
    n[0x6F96CA1470CDD36Dull] = [](const Cells& a, uint64_t* r) {
        ++g_partCalls;
        const auto* list = reinterpret_cast<const uint8_t*>(a[2]);
        for (uint32_t i = 0; i < *reinterpret_cast<const uint32_t*>(list + 0x08) && !g_gunDeaf; ++i) {
            const uint32_t part = *reinterpret_cast<const uint32_t*>(list + 0x28 + i * *reinterpret_cast<const uint32_t*>(list + 0x10));
            g_gunParts.erase(std::remove(g_gunParts.begin(), g_gunParts.end(), part), g_gunParts.end());
        }
        r[0] = 1;
    };
    n[0x7EB4D8252084C7E1ull] = [](const Cells& a, uint64_t* r) {  // read as the game's code does
        ++g_partCalls;
        const auto* list = reinterpret_cast<const uint8_t*>(a[2]);
        const uint32_t count = *reinterpret_cast<const uint32_t*>(list + 0x08), apart = *reinterpret_cast<const uint32_t*>(list + 0x10);
        for (uint32_t i = 0; i < count && !g_gunDeaf; ++i) {
            const uint32_t part = *reinterpret_cast<const uint32_t*>(list + 0x28 + i * apart);
            if (!onGun(part) && !(g_gunFull && !g_gunParts.empty())) g_gunParts.push_back(part);
        }
        r[0] = 1;
    };
    n[0x272EFAD142263DCAull] = [](const Cells&, uint64_t* r) { r[0] = onGun(0x68553697) || onGun(0x91F589DF); };
    n[0xCD94608B80152C74ull] = [](const Cells& a, uint64_t* r) { r[0] = uint32_t(a[2]) == 0x99 ? 0xA99 : 0; };
    n[0x85DF36CC23E9EDD3ull] = [](const Cells& a, uint64_t* r) { *reinterpret_cast<int*>(a[2]) = 200; r[0] = 1; };
    n[0xAA86B93EC62DDFCEull] = [](const Cells& a, uint64_t* r) { r[0] = a[2] == 0xA99 ? uint64_t(g_spare) : 0; };
    n[0xEE189281A02E1E0Full] = [](const Cells& a, uint64_t*) { ++g_spareSets; if (a[2] == 0xA99) g_spare = std::min(int(a[3]), g_mostSpare); };
    n[0x494358BE0455E1F9ull] = [](const Cells& a, uint64_t*) { g_noReload = a[2] != 0; };
    n[0xE4B883B7859ACA96ull] = [](const Cells& a, uint64_t*) { g_offBike = int(a[2]); };
    n[0x6B5AE56CDDA2D72Aull] = [](const Cells& a, uint64_t*) { g_fuelOf = arg<Entity>(a, 0); g_leastFuel = arg<float>(a, 2); g_tank = std::max(g_tank, g_leastFuel * 50); };
    n[0x9D3825FF88C2ACF0ull] = [](const Cells& a, uint64_t*) { *reinterpret_cast<float*>(a[2]) = 50; *reinterpret_cast<float*>(a[3]) = g_tank; };
    n[0x158C3F087DC97878ull] = [](const Cells&, uint64_t* r) { r[0] = uint64_t(g_myHealth); };
    n[0x9B2B5774602469A3ull] = [](const Cells& a, uint64_t* r) { give(r, int(a[2]) == 1 ? armorRoom() : 0.f); };
    n[0x8A0D044446E8FB87ull] = [](const Cells& a, uint64_t* r) { give(r, int(a[2]) == 1 ? std::min(g_armor, armorRoom()) : 0.f); };
    n[0xC3357AF4A6E5DEC9ull] = [](const Cells& a, uint64_t*) { if (int(a[3]) == 1) g_armor = std::min(arg<float>(a, 2), armorRoom()); };
    n[0x92E8F3C3EA28A89Full] = [](const Cells&, uint64_t* r) { r[0] = uint64_t(g_myMost); };
    n[0x5A5BA7E8701DD98Aull] = [](const Cells&, uint64_t*) { g_cleaned |= 1; };
    n[0x597BAD5A9A7A26AAull] = [](const Cells&, uint64_t*) { g_cleaned |= 2; };
    n[0x255BC181638DF889ull] = [](const Cells&, uint64_t*) { g_cleaned |= 4; };
    n[0x64F3F1110638A77Eull] = [](const Cells& a, uint64_t*) { if (arg<Entity>(a, 0) == kCar) g_washed |= 1; };
    n[0x4DBA312A4981EA48ull] = [](const Cells& a, uint64_t*) { if (arg<Entity>(a, 0) == kCar && arg<float>(a, 2) == 1.f) g_washed |= 2; };
    n[0x742054EA53D89812ull] = [](const Cells& a, uint64_t*) { g_myHealth = int(a[2]); };
    n[0x01F6A4A5A6E8B0E5ull] = [](const Cells& a, uint64_t*) { g_weatherSet = g_sky = uint32_t(a[0]); g_weatherNow = int(a[1]); g_weatherPersist = int(a[2]); g_weatherFlags = int(a[5]);
        g_skyNow[0] = g_skyNow[1] = skyKind(g_sky); g_skyNow[2] = -1; g_skyNow[3] = a[2] ? skyKind(g_sky) : -1; };
    n[0x9001C33C7F5C670Eull] = [](const Cells&, uint64_t*) { g_skyNow[4] = -1; };
    n[0xECE1B51627A201A3ull] = [](const Cells&, uint64_t*) { ++g_persistCleared; };
    n[0x09D5557CAEFDE2C9ull] = [](const Cells&, uint64_t* r) { r[0] = g_sky; };
    n[0x23FB56602FF3D27Dull] = [](const Cells& a, uint64_t*) { g_windSet = arg<float>(a, 0); };
    n[0x3D4E6E6637D30DF7ull] = [](const Cells&, uint64_t* r) { r[0] = uint64_t(g_hour); };
    n[0x47DC2440B1E9DDCEull] = [](const Cells&, uint64_t* r) { r[0] = uint64_t(g_minute); };
    n[0x04D21127C5AD3A60ull] = [](const Cells& a, uint64_t*) { g_hour = int(a[0]); g_minute = int(a[1]); };
    n[0x6D40C881B2E5A6F3ull] = [](const Cells& a, uint64_t*) { g_clockPaused = a[0] != 0; };
    n[0xAF7AB7A9697D509Full] = [](const Cells& a, uint64_t*) { g_scale = arg<float>(a, 0); };
    n[0x03D84ECC9F9C8B14ull] = [](const Cells& a, uint64_t*) { g_carShare = arg<float>(a, 0); };
    n[0x20E10293D13ADD21ull] = [](const Cells& a, uint64_t*) { g_pedShare = arg<float>(a, 0); };
    n[0x27C85A0306D96E51ull] = [](const Cells&, uint64_t* r) { give(r, g_entering); };
    n[0xF8A2AA2669087595ull] = [](const Cells& a, uint64_t*) { g_lockState = int(a[2]); };
    n[0xE0EF4FFB6A7C23C7ull] = [](const Cells& a, uint64_t*) { if (!a[2]) g_immobilized &= ~1; };
    n[0xEF7185CF3B34C7C6ull] = [](const Cells& a, uint64_t*) { if (!a[2]) g_immobilized &= ~2; };
    n[0x0522993D57192214ull] = [](const Cells& a, uint64_t* r) { r[0] = g_burst && a[2] == 1; };
    n[0xD69AB11FF2A2EE6Aull] = [](const Cells&, uint64_t* r) { r[0] = g_onWheels; };
    n[0x95BE623A0D24F67Eull] = [](const Cells& a, uint64_t* r) { if (g_rolling.count(a[0])) return give(r, game::vec(0, g_rolling[a[0]].speed, 0)); if (g_ghostCar.valid() && arg<Entity>(a, 0) == g_ghostCar) return give(r, Vector3{}); give(r, game::vec(0.1f, g_forward, 0)); };
    n[0x3CD34B701F635079ull] = [](const Cells& a, uint64_t* r) { give(r, isGhost(arg<Entity>(a, 0)) ? g_ghost.turned : g_turned); };
    n[0x0121BBE16337CEB2ull] = [](const Cells& a, uint64_t*) { (isGhost(arg<Entity>(a, 0)) ? g_ghost.turned : g_turned) = arg<Vector3>(a, 2); };
    n[0xF6BAC47309907DF6ull] = [](const Cells& a, uint64_t*) { if (g_rolling.count(a[0])) return void(g_rolling[a[0]].solid = a[2] != 0); if (isGhost(arg<Entity>(a, 0))) g_ghost.solid = a[2] != 0; };
    n[0xE2618458F20896D4ull] = [](const Cells& a, uint64_t*) { if (isGhost(arg<Entity>(a, 0))) g_ghost.look = int(a[2]), g_ghostCar = arg<Entity>(a, 0); };
    n[0x91692E90E3664484ull] = [](const Cells& a, uint64_t*) { ++g_flings; g_flung = arg<Vector3>(a, 2); };
    n[0xEB31C3C7A18DFDD6ull] = [](const Cells&, uint64_t* r) { give(r, 1.f / 60); };
    n[0x7736AFC7CCE82124ull] = [](const Cells&, uint64_t* r) { r[0] = g_down; };
    n[0xCAC43A3DF62352DDull] = [](const Cells&, uint64_t* r) { r[0] = g_bottle > 0; };
    n[0x6A3A984C13B3B0E7ull] = [](const Cells&, uint64_t* r) { r[0] = g_boosting; };
    n[0xF8608BD96BB7A1E7ull] = [](const Cells& a, uint64_t*) { g_nitrous = g_bottle * arg<float>(a, 2); };
    n[0xA062B76B21937A68ull] = [](const Cells& a, uint64_t* r) { r[0] = g_hasFocus && a[2] == 0; };
    n[0xCB46515410D66217ull] = [](const Cells&, uint64_t* r) { give(r, g_focus); };
    n[0x8C63A2329E25363Cull] = [](const Cells& a, uint64_t*) { if (a[2] == 0) g_focus = std::min(13.f, g_focus + std::min(7.f, arg<float>(a, 3))); };
    n[0x582C0998B0981713ull] = [](const Cells&, uint64_t* r) { r[0] = uint64_t(g_clock); };
    n[0x8F49AC9944BF22DDull] = [](const Cells&, uint64_t* r) { give(r, kMe); };
    n[0x09692FFDAAB262ACull] = [](const Cells& a, uint64_t* r) { r[0] = 5; ++g_marks; g_marked = arg<Vector3>(a, 1); };
    n[0x1DC2B631B0098B0Aull] = [](const Cells& a, uint64_t* r) { r[0] = 1; g_marked = arg<Vector3>(a, 1); };
    n[0xB8555AB50D3C3625ull] = [](const Cells& a, uint64_t*) { g_marks -= *reinterpret_cast<int*>(a[0]) == 5; };
    n[0x60ED09180606D50Bull] = [](const Cells& a, uint64_t*) { if (g_rolling.count(a[0])) { if (!g_jammed) g_rolling[a[0]].speed = arg<float>(a, 2); return; } g_held0 = arg<float>(a, 2); };
    n[0x3374F13934AF2850ull] = [](const Cells& a, uint64_t* r) {  // a camera 4 m up that looks north
        const Vector3 at = arg<Vector3>(a, 0);
        const float away = at.y - g_pos.y + 6, x = 0.5f + (at.x - g_pos.x) / away * 0.6f, y = 0.5f - (at.z - g_pos.z - 4) / away;
        std::memcpy(reinterpret_cast<void*>(a[2]), &x, 4);
        std::memcpy(reinterpret_cast<void*>(a[3]), &y, 4);
        r[0] = away > 1;
    };
    n[0x6471F11FF69D8A77ull] = [](const Cells&, uint64_t* r) { give(r, g_self); };
    n[0xE5D157829F6B52FEull] = [](const Cells&, uint64_t* r) { give(r, g_inCar ? g_ride : Entity{}); };
    n[0xD1F0E9882BD42914ull] = [](const Cells&, uint64_t* r) { r[0] = 1; };
    n[0x3BD903475A3C78C9ull] = [](const Cells& a, uint64_t*) { (arg<Entity>(a, 0) == kMe ? g_godMe : g_godCar) = a[2] != 0; };
    n[0x2BD74AAD0D65E791ull] = [](const Cells& a, uint64_t* r) { r[0] = (g_phantom && g_phantom == uint32_t(a[2])) || (g_holster && g_holster == uint32_t(a[2])); for (uint32_t w : g_carried) r[0] |= w == uint32_t(a[2]); };
    n[0xEA2BB98924C11E6Cull] = [](const Cells& a, uint64_t*) { if ((a[2] == 2 || a[2] == 3) && !g_carried.empty()) g_carried.pop_back(); };  // the newest goes
    n[0xAE6600DA1235EB35ull] = [](const Cells& a, uint64_t* r) {
        r[0] = uint32_t(a[0]) == kMolotov ? joaat("GROUP_THROWN") : uint32_t(a[0]) == kRocket ? joaat("GROUP_HEAVY") : joaat("GROUP_PISTOL");
    };
    n[0x15769D055C723003ull] = [](const Cells& a, uint64_t* r) { r[0] = uint32_t(a[2]) == kMolotov || uint32_t(a[2]) == kRocket ? 1 : 17; };
    n[0x465FE2ABC5781BB4ull] = [](const Cells& a, uint64_t* r) {
        if (a[3] == 0 && g_inHands) {
            *reinterpret_cast<uint32_t*>(a[2]) = g_inHands;
            r[0] = 1;
            return;
        }
        if (a[3] == 2 && g_holster) {
            *reinterpret_cast<uint32_t*>(a[2]) = g_holster;
            r[0] = 1;
            return;
        }
        const size_t i = a[3] == 9 ? 0 : a[3] == 10 ? 1 : 9;
        if (!g_places || i >= g_carried.size()) return;
        *reinterpret_cast<uint32_t*>(a[2]) = g_carried[i];
        r[0] = 1;
    };
    n[0xA71ADD9A96D61DDEull] = [](const Cells& a, uint64_t* r) { *reinterpret_cast<uint64_t*>(a[2]) = 0x100 + a[3]; r[0] = 1; };
    n[0x6E7EEB7AAE3C48EAull] = [](const Cells& a, uint64_t*) { g_carried.erase(g_carried.begin() + int(*reinterpret_cast<uint64_t*>(a[2]) - 0x109)); };
    n[0xAB6883F352096D4Dull] = [](const Cells& a, uint64_t*) { g_hand = uint32_t(a[2]); };
    n[0xF848F103C6D37271ull] = [](const Cells& a, uint64_t* r) { r[0] = a[0] != spawner::modelKey("thrax"); };
    n[0x622A2E49ED7C4747ull] = [](const Cells&, uint64_t* r) { r[0] = 1; };
    n[0x61E3F9C208A4F29Dull] = [](const Cells& a, uint64_t*) { if (arg<Entity>(a, 0).b == 0x55) return void(g_rolling[a[2]]); g_ride = arg<Entity>(a, 2); g_inCar = true; };
    n[0x42E65B68B32C7387ull] = [](const Cells& a, uint64_t*) { g_removed += reinterpret_cast<Entity*>(a[0])->valid(); };
    n[0xBC4DDF7E6F240053ull] = [](const Cells&, uint64_t* r) { give(r, g_health[0]); };
    n[0x81CC3E91BDEEC47Aull] = [](const Cells&, uint64_t* r) { give(r, g_health[1]); };
    n[0x92AF6741E1A564CAull] = [](const Cells&, uint64_t* r) { give(r, g_health[2]); };
    n[0x74B9AB107423A466ull] = [](const Cells& a, uint64_t*) { g_health[0] = arg<float>(a, 2); };
    n[0x0D73985FAA33551Bull] = [](const Cells& a, uint64_t*) { g_health[1] = arg<float>(a, 2); };
    n[0x1C4136B3954D6E71ull] = [](const Cells& a, uint64_t*) { g_health[2] = arg<float>(a, 2); };
    n[0x05EF7715930F2528ull] = [](const Cells&, uint64_t* r) { r[0] = g_carProofs; };
    n[0x9076F4470511F663ull] = [](const Cells& a, uint64_t*) { g_carProofs = uint32_t(a[2]); };
    n[0x0368842118780FA2ull] = [](const Cells& a, uint64_t* r) { r[0] = uint32_t(a[1]) == 0x7C407083 ? uint64_t(g_cash) : 0; };
    n[0x37B27ED0E86B4B03ull] = [](const Cells& a, uint64_t*) { (isGhost(arg<Entity>(a, 0)) ? g_ghost.visible : g_visible) = a[2] != 0; };
    n[0x33E80177B03DA5B6ull] = [](const Cells& a, uint64_t* r) {  // a piece of clothing: person, item and pack, the rest of its key
        const uint32_t item = uint32_t(a[2]);
        r[0] = testLoaded(item) && a[3] == 0xFF0F0001 && a[4] == 1;
        if (r[0] && item != body::g_stuck) body::g_on.push_back({item, body::place(item), uint32_t(a[2] >> 32)});
    };
    n[0xD91AA37E72B91618ull] = [](const Cells& a, uint64_t*) { body::off(uint32_t(a[2])); };
    n[0xCC9674C536710C5Cull] = [](const Cells& a, uint64_t* r) {  // a part's color: the main ones all around, from black
        const auto at = std::find(std::begin(kMainColors), std::end(kMainColors), uint32_t(a[0])) - std::begin(kMainColors);
        const int i = int(at) % 250, c[3] = {i * 7 % 256, i * 13 % 256, i * 29 % 256};
        for (size_t k = 0; k < 3; ++k) *reinterpret_cast<int*>(a[k + 1]) = c[k];
        r[0] = 1;
    };
    n[0x03AC94F6EDA40B54ull] = [](const Cells&, uint64_t* r) { r[0] = 1; };
    n[0x6DEF2C9A2589560Cull] = [](const Cells&, uint64_t* r) { r[0] = spawner::modelKey("vstr"); };
    n[0xA7D6A859FDAD2D4Aull] = [](const Cells&, uint64_t* r) { give(r, g_look); };
    n[0xD81D29F467466460ull] = [](const Cells&, uint64_t* r) { r[0] = 7; };
    n[0x89B028FBEAC52BA8ull] = [](const Cells& a, uint64_t* r) { r[0] = a[0] == 7; };
    n[0x1B6BD1B0CCD7EE98ull] = [](const Cells& a, uint64_t*) { g_camOn = a[0] != 0; };
    n[0x611B6219061182BEull] = [](const Cells& a, uint64_t*) { g_camAt = arg<Vector3>(a, 1); };
    n[0xE3C5BF3D6B74C6CBull] = [](const Cells& a, uint64_t*) { g_camTo = arg<Vector3>(a, 1); };
    n[0xF467A691A6ACDFDFull] = [](const Cells&, uint64_t* r) { give(r, g_eye); };
    n[0x562E51A9867EED7Dull] = [](const Cells&, uint64_t*) { ++g_fixed; };
    n[0x5ACC207E04945AEFull] = [](const Cells& a, uint64_t* r) {
        const auto it = g_rolling.find(a[0]);
        std::memcpy(r, it == g_rolling.end() ? &g_carSpeed : &it->second.speed, 4);
    };
    n[0x69A0F5D6F7600D04ull] = [](const Cells& a, uint64_t*) { Rolling& r = g_rolling[a[2]]; r.to = arg<Vector3>(a, 4); r.told = arg<float>(a, 6); ++r.orders; };
    n[0x4CC61ED63BD62311ull] = [](const Cells& a, uint64_t*) { Rolling& r = g_rolling[a[2]]; r.speed = r.told = 0; };
    n[0xB7CB1BED799F158Eull] = [](const Cells&, uint64_t* r) { r[0] = g_gameCam; };
    n[0xCE552407408387F8ull] = [](const Cells&, uint64_t* r) { r[0] = g_cinematicCam; };
    n[0xA89B909E4BE89767ull] = [](const Cells&, uint64_t* r) { r[0] = uint64_t(g_room); };
    n[0x1D4867B52FB3052Eull] = [](const Cells&, uint64_t* r) { r[0] = uint64_t(g_maxStars); };
    n[0x11DC91E6D75B42D3ull] = [](const Cells& a, uint64_t*) { g_maxStars = int(a[0]); g_stars = std::min(g_stars, g_maxStars); };
    n[0x294E68AB82610485ull] = [](const Cells& a, uint64_t*) { if (g_rolling.count(a[0])) return void(g_rolling[a[0]].frozen = a[2] != 0); (isGhost(arg<Entity>(a, 0)) ? g_ghost.frozen : g_frozen) = a[2] != 0; };
    n[0x6C660BB25792A0F9ull] = [](const Cells& a, uint64_t* r) { give(r, g_rolling.count(a[0]) ? g_rolling[a[0]].at : g_ghostCar.valid() && arg<Entity>(a, 0) == g_ghostCar && isGhost(g_ghostCar) ? g_ghost.at : g_pos); };
    n[0x53E25C7ADC65CCAEull] = [](const Cells& a, uint64_t*) {
        if (g_rolling.count(a[0])) return void(g_rolling[a[0]].at = arg<Vector3>(a, 2));
        if (isGhost(arg<Entity>(a, 0))) return ++g_ghost.moves, void(g_ghost.at = arg<Vector3>(a, 2));
        ++g_moves;
        g_pos = arg<Vector3>(a, 2);
    };
    n[0x3954A11BDFD4E440ull] = [](const Cells&, uint64_t* r) { r[0] = g_waypoint; };
    n[0x3C0878C4D64CF2F8ull] = [](const Cells&, uint64_t* r) { give(r, game::vec(500, 600, 0)); };
    n[0xAD4630A3414E9FF6ull] = [](const Cells&, uint64_t* r) { r[0] = g_loaded; };
    n[0x9CE61954D5D63565ull] = [](const Cells& a, uint64_t* r) {
        const float z = 12.5f;
        std::memcpy(reinterpret_cast<void*>(a[2]), &z, sizeof z);
        r[0] = 1;
    };
    n[0x0CDE8ACB5D22736Dull] = [](const Cells& a, uint64_t* r) { r[0] = uint32_t(a[0]) == 0x072B3FF4 ? 1 : uint32_t(a[0]) == 0xD058819F ? 2 : uint64_t(-1); };
    n[0x5BEA2E0B99571F5Aull] = [](const Cells& a, uint64_t* r) { r[0] = uint64_t(fake::g_attr[int(a[0])][int(a[1])]); };
    n[0xC9441974E6FA0BD7ull] = [](const Cells& a, uint64_t*) { fake::g_attr[int(a[0])][int(a[1])] = int(a[2]); };
    n[0x6BB683FC651CCE47ull] = [](const Cells&, uint64_t* r) { r[0] = body::g_lucia ? 0xD058819F : 0x072B3FF4; };
    n[0xD6FBF21F5B371DC1ull] = [](const Cells& a, uint64_t* r) { r[0] = uint64_t(fake::g_pedAttr[int(a[2])]); };
    n[0xA2B82B1AA25ED1FDull] = [](const Cells& a, uint64_t*) { fake::g_pedAttr[int(a[2])] = int(a[3]); };
    n[0xE368BC003B701E68ull] = [](const Cells&, uint64_t* r) { r[0] = 1; };
    n[0x37FD10C1898043D5ull] = [](const Cells& a, uint64_t* r) { *reinterpret_cast<int64_t*>(a[1]) = -1; r[0] = 1; };
    n[0x6A19A1115B220A20ull] = [](const Cells& a, uint64_t* r) { fake::g_stats.push_back({reinterpret_cast<uint32_t*>(a[0])[1], int(a[1])}); r[0] = 1; };
    n[0x6D738559B1B46693ull] = [](const Cells&, uint64_t*) { ++g_wantedCleared; g_stars = 0; };
    n[0xF6740262543ACD06ull] = [](const Cells&, uint64_t* r) { r[0] = uint64_t(g_stars); };
    n[0xEA51341D15921F32ull] = [](const Cells& a, uint64_t*) { g_mostScore = int(a[0]); };
    n[0x88C97E5E37D82C5Full] = [](const Cells& a, uint64_t*) {  // six only with the score for it; a stubborn game doesn't lower
        ++g_raises;
        const int to = std::min(int(a[2]), g_mostScore >= 17011 && g_maxStars == 6 ? 6 : 5);
        if (g_starsStuck || (to < g_stars && g_noLowering)) return;
        g_stars = to;
        g_maxStars = std::max(g_maxStars, to);
    };
    n[0xC6083B9EAAA46238ull] = [](const Cells&, uint64_t* r) { r[0] = 7; };
    n[0x2BEDDB95C60D4E45ull] = [](const Cells&, uint64_t* r) { r[0] = 1; };
    n[0x9551F511A302F0F2ull] = [](const Cells& a, uint64_t*) { g_incidentGone = int(a[0]); };
    n[0x86C2F731EA528E4Dull] = [](const Cells&, uint64_t*) { ++g_heatCleared; };
    n[0x898F4E904B06F050ull] = [](const Cells&, uint64_t*) { ++g_reportsCancelled; };
    n[0xDBC5FD94E329B1B7ull] = [](const Cells& a, uint64_t* r) { give(r, g_score[uint32_t(a[0])]); };
    n[0x4FA3A918D3A62600ull] = [](const Cells& a, uint64_t*) { g_score[uint32_t(a[0])] = arg<float>(a, 1); };
    n[0x8E7E5529D775CC9Full] = [](const Cells& a, uint64_t* r) { r[0] = uint64_t(g_condition[uint32_t(a[0])]); };
    n[0xB99BA0E3611EFFBBull] = [](const Cells& a, uint64_t*) { g_condition[uint32_t(a[0])] = int(a[1]); };
    n[0x90E741FD01D39097ull] = [](const Cells&, uint64_t* r) { give(r, g_bondNow); };
    n[0xE511D254B392363Dull] = [](const Cells& a, uint64_t*) { g_bondNow = float(int(a[0])); };
}

// ---- GameInput, as the emulator hands it to the game -----------------------------------------------------------------------------
guard::PadState g_held{};       // what the player holds
struct Object { void** table; };
void* g_readingTable[25];
void* g_inputTable[25];
Object g_reading{g_readingTable}, g_inputObject{g_inputTable};
uint8_t g_image[0x600];

ULONG __stdcall released(void*) { return 1; }
int __stdcall kindOf(void*) { return 0x40000; }
HRESULT __stdcall current(void*, int, void*, void** out) { *out = &g_reading; return S_OK; }
HRESULT __stdcall create(void** out) { *out = &g_inputObject; return S_OK; }
bool __stdcall padState(void*, void* out) { std::memcpy(out, &g_held, sizeof g_held); return true; }
bool __stdcall mouseState(void*, void* out) { *static_cast<uint32_t*>(out) = 1; return true; }

void gameImage() {
    for (int i = 0; i < 25; ++i) g_readingTable[i] = g_inputTable[i] = reinterpret_cast<void*>(&released);
    g_inputTable[4] = reinterpret_cast<void*>(&current);
    g_readingTable[3] = reinterpret_cast<void*>(&kindOf);
    g_readingTable[16] = reinterpret_cast<void*>(&mouseState);
    g_readingTable[22] = reinterpret_cast<void*>(&padState);
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(g_image);
    dos->e_magic = IMAGE_DOS_SIGNATURE;
    dos->e_lfanew = 0x80;
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(g_image + 0x80);
    nt->Signature = IMAGE_NT_SIGNATURE;
    nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress = 0x414;  // the blank entry after the real one, as jaxe leaves it
    nt->OptionalHeader.SizeOfImage = sizeof g_image;
    auto dll = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(g_image + 0x400);
    dll[0].Name = 0x500;
    dll[0].FirstThunk = 0x540;
    std::memcpy(g_image + 0x500, "gameinput.dll", 14);
    *reinterpret_cast<void**>(g_image + 0x540) = reinterpret_cast<void*>(&create);
}

// What the game gets when it asks for the pad, the way it asks.
guard::PadState gameSees() {
    guard::PadState s{};
    reinterpret_cast<bool(__stdcall*)(void*, void*)>(g_readingTable[22])(&g_reading, &s);
    return s;
}

void picture(const char* name) {  // only when asked: octane_test pictures
    std::ofstream out(std::string("build/") + name + ".strokes", std::ios::binary);
    for (const std::string& s : g_strokes) out << s << '\n';
}

void pads() {
    uint8_t r[78] = {0x31, 0, 128, 0, 128, 128, 10, 200, 0, 0x06, 0x02};  // DualSense over Bluetooth: R1 and D-pad Left
    VhPad p{};
    check(pad::decode(r, 78, true, &p) && p.buttons == 0x0204 && p.thumbLY > 32000 && p.rightTrigger == 200, "DualSense, Bluetooth");
    uint8_t u[64] = {0x01, 128, 128, 255, 128, 0, 0, 0, 0x28, 0x20};      // over USB: cross and options
    check(pad::decode(u, 64, true, &p) && p.buttons == 0x1010 && p.thumbRX > 32000, "DualSense, USB");
    uint8_t d[64] = {0x01, 128, 128, 128, 128, 0x42, 0x01, 0, 9, 0};      // DualShock 4: circle, D-pad Right and L1
    check(pad::decode(d, 64, false, &p) && p.buttons == 0x2108 && p.leftTrigger == 9, "DualShock 4");
    uint8_t other[64] = {0x05};
    check(!pad::decode(other, 64, true, &p), "another report is left alone");
}

std::string settings() {
    std::ifstream f((hook::folder() + L"Octane\\settings.ini").c_str(), std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}

// ---- what the game can lock -------------------------------------------------------------------------------------------------------
namespace locks {
uint8_t g_flags[6] = {0, 9, 4, 14, 0, 0};  // of the items 1 to 6
uint8_t g_rows[8 * 16], g_items[6 * 0x68], g_awards[5 * 0x70], g_paidItem[0x18], g_startItem[0x18], g_startFlags[0xC];
uint8_t g_catalog[0x68], g_awardList[0x28];
struct { uint32_t size, count; void* rows; } g_table = {8, 6, g_rows};
template <class T> void put(uint8_t* at, T v) { std::memcpy(at, &v, sizeof v); }

// 1 and 2 are vehicle parts (2 of a paid edition), 3 a weapon, 4 an open part, 5 clothes an award opens, 6 clothes nothing opens.
void build() {
    const uint32_t types[6] = {0x7A5E4819, 0x7A5E4819, 0xE68A4A98, 0x7A5E4819, 0xC2286F01, 0xB9B40A57};
    for (uint32_t i = 0; i < 6; ++i) {
        put(g_items + i * 0x68 + 0x10, i + 1);
        put(g_items + i * 0x68 + 0x18, types[i]);
        put(g_rows + (i + 1) * 16, i + 1);
        put(g_rows + (i + 1) * 16 + 8, &g_flags[i]);
    }
    put(g_catalog + 0x58, &g_items[0]);
    put(g_catalog + 0x60, uint16_t(6));
    const uint32_t ids[5] = {0x001414A1, 0x370622CB, 0x612037F0, 0x90EE1CD2, 0xE3A29974};
    for (int i = 0; i < 5; ++i) {
        put(g_awards + i * 0x70, ids[i]);
        put(g_awards + i * 0x70 + 0x30, i == 4 ? &g_startItem[0] : &g_paidItem[0]);
        put(g_awards + i * 0x70 + 0x38, uint16_t(1));
    }
    put(g_paidItem, 2u);
    put(g_startItem, 5u);
    put(g_startItem + 8, &g_startFlags[0]);
    put(g_startItem + 0x10, uint16_t(1));
    g_startFlags[4] = 1;
    put(g_awardList + 0x18, &g_awards[0]);
    put(g_awardList + 0x20, uint16_t(5));
}
}  // namespace locks

}  // namespace

bool testArena(uint64_t* start, uint64_t* size, uint64_t* mapType) {
    if (!fake::g_there || !fake::g_arena) return false;
    *start = reinterpret_cast<uint64_t>(fake::g_arena);
    *size = fake::kSize;
    *mapType = fake::kType;
    return true;
}
uint64_t testPlace(uint32_t at) {
    if (at == 0xABB75A0) return reinterpret_cast<uint64_t>(&locks::g_catalog);
    return at == 0xABB81F8 ? reinterpret_cast<uint64_t>(&locks::g_awardList) : reinterpret_cast<uint64_t>(&locks::g_table);
}
void testUnlock(uint32_t item, uint8_t flags) { locks::g_flags[item - 1] = flags; }

int64_t testBank(int64_t amount) { return g_bank = std::min<int64_t>(100000, g_bank + amount); }

bool testMission() { return g_mission; }
bool pad::testState(VhPad* out) {
    if (g_padOn) *out = g_padNow;
    return g_padOn;
}

extern "C" {
void scriptRegister(HMODULE, void (*main)()) { g_scripts.push_back(main); }
void scriptUnregister(HMODULE) {}
void scriptWait(DWORD) { SwitchToFiber(g_host); }
void nativeInit(uint64_t id) { g_id = id; g_args.clear(); std::memset(g_result, 0, sizeof g_result); }
void nativePush64(uint64_t cell) { g_args.push_back(cell); }
uint64_t* nativeCall() {
    const auto it = g_natives.find(g_id);
    if (it != g_natives.end()) it->second(g_args, g_result);
    return g_result;
}
BOOL nativeExists(uint64_t) { return TRUE; }
void keyboardHandlerRegister(KeyboardHandler handler) { g_keys = handler; }
void keyboardHandlerUnregister(KeyboardHandler) {}
void blockGameInput(uint32_t) {}
float g_boxLeft = -1, g_boxRight = -1;  // the menu's box, from its rows' background
std::vector<std::string> g_outside;     // texts that pass its edges
void drawRect(float x, float y, float w, float h, uint32_t c) {
    if (std::fabs(w - 0.235f) < 1e-4f) g_boxLeft = x, g_boxRight = x + w;
    g_strokes.push_back(format("R\t%f\t%f\t%f\t%f\t%08X", x, y, w, h, c));
}
void drawText(const char* text, float x, float y, float size, uint32_t c, int align) {
    g_drawn.push_back(text);
    if (menu::isOpen() && x > g_boxLeft && x < g_boxRight) {  // in the menu
        const float w = hud::width(text, size), left = align == 0 ? x : align == 1 ? x - w / 2 : x - w;
        if (left < g_boxLeft || left + w > g_boxRight - 0.004f) g_outside.push_back(text);
    }
    g_strokes.push_back(format("T\t%f\t%f\t%f\t%08X\t%d\t%s", x, y, size, c, align, text));
}
BOOL spawnVehicle(uint64_t key, Vector3, float, Vehicle* out) {
    for (int i = 0; i < 5; ++i) scriptWait(0);  // it takes a few frames
    g_spawned.push_back(key);
    *out = Vehicle{0x100 + g_spawned.size(), 0x44};
    return TRUE;
}
__declspec(dllexport) int worldGetAll(int kind, Entity* out, int cap) {
    std::vector<Entity> all = {g_ride};
    for (const auto& [id, r] : g_rolling) all.push_back({id, 0x44});
    if (g_ghostCar.valid()) all.push_back(g_ghostCar);
    for (int i = 0; kind == 1 && i < int(all.size()) && i < cap; ++i) out[i] = all[size_t(i)];
    return kind == 1 ? int(all.size()) : -1;
}
BOOL spawnPed(uint64_t, Vector3, float, Ped* out) {
    for (int i = 0; i < 5; ++i) scriptWait(0);
    if (g_noDrivers) return FALSE;
    *out = Ped{0x9000 + uint64_t(++g_drivers), 0x55};
    return TRUE;
}
BOOL addStoryCash() {
    static int s_calls = 0;
    if (g_cashRefused || ++s_calls % 3) return FALSE;  // it takes a few tries
    g_cash = 20000;
    return TRUE;
}
BOOL giveWeapon(Ped, uint32_t key) {
    ++g_handed;
    scriptWait(0);
    if (key == 0x5875B5DC) return FALSE;  // the Klose K17: not to be had here
    if (g_carried.size() < 2) g_carried.push_back(key);
    return TRUE;
}
int g_crashes = 0;  // the Cargobob's hook went on
// Hoods are 1, 11, 12 and 13 (which no vehicle takes); a paint is always two parts of its own.
int getVehicleParts(Vehicle, uint32_t* out, int cap) {
    for (size_t i = 0; i < g_parts.size() && int(i) < cap; ++i) out[i] = g_parts[i];
    return int(g_parts.size());
}
BOOL removeVehiclePart(Vehicle, uint32_t part) {
    for (size_t i = 0; i < g_parts.size(); ++i) if (g_parts[i] == part) g_parts.erase(g_parts.begin() + long(i));
    return TRUE;
}
BOOL addVehiclePart(Vehicle v, uint32_t part) {
    const auto hood = [](uint32_t p) { return p == 1 || (p >= 11 && p <= 12); };
    if (part == 0xAA5F0C9F || part == 0x11106FD2) ++g_crashes;
    if (part == 13) return TRUE;
    for (const std::vector<uint32_t>& slot : {std::vector<uint32_t>{0x91, 0x92, 0xB8F23806}, {0xCDFB47AB, 0xDB37E224, 0xF9951EE2, 0x06F8B9A9}})
        if (std::find(slot.begin(), slot.end(), part) != slot.end()) for (uint32_t p : slot) removeVehiclePart(v, p);
    const auto color = [](uint32_t p) { return p == 2 || std::find(std::begin(kMainColors), std::end(kMainColors), p) != std::end(kMainColors); };
    const auto glow = [](uint32_t p) { return std::find(std::begin(kPaintGlow1), std::end(kPaintGlow1), p) != std::end(kPaintGlow1); };
    if (glow(part)) g_parts.erase(std::remove_if(g_parts.begin(), g_parts.end(), glow), g_parts.end());
    if (color(part)) g_parts.erase(std::remove_if(g_parts.begin(), g_parts.end(), color), g_parts.end());  // one part in a slot
    if (hood(part)) for (uint32_t p : {1u, 11u, 12u}) removeVehiclePart(v, p);
    if (part == 0x7B31961F || part == 0xD3DC25EA) {  // a finish stands for two parts
        for (uint32_t p : {3u, 21u, 22u, 31u, 32u}) removeVehiclePart(v, p);
        const uint32_t layer = part == 0x7B31961F ? 21 : 31;
        g_parts.push_back(layer);
        g_parts.push_back(layer + 1);
    } else if (part == 0x9A2FFC41) {  // the neon kit: the tubes, and white on every side
        for (uint32_t p : {41u, 0x2A18A730u, 0x6CA7E944u, 0x469FDD01u}) g_parts.push_back(p);
    } else {
        g_parts.push_back(part);
    }
    return TRUE;
}
int createTexture(const char* path) { g_textures.push_back(path); return int(g_textures.size()) - 1; }
void drawImage(int id, float x, float y, float w, float, float opacity) {
    g_strokes.push_back(format("I\t%f\t%f\t%f\t%s\t%f", x, y, w, g_textures[size_t(id)].c_str(), opacity));
}
void showNotification(const char* text) { g_said.push_back(text); }
void* getGameBase() { return g_image; }
uint32_t getGameVersion() { return 1794606036; }
uint32_t getHookVersion() { return 0x000900; }
std::vector<std::string> g_log;
void logLine(const char* text) { g_log.push_back(text); }
}
namespace world {
struct Sky { int32_t *before, *next, *blend, *persist, *over; };
const Sky* testSky() {
    static const Sky s_sky = {&g_skyNow[0], &g_skyNow[1], &g_skyNow[2], &g_skyNow[3], &g_skyNow[4]};
    return g_skyKnown ? &s_sky : nullptr;
}
}  // namespace world

// octane_test pad: what the connected PlayStation pad says, for a few seconds. Needs a real pad, so it isn't one of the tests.
int watchPad() {
    int seen = 0;
    for (int i = 0; i < 180; ++i) {
        g_testClock += 1.0 / 60;
        pad::tick(g_testClock, [](DWORD, bool) {});
        VhPad p;
        if (pad::state(&p) && ++seen % 45 == 1)
            std::printf("buttons %04X  left %d %d  right %d %d  triggers %d %d\n", p.buttons, p.thumbLX, p.thumbLY, p.thumbRX, p.thumbRY,
                        p.leftTrigger, p.rightTrigger);
        Sleep(16);
    }
    pad::close();
    std::printf("%d of 180 frames with a pad\n", seen);
    return seen ? 0 : 1;
}

// The plates of the vehicles: 8 letters, yours in the middle.
std::vector<std::pair<Entity, std::string>> g_plates;
std::string& plateOf(const Entity& v) {
    for (auto& p : g_plates) if (p.first == v) return p.second;
    return g_plates.push_back({v, "12AB345 "}), g_plates.back().second;
}
bool g_plated = true;            // a boat has none
int g_plateWrites = 0;
float* testCharge(const Vehicle&) { return g_charge; }
bool testPlate(const Vehicle& v, std::string* text) { return *text = plateOf(v), g_plated; }
bool testSetPlate(const Vehicle& v, const std::string& text) {
    if (!g_plated) return false;
    ++g_plateWrites;
    std::string& plate = plateOf(v);
    plate = std::string((8 - text.size()) / 2, ' ') + text;
    plate.resize(8, ' ');
    return true;
}

std::vector<uint32_t> testFitting(uint32_t slot) {
    if (slot == 0x659DA09B) return {11, 12, 13};
    if (slot == 0x805D8F10) return {0x31, 0x32, 0x33, 0x34, 0x35};
    if (slot == 0xBF7DCC43) return {0x92, 0x91, 0xB8F23806};
    if (slot == 0x8D608FF1) return {0xAA5F0C9F};
    if (slot == 0x1324C9DA) return {0x13910C13, 0x1D07C02C, 0x83FD8E1A};
    if (slot == 0xCF237743) return {0x1B6F6504};  // an electric car
    return {};
}

// ---- Street Races: the arithmetic, from Octane 1.1.0 --------------------------------------------------------------------------------
namespace sums {
using namespace race::logic;

Vector3 at(float x, float y, float z = 0) { Vector3 v; v.x = x; v.y = y; v.z = z; return v; }
bool close(double a, double b, double e) { return std::fabs(a - b) <= e; }
std::vector<std::string> linesOf(const std::string& s) { return cut(s, '\n'); }

// A 400 x 200 m rectangle of road driven from the middle of its first side, `m` metres along.
Vector3 onBlock(float m) {
    m = std::fmod(m, 1200.f);
    if (m < 200) return at(200 + m, 0);
    if (m < 400) return at(400, m - 200);
    if (m < 800) return at(800 - m, 200);
    if (m < 1000) return at(0, 1000 - m);
    return at(m - 1000, 0);
}

void races() {
    // Crossing a line.
    Gate g;  // at 0,0 going +y
    float f = -1;
    check(crosses(g, at(0, -1), at(0, 3), &f) && close(f, 0.25, 1e-5), "the right way, a quarter into the move");
    check(!crosses(g, at(0, 3), at(0, -1), &f), "the wrong way doesn't count");
    check(crosses(g, at(15, -1), at(15, 1), &f) && !crosses(g, at(17, -1), at(17, 1), &f), "16 m to the side, no more");
    check(!crosses(g, at(0, -1, 12), at(0, 1, 12), &f), "a bridge 12 m above doesn't count");
    check(!crosses(g, at(0, 0), at(0, 2), &f), "starting on the line isn't crossing it");

    // A straight road: point to point.
    Recorder rec;
    rec.start(at(0, 0), 0.5f);
    for (float y = 0; y <= 1000; y += 0.7f) rec.add(at(0, y));
    Race p2p;
    check(rec.finish(at(0, 1000), &p2p) && !p2p.loop, "1 km straight: point to point");
    check(close(rec.length(), 1000, 4) && close(p2p.length(), 1000, 1), "its length");
    check(p2p.gates.size() == 8 && close(p2p.gates.back().p.y, 1000, 0.01) && close(p2p.heading, 0.5, 1e-6), "a line every ~160 m, start and finish");
    Recorder small;
    small.start(at(0, 0), 0);
    Race none;
    check(!small.finish(at(0, 0), &none), "standing still: no race");
    for (float y = 0; y <= 150; y += 1) small.add(at(0, y));
    check(!small.finish(at(0, 150), &none), "150 m: too short");

    // Around the block: a circuit, with a line after every corner.
    rec.start(onBlock(0), 0);
    for (float m = 0; m <= 1190; m += 0.9f) rec.add(onBlock(m));
    Race loop;
    check(rec.finish(onBlock(1190), &loop) && loop.loop && loop.laps == 3, "back at the start: a circuit");
    check(loop.gates.size() >= 6 && loop.gates.size() <= 12, "its lines");
    // The same road out and back ends where it started, but facing the other way.
    rec.start(at(0, 0), 0);
    for (float y = 0; y <= 500; y += 1) rec.add(at(0, y));
    for (float y = 500; y >= 5; y -= 1) rec.add(at(4, y));
    Race back;
    check(rec.finish(at(4, 5), &back) && !back.loop, "there and back: point to point");

    // Racing the straight at 50 m/s, 60 frames a second: the time doesn't depend on the frames.
    for (double dt : {1 / 30.0, 1 / 60.0, 1 / 143.0}) {
        Run run;
        run.race = &p2p;
        run.go = 100;
        double t = 100;
        Vector3 a = p2p.gates[0].p;
        while (!run.done() && t < 200) {
            const Vector3 b = at(5, float((t + dt - 100) * 50));
            run.step(a, b, t, t + dt);
            a = b;
            t += dt;
        }
        check(run.done() && int(run.splits.size()) == p2p.total(1) && close(run.splits.back(), 20.0, 0.002), "1 km at 50 m/s: 20.00 s");
    }
    // Three laps of the block, cutting no corner; and a car that skips a checkpoint isn't let through.
    {
        Run run;
        run.race = &loop;
        run.laps = 3;
        Vector3 a = onBlock(0);
        float m = 0;
        while (!run.done() && m < 5000) {
            const Vector3 b = onBlock(m + 0.5f);
            run.step(a, b, m / 25.0, (m + 0.5) / 25.0);
            a = b;
            m += 0.5f;
        }
        check(run.done() && close(run.splits.back(), 3600 / 25.0, 0.2), "three laps: 3.6 km at 25 m/s");
        check(std::is_sorted(run.splits.begin(), run.splits.end()), "the splits go up");
        Run skip;
        skip.race = &p2p;
        skip.step(at(0, 300), at(0, 400), 0, 1);
        check(skip.next() == 0, "the second line doesn't count before the first");
    }

    // Best times: one per laps and vehicle.
    Record r;
    r.car = 0xABCDEF0123456789ull;
    r.carName = "Banshee | GT";
    for (int i = 1; i <= p2p.total(1); ++i) r.splits.push_back(i * 2.5);
    r.time = r.splits.back();
    check(p2p.put(r) && p2p.best(1)->time == r.time && !p2p.best(2), "the first time is the best");
    Record slow = r;
    slow.time = slow.splits.back() = r.time + 1;
    check(!p2p.put(slow) && p2p.records.size() == 1, "a slower one isn't kept");
    slow.car = 7;
    check(p2p.put(slow) && p2p.records.size() == 2 && p2p.best(1)->car == r.car, "another vehicle has its own");

    {   // A ghost: 20 moments a second, and the finish however soon it comes.
        namespace gl = ghost::logic;
        gl::Ghost run;
        run.car = 0x3907B800D6180FB1ull;
        run.carName = "Pmp|700";
        run.parts = {1, 0x8BC8BE8D};
        for (int i = 1; i <= 600; ++i) {
            const float t = float(i) / 60;
            run.add({t, {100 + t * 30, -9000.123f, 12}, goback::logic::fromAngles({0.1f, 0, t})}, i == 600);
        }
        check(run.usable() && run.moments.size() > 190 && run.moments.size() < 202 && std::fabs(run.time() - 10) < 1e-4, "a ghost keeps 20 moments a second, and the finish");
        gl::Ghost again;
        const std::string text = gl::write(run);
        check(gl::read(text, &again) && again.car == run.car && again.carName == "Pmp 700" && again.parts == run.parts && again.moments.size() == run.moments.size(), "its file comes again");
        const gl::Moment m = again.at(5.025);
        check(std::fabs(m.at.x - 250.75f) < 0.05f && std::fabs(m.at.y + 9000.123f) < 0.01f && std::fabs(goback::logic::toAngles(m.turn).z + 0) < 3.2f &&
                  std::fabs(std::remainder(goback::logic::toAngles(m.turn).z - 5.025f, 6.2831853f)) < 0.01f, "between two moments it is on the way");
        check(again.at(-1).at.x < 102 && std::fabs(again.at(99).at.x - 400) < 0.05f, "before GO at the start, afterwards at the finish");
        std::string dos;
        for (char c : text) dos += c == '\n' ? std::string("\r\n") : std::string(1, c);
        check(gl::read(dos, &again), "a file saved by an editor counts");
        check(!gl::read(text.substr(0, text.size() / 2), &again) && !gl::read("", &again) && !gl::read("\n", &again) && !gl::read("ghost|1|5000|1|x|\n0 0 0 nan", &again),
              "a file cut short or damaged doesn't");
        run.add({10.001, {1, 2, 3}, {}}, true);
        check(run.time() > 10.0005 && gl::read(gl::write(run), &again), "a finish right after another moment takes its place");
        check(gl::look(2) == 0 && gl::look(30) == gl::kLook && gl::look(6) > 0 && gl::look(6) < gl::kLook, "it fades out where it would be in your way");
    }
    {   // The rivals' road, from a run that goes north, turns east, and once backs up a little.
        namespace gl = ghost::logic;
        namespace rl = rivals::logic;
        gl::Ghost run;
        run.car = 1;
        double t = 0;
        float x = 0, y = 0;
        const auto go = [&](float dx, float dy, float heading, float speed, float metres) {
            for (float m = 0; m < metres; m += speed * 0.05f) {
                run.add({t, {x, y, 5}, goback::logic::fromAngles({0, 0, heading})});
                t += 0.05, x += dx * speed * 0.05f, y += dy * speed * 0.05f;
            }
        };
        go(0, 1, 0, 30, 200);
        go(0, -1, 0, 5, 10);           // into the wall and back, still facing north
        go(0, 1, 0, 10, 10);
        const float corner = y;
        go(1, 0, -1.5707963f, 30, 300);
        run.add({t, {x, y, 5}, goback::logic::fromAngles({0, 0, -1.5707963f})}, true);
        Race bend;
        const auto addGate = [&bend](float gx, float gy, float dx, float dy) { Gate one; one.p.x = gx, one.p.y = gy, one.p.z = 5, one.dx = dx, one.dy = dy; bend.gates.push_back(one); };
        addGate(0, 0, 0, 1); addGate(0, 100, 0, 1); addGate(150, corner, 1, 0); addGate(290, corner, 1, 0);
        rl::Line road;
        check(road.make(run, bend, 1) && std::fabs(road.gate(0) - 100) < 0.5f && std::fabs(road.length() - (corner + 290)) < 4, "the rivals' road is the run without the bit that was driven twice");
        float side = 0;
        check(std::fabs(road.find({2, 50, 5}, 0, 100, &side) - 50) < 0.1f && std::fabs(side - 2) < 0.01f, "where a car is on it, and how far to the right");
        const rl::Spot right = road.at(corner + 100, 2);
        check(std::fabs(right.at.y - (corner - 2)) < 0.3f && std::fabs(right.at.x - 100) < 2, "beside it, also after a corner");
        check(road.at(road.length() + 40).at.x > 320, "after the finish it goes on");
        check(road.speed(corner - 20, 30, 1) < 20 && road.speed(40, 30, 1) > 29 && std::fabs(road.speed(corner + 100, 30, 0.8f) - 24) < 0.5f, "slower before a slow place, and by skill");
        check(!road.make(run, p2p, 1) && !road.make(gl::Ghost(), bend, 1), "no road without every checkpoint");
        const rl::Car me{50, -1.6f, 30};
        check(rl::pass(me, -1.6f, {}) == -1.6f && rl::pass(me, -1.6f, {{60, -1.6f, 20}}) > 0.7f && rl::pass(me, -1.6f, {{60, 1.6f, 20}, {60, -1.6f, 40}, {20, -1.6f, 0}}) == -1.6f,
              "they pass a slower one on the other side");
        check(rl::behind(me, 30, {{56, -1.6f, 12}}) == 12 && rl::behind(me, 30, {{56, 1.6f, 12}, {40, -1.6f, 0}}) == 30 && rl::behind(me, 30, {{55, -1.6f, 0}}) == 5, "and don't push who is right in front");
        const auto round = [&](std::vector<rl::Other> cars, std::vector<rl::Car> racers = {}) { return rl::around(me, -1.6f, 30, cars, racers); };
        check(!round({}).dodge && !round({{90, 3, 0, 0}}).dodge && !round({{300, -1.6f, 0, 0}}).dodge && !round({{70, -1.6f, 32, 0}}).dodge && !round({{40, -1.6f, 0, 0}}).dodge, "traffic that isn't in their way changes nothing");
        check(round({{110, -1.6f, 0, 0}}).side > 0.9f && round({{110, -1.6f, 0, 0}}).want == 30, "round a car that stands on the road, at full speed");
        check(round({{150, -1, -20, 0}}).dodge && std::fabs(round({{150, -1, -20, 0}}).side + 1) >= 2.5f, "out of the way of one that comes towards them");
        check(round({{100, -1.6f, 10, 0}, {101, 1.6f, 10, 0}}).want < 28 && round({{70, -1.6f, 0, 0}, {70, 1.6f, 0, 0}}).want < 15, "no room: they brake");
        check(round({{62, -1.6f, 0, 0}}).want < 12 && round({{62, -1.6f, 0, 0}}).side > 0.9f, "too late to go round without braking");
        check(round({{110, 12, 0, -7}}).dodge && !round({{110, 12, 0, 7}}).dodge, "one that crosses the road is seen before it is there");
        check(rl::around(me, -1.6f, 30, {{110, -0.4f, 0, 0}}, {}, [](float to) { return to < 1; }).side < -2.5f, "rather on the road than beside it");
        const goback::logic::Point aim = rl::beyond({0, 0, 0}, {3, 4, 0}, 30);
        check(std::fabs(aim.x / aim.y - 0.75f) < 0.001f && std::hypot(aim.x, aim.y) > 30 * 30 / 10.f, "they are sent the same way, but further than they need to stop");
        float held = 0;
        for (int i = 0; i < 60; ++i) held = rl::pace(held, held, 30, 1 / 60.f);
        check(std::fabs(held - 6) < 0.1f && rl::pace(10, 12, 30, 0.01f) == 12 && rl::pace(30, 8, 30, 0.01f) < 9 && rl::pace(30, 30, 10, 0.1f) > 29, "a speed that grows and falls as a car's, and starts anew after a crash");
        // A checkpoint missed at 200 m: on to 300, and back at 160 with a jump.
        gl::Ghost again;
        again.car = 1;
        double when = 0;
        for (float d = 0; d < 300; d += 1.5f, when += 0.05) again.add({when, {d > 170 ? 20.f : 0.f, d, 5}, {}});
        for (float d = 160; d < 400; d += 1.5f, when += 0.05) again.add({when, {0, d, 5}, {}});
        Race straight;
        for (const float d : {0.f, 160.f, 200.f, 390.f}) { Gate one; one.p.y = d; one.p.z = 5; straight.gates.push_back(one); }
        rl::Line direct;
        check(direct.make(again, straight, 1) && std::fabs(direct.length() - 390) < 8 && std::fabs(direct.at(250).at.x) < 0.1f, "what you drove before going back to a checkpoint isn't their road");
        check(rl::placeText(1) == "1ST" && rl::placeText(2) == "2ND" && rl::placeText(3) == "3RD" && rl::placeText(12) == "12TH", "1ST, 2ND, 3RD");
        check(spawner::modelKey("a_m_y_aa_streetwear_casual_mixed_mid_00") == 0x2D0764B63AE0CB7Eull, "a driver's model key");
    }

    // races.txt: out and in again.
    p2p.name = "Dock | Run";
    loop.name = "Block";
    const std::string text = write({p2p, loop});
    int dropped = -1;
    const std::vector<Race> in = read(linesOf(text), &dropped);
    check(in.size() == 2 && dropped == 0 && in[0].name == "Dock   Run" && in[1].loop && in[1].laps == 3, "both races come back");
    check(in.size() == 2 && in[0].gates.size() == p2p.gates.size() && in[0].records.size() == 2 && in[0].best(1)->car == r.car &&
              close(in[0].best(1)->time, r.time, 1e-3), "with their lines and times");
    check(write(in) == text, "writing it again gives the same file");
    const std::vector<Race> odd = read({"", "gate|1|2|3|0|1", "race|Broken|0|0|1", "gate|nan|0|0|0|1", "gate|0|0|0|0|1", "gate|9|9|0|0|1",
                                        "race|One line|0|0|1", "gate|0|0|0|0|1", "race|Good|0|0|1", "gate|0|0|0|0|1", "gate|0|300|0|0|2",
                                        "best|1|1|X|3,nonsense", "best|1|1|X|12.5", "hello"}, &dropped);
    check(odd.size() == 1 && odd[0].name == "Good" && odd[0].records.size() == 1 && dropped == 3, "damaged lines are left out, the rest stays");

    check(timeText(83.456) == "1:23.45" && timeText(0) == "0:00.00" && timeText(3723.5) == "1:02:03.50", "times as text");
    check(gapText(-0.314) == "-0.31" && gapText(1.2) == "+1.20", "gaps as text");
}

}  // namespace sums

int main(int argc, char** argv) {
    if (argc > 1 && !std::strcmp(argv[1], "pad")) return watchPad();
    const bool pictures = argc > 1;
    DeleteFileW((hook::folder() + L"Octane\\settings.ini").c_str());
    CreateDirectoryW((hook::folder() + L"Octane").c_str(), nullptr);
    {
        std::ofstream places(std::filesystem::path(hook::folder() + L"Octane\\places.txt"));
        places << "# test\n510|20|Rideout Customs|Vice City|Crosstown\n300|40|Lowballers Customs|Vice City|Balsero\n"
                  "-90|5|Ambrosia Hill|Kelly County|\n10|10|A Place With A Name Far Too Long To Fit In The Menu|Kelly County|\n";
        for (int i = 0; i < 61; ++i) places << format("%d|0|Spot %02d|Vice City|Part %d\n", 2000 + i, i, i % 3);
        places << "1|1|Loose Bench|Vice City|\n";
    }
    DeleteFileW((hook::folder() + L"Octane\\saved_places.txt").c_str());
    std::ofstream(std::filesystem::path(hook::folder() + L"Octane\\attachments.txt"))  // a VF5 with the small magazine, and lines that are no use
        << "# test\n9B877501 0:0 0:0 FA3C2134:AAAA9AF9 0:0 0:0 B1907884:B1907884 2457D75E:2457D75E 4E61A277:4E61A277 899B9E02:899B9E02\r\n"
        << "63701876 0:1\nnonsense\n12345678 0:0\n";
    std::ofstream(std::filesystem::path(hook::folder() + L"Octane\\garage.txt")) << "# test\nBroken|12\nNo Parts|3907B800D6180FB1|\nOld One|"
        << format("%016llX", static_cast<unsigned long long>(spawner::modelKey("banshee"))) << "|00000001,00000002\n";
    std::ofstream(std::filesystem::path(hook::folder() + L"Octane\\clothes.txt")) << "# test\nC|T-Shirts & Tops\nS|Plain T-Shirt\n00000101|m|White\n"
        "00000102|m|Black\n00000103|m|Nowhere\nS|Slow T-Shirt\n00000104|m|\nS|Her Top\n00000105|f|\nC|Hoodies\nS|Warm Hoodie\n00000110|m|\n"
        "C|Dresses & Jumpsuits\nS|Long Dress\n00000120|a|\nC|Pants\nS|Jeans\n00000201|m|Blue\n00000202|m|Black\nC|Shoes\nS|Sneakers\n00000301|m|White\n"
        "C|Hats & Caps\nS|Sun Cap\n00000401|m|Red\n00000402|m|Green\nC|Hairstyles\nS|Buzz Cut\n00000900|m|\nS|Long Waves\n00000901|a|\nC|Body Armor\nS|Body Armor\n63EEBFA8|m|Black\nAA9DECEF|f|Black\nC|Nobody Knows\nS|Thing\n00000999|m|\n";
    DeleteFileW((hook::folder() + L"Octane\\outfits.txt").c_str());
    std::ofstream(std::filesystem::path(hook::folder() + L"Octane\\parts.txt")) << "# test\nP|C|Vented Hood\nP|33|Twin Stripe\nM|vstr|C,33,34,91\nM|banshee|35\n";
    const std::filesystem::path races = hook::folder() + L"Octane\\races.txt", oldRaces = hook::folder() + L"Kerosene\\races.txt";
    std::filesystem::remove(races);
    std::filesystem::create_directories(oldRaces.parent_path());
    std::ofstream(oldRaces) << "race|Dock Run|0|0.5|1\ngate|0|0|12|0|1\ngate|0|200|12|0|1\ngate|0|400|12|0|1\nbest|1|3907B800D6180FB1|Pmp700|4.5,9\n";
    const auto read = [&races] {
        std::ifstream f(races, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(f), {});
    };
    check(hud::width("The meter for slow motion while you aim stays full", 0.0175f) > 0.2f &&
              hud::width("The meter for slow motion while you aim stays full", 0.0175f) < 0.3f,
          "a text is measured as ViceHook draws it: wider than the box was given (the help ran past it)");
    check(hook::homeIn(L"C:\\jaxe\\mods\\") == L"C:\\jaxe\\mods\\Octane\\" && hook::homeIn(L"C:\\jaxe\\mods\\octane\\") == L"C:\\jaxe\\mods\\octane\\" &&
              hook::homeIn(L"C:\\My Octane\\") == L"C:\\My Octane\\Octane\\",
          "its files are in the same folder with ViceHook inside it or beside it");
    {   // VISE: ViceHook.dll in the runner's folder, Octane.asi in plugins. An accent in the path, as a Windows user's name may have
        namespace fs = std::filesystem;
        const fs::path root = fs::path(hook::folder()) / L"vis\u00E9";
        fs::remove_all(root);
        fs::create_directories(root / L"plugins\\Octane");
        const std::wstring vise = root.wstring() + L"\\", plugins = vise + L"plugins\\";
        check(hook::homeOf(vise, plugins) == vise + L"Octane\\", "without its files anywhere, Octane looks beside ViceHook");
        std::ofstream(root / L"plugins\\Octane\\clothes.txt") << "# test\n";
        const std::wstring home = hook::homeOf(vise, plugins);
        check(home == plugins + L"Octane\\", "on VISE its files are the ones beside Octane.asi");
        const std::string file = hook::pictureIn(home, vise, "icons\\star.png");
        check(file.size() > 40 && file[1] == ':' && file.find("vis\xC3\xA9\\plugins\\Octane\\icons\\star.png") != std::string::npos,
              "and ViceHook is told the pictures' full path, in UTF-8");
        fs::create_directories(root / L"Octane");
        std::ofstream(root / L"Octane\\clothes.txt") << "# test\n";
        check(hook::homeOf(vise, plugins) == vise + L"Octane\\", "files beside ViceHook come first, as before");
        check(hook::homeOf(L"C:\\jaxe\\mods\\Octane\\", L"C:\\Temp\\copy\\") == L"C:\\jaxe\\mods\\Octane\\", "a plugin run from a copy changes nothing");
        check(hook::pictureIn(L"C:\\m\\Octane\\", L"C:\\m\\Octane\\", "a.png") == "a.png" &&
                  hook::pictureIn(L"C:\\m\\Octane\\", L"C:\\m\\", "a.png") == "Octane\\a.png",
              "pictures on ViceHook are found as before");
        fs::remove_all(root);
    }
    const uint32_t jason = joaat("jason");
    check(jason == 0x257E5BACu && joaat("LUCIA") == 0x2FE5AF54u, "the game's name hash");
    g_score[jason] = -26;
    g_condition[jason] = 1;
    stubs();
    gameImage();
    pad::lookForPads = false;
    DllMain(nullptr, DLL_PROCESS_ATTACH, nullptr);
    g_host = ConvertThreadToFiber(nullptr);
    for (auto s : g_scripts) g_fibers.push_back(CreateFiber(1 << 20, fiberMain, reinterpret_cast<void*>(s)));
    frames(5);
    check(said("Octane is ready: F12 or R1 / RB + D-pad Left"), "it says that it runs and how the menu opens");
    check(g_drawn.empty(), "nothing is drawn while the menu is closed");
    pads();

    sums::races();
    tap(VK_F12);
    check(drawn("Player") && drawn("Settings"), "F12 opens the menu");
    check(pictured("key_enter") && pictured("key_sides", false) && drawn("Close") && !drawn("Back"), "the footer shows the keys, and dims what the row can't do");
    if (pictures) picture("home");
    check(dots() == 11, "Home: dots where something new is, Search, Player, Weapons, Wardrobe, Vehicle, Mod Shop, My Garage, Street Races, Teleport, World and Settings");
    tap(VK_DOWN);
    if (pictures) picture("home_player");
    tap(VK_UP);
    tap(VK_UP);
    tap(VK_RETURN);
    check(drawn("Menu Key") && drawn("F12"), "Up from the first row goes to the last: Settings");
    tap(VK_BACK);

    {  // the search of the whole menu
        const auto field = [](const char* text) { return drawn(text) || drawn((std::string(text) + "|").c_str()); };
        pick("Search");
        check(field("Type a name") && drawn("Type part of a name") && drawn("HOME  >  SEARCH"), "Search: a field, and no list until you type");
        for (const char c : std::string("GOD")) tap(DWORD(c));
        check(here() == "God Mode" && drawn("2 found"), "typing finds a row of another page, and the cursor is on it (its shortcut is the second)");
        tap(VK_RETURN);
        check(drawn("ON"), "Enter switches it right there");
        tap(VK_RETURN);
        check(drawn("OFF"), "and back");
        for (int i = 0; i < 3; ++i) tap(VK_BACK);
        for (const char c : std::string("INF")) tap(DWORD(c));
        check(drawn("Infinite Stamina") && drawn("Infinite Focus") && drawn("Infinite Fuel") && here() == "Infinite Ammo", "rows of every page, options before vehicles");
        tap(VK_DOWN); tap(VK_DOWN); tap(VK_DOWN); tap(VK_DOWN); tap(VK_DOWN);
        check(here() == "Infernus Classic", "and vehicles after them");
        if (pictures) picture("search_menu");
        for (int i = 0; i < 3; ++i) tap(VK_BACK);
        for (const char c : std::string("MOVEMENT")) tap(DWORD(c));
        check(here() == "Movement", "a page is found by its name first");
        tap(VK_RETURN);
        check(drawn("HOME  >  SEARCH  >  MOVEMENT") && drawn("Infinite Stamina"), "Enter opens it");
        tap(VK_BACK);
        check(field("MOVEMENT") && here() == "Movement", "Back comes back to what you typed");
        for (int i = 0; i < 8; ++i) tap(VK_BACK);
        for (const char c : std::string("QQQ")) tap(DWORD(c));
        check(drawn("No option has that name"), "and it says when nothing has that name");
        for (int i = 0; i < 4; ++i) tap(VK_BACK);
        check(drawn("Player") && drawn("HOME"), "Backspace down to nothing, and once more goes back to Home");
    }

    pick("Player");
    check(drawn("God Mode") && drawn("HOME  >  PLAYER") && drawn("Wanted Level"), "Enter opens Player");
    check(dots() == 7, "a dot on each new feature");
    if (pictures) picture("dots");
    check(pictured("key_sides") && drawn("Back"), "and the footer follows: Change and Back");
    tap(VK_GAMEPAD_DPAD_DOWN);
    check(pictured("a") && pictured("b") && !pictured("key_enter"), "an Xbox pad's buttons once you use one");
    tap(VK_GAMEPAD_DPAD_DOWN); tap(VK_GAMEPAD_DPAD_DOWN);
    check(here() == "Clean Up" && dots() == 6, "also while you are on it");
    tap(VK_GAMEPAD_DPAD_UP);
    check(dots() == 5, "not after that: only the ones not seen yet");
    tap(VK_GAMEPAD_DPAD_UP);
    if (pictures) picture("footer_xbox");
    on("Movement");
    tap(VK_GAMEPAD_A);
    check(drawn("FLY") && drawn("HOME  >  PLAYER  >  MOVEMENT"), "Movement, with a named group");
    while (here() != "Noclip") tap(VK_GAMEPAD_DPAD_DOWN);
    const auto help = [](const char* words) {
        for (const std::string& s : g_drawn) if (s.find(words) != std::string::npos) return true;
        return false;
    };
    check(drawn("Noclip") && help("RT up") && !help("R2"), "the texts name Xbox buttons");
    tap(VK_DOWN); tap(VK_UP);
    check(help("Space up") && !help("RT up"), "or keys");
    tap(VK_GAMEPAD_B);
    pick("Clean Up");
    check(g_cleaned == 7 && said("All clean"), "Clean Up: blood, dirt and water");
    on("God Mode"); tap(VK_GAMEPAD_DPAD_DOWN);
    g_padOn = true;
    tap(VK_GAMEPAD_DPAD_UP);
    check(pictured("cross") && pictured("circle") && !pictured("a"), "and a PlayStation pad's own");
    if (pictures) picture("footer_ps");
    g_padOn = false;
    tap(VK_RETURN); frames(60);
    check(g_godMe, "God Mode on");
    g_godMe = false; frames(40);
    check(g_godMe, "God Mode is put back when the game takes it off");
    on("Health Regen"); tap(VK_RETURN);
    g_myHealth = 60; frames(60);
    check(g_myHealth == 60, "Health Regen waits two seconds after you were hurt");
    frames(110);
    check(g_myHealth > 60 && g_myHealth < 200, "then health comes back, a little at a time");
    g_myHealth = 50; frames(40);
    check(g_myHealth == 50, "a new hit makes it wait again");
    frames(400);
    check(g_myHealth == 200, "and it stops at full");
    g_down = true; g_myHealth = 0; frames(200);
    check(g_myHealth == 0, "never while you are down");
    g_down = false; g_myHealth = 200;
    tap(VK_RETURN); g_myHealth = 100; frames(300);
    check(g_myHealth == 100, "switched off, health is the game's own");
    {  // Armor
        const std::vector<look::Worn> mine = body::g_on;
        on("Armor");
        check(drawn("None"), "Armor: none without a vest");
        if (pictures) picture("armor_player");
        tap(VK_RETURN); frames(120);
        check(body::wears(body::kVest) && g_armor == 150 && said("Armor: 150 of 150") && drawn("150 / 150"), "it puts a vest on and fills it");
        check(body::g_on.size() == mine.size() + 1 && body::wears(body::kTee), "over the clothes you have on");
        g_armor = 40; frames(2);
        check(drawn("40 / 150"), "what is left after a hit");
        tap(VK_RETURN); frames(10);
        check(g_armor == 150 && body::g_on.size() == mine.size() + 1, "pressed again: full, with the same vest");
        body::g_on = mine; g_armor = 0;
        body::g_stuck = body::kVest;
        size_t from = g_said.size();
        tap(VK_RETURN); frames(600);
        check(saidAfter(from, "Body Armor doesn't go on right now") && g_armor == 0 && drawn("None"), "a vest that doesn't go on: it says so");
        body::g_stuck = 0; g_vestWorks = false;
        from = g_said.size();
        tap(VK_RETURN); frames(700);
        check(saidAfter(from, "The vest gave no armor: try again"), "nor is armor claimed that the game doesn't give");
        g_vestWorks = true;
        body::g_on = mine;
        g_down = true; tap(VK_RETURN); frames(120);
        check(body::g_on.size() == mine.size(), "not while you are down");
        g_down = false; frames(20);
    }
    on("God Mode");
    if (pictures) { on("Infinite Focus"); frames(1); picture("help_focus"); on("God Mode"); }
    if (pictures) picture("player");
    frames(90);
    check(settings().find("player.god_mode=1") != std::string::npos, "settings.ini remembers it");
    tap(VK_RETURN); frames(2);
    check(!g_godMe, "God Mode off again");
    frames(60);
    check(g_focus == 4, "Focus is the game's own until it is switched on");
    on("Infinite Focus"); tap(VK_RETURN); frames(30);
    check(g_focus == 13, "Infinite Focus fills the meter");
    for (int i = 0; i < 120; ++i) { g_focus -= 0.2f; frames(1); }
    check(g_focus > 10, "and keeps it full while it is used");
    g_hasFocus = false; g_focus = 2; frames(60);
    check(g_focus == 2, "a character without Focus is left alone");
    g_hasFocus = true; tap(VK_RETURN); g_focus = 2; frames(60);
    check(g_focus == 2, "switched off, it drains as usual");
    on("God Mode");
    check(dots() == 3, "it goes when you have seen it, whatever is switched on: Wanted Level, Movement and Training are left");
    frames(90);
    check(settings().find("regen,") != std::string::npos && settings().find("focus,") != std::string::npos, "and settings.ini remembers that");
    pick("Wanted Level"); pick("Never Wanted"); frames(40);
    check(g_maxStars == 0, "Never Wanted: no stars allowed");
    tap(VK_LEFT); frames(2);
    check(g_maxStars == 5, "Left switches it off: the game's limit is back");
    on("Stars"); tap(VK_RIGHT); tap(VK_RIGHT); tap(VK_RIGHT);
    check(drawn("< 3 >") && g_stars == 0, "Stars: you can go on choosing first");
    frames(120);
    check(g_stars == 3 && g_raises == 1 && said("Wanted level: 3") && g_maxStars == 5, "then it is set, once");
    if (pictures) picture("wanted");
    tap(VK_LEFT); frames(120);
    check(g_stars == 2 && g_raises == 2, "Left lowers it");
    g_noLowering = true; tap(VK_LEFT); frames(300);
    check(g_stars == 1 && g_wantedCleared > 0, "if the game won't lower it, it goes by way of none");
    g_noLowering = false;
    for (int i = 0; i < 7; ++i) tap(VK_RIGHT);
    frames(200);
    check(g_stars == 6 && g_mostScore == 20000 && drawn("< 6 >"), "the sixth star");
    tap(VK_LEFT); frames(120);
    check(g_stars == 5 && g_maxStars == 5, "below it the game's own limit is back");
    g_starsStuck = true; g_raises = 0; tap(VK_LEFT); g_wantedCleared = 0; g_stars = 5;
    g_natives[0x6D738559B1B46693ull] = [](const Cells&, uint64_t*) { ++g_wantedCleared; };
    frames(900);
    check(said("The game keeps your wanted level at 5") && g_raises + g_wantedCleared <= 8, "a game that won't isn't asked forever");
    g_natives[0x6D738559B1B46693ull] = [](const Cells&, uint64_t*) { ++g_wantedCleared; g_stars = 0; };
    g_starsStuck = false; g_stars = 2;
    on("Lock Wanted Level"); tap(VK_RETURN); frames(60);
    check(said("Wanted level locked at 2") && g_maxStars == 2, "Lock Wanted Level: no more stars than now");
    g_stars = 0; frames(120);
    check(g_stars == 2, "and none is lost");
    on("Stars"); tap(VK_RIGHT); tap(VK_RIGHT); frames(120);
    check(g_stars == 4 && g_maxStars == 4, "Stars changes what is locked");
    on("Never Wanted"); tap(VK_RETURN); g_stars = 0; frames(120);
    check(g_stars == 0 && g_maxStars == 0, "Never Wanted goes before the lock");
    tap(VK_RETURN); frames(120);
    check(g_stars == 4 && g_maxStars == 4, "and the lock is back after it");
    on("Lock Wanted Level"); tap(VK_RETURN); frames(60); g_stars = 1; frames(120);
    check(g_stars == 1 && g_maxStars == 5, "switched off: the game's limit is back, and the stars are the game's");
    tap(VK_RETURN); frames(60);
    g_wantedCleared = 0; g_incidentGone = g_heatCleared = g_reportsCancelled = 0;
    on("Clear Wanted Level"); tap(VK_RETURN); frames(120);
    check(g_stars == 0 && g_maxStars == 5, "Clear Wanted Level ends the lock");
    check(settings().find("lock_wanted") == std::string::npos, "the lock isn't kept for the next time");
    check(g_wantedCleared == 1 && g_incidentGone == 7 && g_heatCleared == 5 && g_reportsCancelled == 1 &&
          said("The police lost you, and forgot you"), "Clear Wanted Level: the stars, the crime, the heat on you and the police reports");
    tap(VK_BACK); tap(VK_BACK);
    check(dots() == 10, "Home: Player (Training), Weapons, Wardrobe, Vehicle, Mod Shop, My Garage, Street Races, Teleport, World and Settings still have something new");

    pick("World");
    check(drawn("Clock") && drawn("< 14:05 >") && drawn("Weather") && drawn("The Game's Own"), "World shows the clock and the weather");
    check(g_weatherSet == 0 && g_windSet == -5 && g_scale == 1, "and changes nothing by itself");
    if (pictures) picture("world");
    tap(VK_RIGHT); frames(2);
    check(g_hour == 15 && g_minute == 5, "Right moves the clock an hour");
    tap(VK_LEFT); tap(VK_LEFT); frames(2);
    check(g_hour == 13, "and Left back");
    pick("Noon"); frames(2);
    check(g_hour == 12 && g_minute == 0 && said("Noon: 12:00"), "Noon");
    pick("Freeze Time"); frames(2);
    check(g_clockPaused, "Freeze Time stops the clock");
    g_clockPaused = false; frames(40);
    check(g_clockPaused, "and stops it again when the game starts it");
    tap(VK_RETURN); frames(2);
    check(!g_clockPaused, "switched off, the clock runs");
    on("Game Speed"); tap(VK_LEFT); tap(VK_LEFT); frames(2);
    check(std::fabs(g_scale - 0.8f) < 0.001f, "Game Speed: 80%");
    tap(VK_RIGHT); tap(VK_RIGHT); frames(2);
    check(g_scale == 1, "and back to normal");
    on("Weather"); tap(VK_RIGHT); frames(2);
    check(g_weatherSet == joaat("am_highpressure") && g_weatherNow == 1 && g_weatherPersist == 1 && g_weatherFlags == 2,
          "a weather is set at once and kept, the game's persistent way");
    tap(VK_RIGHT); frames(2);
    check(g_weatherSet == joaat("am_clear") && g_persistCleared == 0, "Right: the next one");
    frames(90);
    check(settings().find("world.weather=am_clear") != std::string::npos, "settings.ini keeps the weather by its name");
    g_weatherSet = 0; g_sky = 0x7777; frames(200);
    check(g_weatherSet == joaat("am_clear") && g_sky == g_weatherSet && g_weatherPersist == 1, "a load or a mission sets another weather: yours comes back");
    g_weatherSet = 0; frames(200);
    check(g_weatherSet == 0, "and it is left alone while it stays");
    tap(VK_LEFT); tap(VK_LEFT); frames(2);
    check(g_persistCleared == 1 && g_weatherSet == 0x5ABC && g_weatherPersist == 0, "The Game's Own: its weather from before, and its cycle again");
    pick("Keep This Weather"); frames(2);
    check(g_weatherSet == 0x5ABC && g_weatherPersist == 1, "Keep This Weather: the one there is now stays");
    g_sky = 0x5ABD; g_weatherSet = 0; frames(200);
    check(g_weatherSet == 0, "the game may have another name for it");
    g_sky = 0x7777; frames(200);
    check(g_weatherSet == 0x5ABD && g_weatherPersist == 1, "and it comes back when the game changes it");
    tap(VK_RETURN); frames(2);
    check(g_persistCleared == 2 && g_weatherPersist == 0, "and off: the game's cycle again");
    g_sky = 0x7777; g_weatherSet = 0; frames(200);
    check(g_weatherSet == 0 && g_sky == 0x7777, "and the weather changes by itself");
    g_skyKnown = true;
    on("Weather"); tap(VK_RIGHT); frames(2);
    const int32_t bright = skyKind(joaat("am_highpressure"));
    check(g_skyNow[4] == bright && g_skyNow[3] == bright, "on a known build the override holds the weather");
    tap(VK_RIGHT); frames(2); tap(VK_LEFT); frames(2);
    check(g_skyNow[4] == bright, "and it goes along with the next one you pick");
    g_weatherSet = 0; frames(200);
    check(g_weatherSet == 0, "nothing is set while it stays");
    g_skyNow[0] = g_skyNow[1] = 9; g_skyNow[3] = -1; frames(1);
    check(g_skyNow[0] == bright && g_skyNow[1] == bright && g_skyNow[4] == bright, "the game's plan for the day is gone within a frame");
    g_skyNow[2] = 9; frames(1);
    check(g_skyNow[2] == -1, "and so is a weather it starts to fade in");
    for (int32_t& n : g_skyNow) n = -1;
    frames(1);
    check(g_skyNow[0] == bright && g_skyNow[4] == bright, "a save that loads clears the override: it is back within a frame");
    tap(VK_LEFT); frames(2);
    check(g_skyNow[4] == -1, "The Game's Own lets go of the override");
    g_skyNow[0] = g_skyNow[1] = 9; g_weatherSet = 0; frames(200);
    check(g_weatherSet == 0 && g_skyNow[4] == -1 && g_skyNow[1] == 9, "and the weather changes by itself again");
    g_sky = 0x5ABC; pick("Keep This Weather"); frames(2);
    check(g_skyNow[4] == skyKind(0x5ABC), "Keep This Weather holds it the same way");
    tap(VK_RETURN); frames(2);
    check(g_skyNow[4] == -1, "and lets go");
    g_skyKnown = false;
    on("Wind"); tap(VK_RIGHT); frames(2);
    check(g_windSet == 0, "Wind: still");
    tap(VK_LEFT); frames(2);
    check(g_windSet < 0, "and back to the weather's");
    on("Traffic"); tap(VK_LEFT); frames(2);
    check(g_carShare == 0, "Traffic: empty streets");
    on("People"); tap(VK_RIGHT); frames(2);
    check(std::fabs(g_pedShare - 0.3f) < 0.001f, "People: quiet");
    tap(VK_LEFT); on("Traffic"); tap(VK_RIGHT); frames(2);
    g_carShare = g_pedShare = 1; frames(5);
    check(g_carShare == 1 && g_pedShare == 1, "Normal: the game's own again");
    tap(VK_BACK);
    check(dots() == 9, "Home: the dot on World went once you were in it");

    pick("Weapons");
    check(drawn("Infinite Ammo") && drawn("Pistols"), "Weapons");
    if (pictures) { on("Remove Carried"); frames(1); picture("help_remove"); on("Infinite Ammo"); }
    if (pictures) picture("weapons");
    g_spare = 30;
    on("Infinite Ammo"); tap(VK_RETURN); frames(60);
    check(g_spareSets == 0, "Infinite Ammo does nothing with empty hands");
    g_inHands = 0x99; frames(60);
    check(g_spare == 200 && !g_noReload, "with a gun the spare bullets are full, and you still reload");
    g_spare = 170; frames(40);
    check(g_spare == 200, "and full again after a reload");
    g_mostSpare = 190; g_spare = 180; g_spareSets = 0; frames(900);
    check(g_spare == 190 && g_spareSets <= 7, "a game that takes fewer isn't asked forever");
    g_spare = 150; frames(40);
    check(g_spare == 190, "until you fire again");
    tap(VK_RETURN); g_spare = 20; frames(60);
    check(g_spare == 20, "switched off, they run out as usual");
    on("Refill Ammo"); tap(VK_RETURN);
    check(g_spare == 190 && said("Refilled"), "Refill Ammo fills them once");
    g_inHands = 0;
    on("Suppressor"); tap(VK_RETURN); frames(60);
    check(said("Take a gun in your hands first") && g_partCalls == 0, "Suppressor: nothing with empty hands");
    g_inHands = 0x29EB8AE0; tap(VK_RETURN); frames(60);
    check(said("This weapon takes no suppressor") && g_partCalls == 0, "nor for a gun without a place for one");
    constexpr uint32_t kCap = 0x4DC6B051, kFirst = 0x68553697, kSecond = 0x91F589DF;
    g_inHands = 0x63701876; g_gunParts = {0x1234, kCap}; frames(120);
    check(g_partCalls == 0 && drawn("< None >"), "a gun you didn't ask anything for is left alone");
    tap(VK_RETURN); frames(120);
    check(g_gunParts == std::vector<uint32_t>{0x1234, kFirst} && said("Suppressor on") && drawn("< Aftermath >"), "on: in place of the thread cap");
    if (pictures) picture("suppressor");
    const int calls = g_partCalls; frames(300);
    check(g_partCalls == calls, "once it is on, the game isn't asked again");
    tap(VK_RIGHT); frames(120);
    check(g_gunParts == std::vector<uint32_t>{0x1234, kSecond} && drawn("< Deever Tech >"), "Right: the other maker's");
    g_gunObject = 0x7200; g_gunParts = {0x1234, kCap}; frames(120);
    check(onGun(kSecond) && !onGun(kCap), "put away and drawn again, it is put back");
    tap(VK_RIGHT); frames(120);
    check(g_gunParts == std::vector<uint32_t>{0x1234, kCap} && said("Suppressor off"), "off: the thread cap is back");
    g_gunDeaf = true; g_partCalls = 0;
    tap(VK_RETURN); frames(900);
    check(g_partCalls <= 15 && said("The game didn't change the Muzzle"), "a game that doesn't do it isn't asked forever");
    g_gunDeaf = false;
    // Every part of every gun, from the standard gun: it can be chosen, and what comes out holds together.
    {
        using namespace attach::logic;
        int tried = 0, bad = 0;
        for (const attach::Gun& g : attach::kGuns) {
            Build plain;
            plain.fill(-1);
            for (int s = 0; s < g.count; ++s) plain[size_t(s)] = standard(g, s);
            for (int s = 0; s < g.count; ++s) for (const int i : choices(g, s)) for (int t = 0; t < g.count; ++t) for (const int k : choices(g, t)) {
                Build b = plain;
                b[size_t(s)] = i;
                bool fine = settle(g, b, s) && b[size_t(s)] == i;
                b[size_t(t)] = k;
                fine = fine && settle(g, b, t) && b[size_t(t)] == k;
                for (int q = 0; q < g.count; ++q) fine = fine && !lacks(g, b, q) && (b[size_t(q)] >= 0 || standard(g, q) < 0);
                ++tried;
                if (!fine && !bad++) std::printf("      gun %08X slot %d part %d, then slot %d part %d\n", g.key, s, i, t, k);
            }
        }
        std::printf("      %d pairs of parts tried, %d bad\n", tried, bad);
        check(tried > 10000 && !bad, "every part of every gun can be chosen after any other, and the gun holds together");
    }
    check(drawn("< None >"), "and the row shows what is really on the gun");
    const std::filesystem::path chosen(hook::home() + L"attachments.txt");
    g_partCalls = 0;
    g_inHands = 0x9B877501; g_gunObject = 0x7250; g_gunParts = {0xFA3C2134, 0xB1907884, 0x2457D75E, 0x4E61A277, 0x899B9E02}; frames(120);
    check(onGun(0xAAAA9AF9) && !onGun(0xFA3C2134) && g_gunParts.size() == 5, "what you chose last time is on the gun when it comes out");
    g_gunObject = 0x7300; g_gunParts = {0xD2E336FE}; frames(60);
    g_inHands = 0; frames(30);
    tap(VK_DOWN); check(here() == "Attachments", "Attachments under it");
    tap(VK_RETURN); frames(30);
    check(drawn("Take a gun in your hands first"), "its page with empty hands");
    g_inHands = 0xD20C3144; g_gunObject = 0x7400; g_gunParts.clear(); frames(60);
    check(drawn("Muzzle") && !drawn("Take a gun in your hands first"), "it shows the slots as soon as a gun is out");
    g_inHands = 0x5875B5DC; g_gunObject = 0x7500;  // the Klose K17, never changed before
    const std::vector<uint32_t> klose = {0x1F1E807F, 0xFD17E8EA, 0x3BFF743D, 0x82896332, 0x2C5F7133, 0x5FF0D82F};
    g_gunParts = klose; g_partCalls = 0; frames(60);
    check(drawn("17-Round") && drawn("Light / Laser") && g_partCalls == 0, "another gun: its own slots, and nothing is changed");
    on("Magazine"); tap(VK_RIGHT); frames(120);
    check(onGun(0xC341B5D9) && !onGun(0x82896332) && g_gunParts.size() == klose.size(), "the magazine is swapped, the rest stays");
    if (pictures) picture("attachments");
    on("Light / Laser"); tap(VK_RIGHT); frames(120);
    check(onGun(0x7FDAFDBC) && onGun(0xEF4D4D55) && !onGun(0xFD17E8EA) && said("Also changed - Frame: Tactical"), "a light brings the frame it needs");
    on("Frame"); tap(VK_RIGHT); frames(120);
    check(!onGun(0x7FDAFDBC) && onGun(0xFD17E8EA) && !onGun(0xEF4D4D55), "without that frame the light goes");
    g_gunFull = true; on("Slide"); g_gunParts = {0x2C5F7133}; tap(VK_RIGHT); frames(5);
    g_gunFull = false; frames(200);
    check(onGun(0x1E2CD4CE) && !onGun(0x2C5F7133), "a full slot is emptied first");
    g_gunObject = 0x7600; g_gunParts = klose; frames(200);
    check(onGun(0xC341B5D9) && onGun(0x1E2CD4CE) && !onGun(0x82896332), "drawn again: all of it is put back");
    g_gunObject = 0x7700; g_gunParts = klose; g_gunParts[3] = 0x14A423CE; frames(200);
    check(onGun(0x14A423CE) && !onGun(0xC341B5D9) && onGun(0x1E2CD4CE), "a magazine bought in a shop stays, the other choices too");
    on("Put Back as It Was"); tap(VK_RETURN); frames(200);
    check(onGun(0x2C5F7133) && !onGun(0x1E2CD4CE) && onGun(0x14A423CE), "Put Back as It Was");
    {
        std::ifstream in(chosen);
        const std::string lines((std::istreambuf_iterator<char>(in)), {});
        check(lines.find("5875B5DC ") != std::string::npos && lines.find("C341B5D9") == std::string::npos, "written down");
    }
    tap(VK_BACK); frames(2);
    g_gunParts.clear();
    g_inHands = 0;
    on("No Reload"); tap(VK_RETURN); frames(40);
    check(g_noReload, "No Reload");
    g_inHands = kMolotov; frames(1);
    check(!g_noReload, "a molotov in your hands keeps its own magazine");
    g_inHands = kRocket; frames(1);
    check(g_noReload, "a launcher doesn't");
    g_inHands = 0; frames(1);
    g_noReload = false; frames(40);
    check(g_noReload, "it is put back when the game takes it off");
    tap(VK_RETURN); frames(2);
    check(!g_noReload, "No Reload off again");
    pick("Pistols");
    for (int i = 0; i < 3; ++i) { tap(VK_RETURN); frames(120); tap(VK_DOWN); }
    check(g_carried.size() == 2 && said("You got the Duke 1922 Pistol") && said("You got the Girardi ES9 Pistol"),
          "three pistols: the third takes the place of one");
    check(g_hand == 0x362C337E, "and is in your hands");
    tap(VK_UP); tap(VK_RETURN); frames(60);
    check(said("You already carry the Girardi ES9 Pistol") && g_carried.size() == 2, "not given twice");
    const auto kept = g_carried.size();
    for (int i = 0; i < 3; ++i) tap(VK_DOWN);
    tap(VK_RETURN); frames(120);
    check(said("The game refused the Klose K17 Pistol") && g_carried.size() == kept, "a refused one costs you nothing");
    g_carried = {1, 2};  // two handguns the list doesn't know
    tap(VK_DOWN); tap(VK_RETURN); frames(120);
    check(said("No room for the Pistol: remove a weapon first") && g_carried.size() == 2, "full hands are said, nothing is lost");
    tap(VK_BACK); pick("Remove Carried"); frames(130);
    check(g_carried.empty(), "Remove Carried");
    pick("Assault Rifles");
    const auto rifle = [](int row) {  // gives the one in that row
        for (int i = 0; i < row; ++i) tap(VK_DOWN);
        tap(VK_RETURN); frames(150);
        for (int i = 0; i < row; ++i) tap(VK_UP);
        return g_hand;
    };
    const uint32_t one = rifle(0), two = rifle(1), three = rifle(2);
    check(one != two && g_carried == std::vector<uint32_t>{two, three}, "three rifles: the first one makes way");
    const uint32_t four = rifle(3);
    check(g_carried == std::vector<uint32_t>{three, four}, "then the second, not the newest again");
    g_places = false;
    const uint32_t five = rifle(4);
    check(g_carried == std::vector<uint32_t>{four, five}, "the same when the game doesn't say where they are");
    g_places = true;
    g_phantom = three;
    g_handed = 0;
    rifle(0);
    check(g_carried == std::vector<uint32_t>{five, one} && g_handed == 1, "one the game keeps doesn't count: one goes, one comes");
    g_carried = {one};
    g_handed = 0;
    rifle(1);
    check(g_carried == std::vector<uint32_t>{one, two} && g_handed == 1, "the free slot is filled, nothing else moves");
    g_places = false;
    rifle(3);
    check(g_carried == std::vector<uint32_t>{two, four}, "nor without the places");
    g_places = true;
    g_phantom = 0;
    g_carried = {one};
    g_holster = 0x78F78BAD;  // the AdB PD-90
    g_handed = 0;
    rifle(1);
    check(g_carried == std::vector<uint32_t>{one, two} && g_handed == 1, "an SMG in a handgun's place leaves both long guns theirs");
    g_holster = 0;
    tap(VK_BACK); pick("Remove Carried"); frames(130);
    tap(VK_BACK);

    check(spawner::modelKey("banshee") == 0x4892BE1F9E76DE37ull && spawner::modelKey("player_story000_00") == 0x6B13B6B43F959856ull &&
          spawner::modelKey("a_f_m_aa_corporate_formal_mixed_high_00") == 0x05FE32FB3876D61Dull, "the game's model keys");
    pick("Spawn Vehicle");
    check(drawn("Get In") && drawn("Super"), "the spawner");
    if (pictures) picture("spawner");
    pick("Super");
    check(drawn("Emerus") && drawn("Zorrusso"), "its first kind");
    tap(VK_RETURN); tap(VK_RETURN);
    check(said("One at a time") && drawn("Emerus"), "the menu goes on while one is being made");
    frames(20);
    check(g_spawned == std::vector<uint64_t>{spawner::modelKey("emerus")} && g_inCar && said("Spawned Emerus"), "you sit in an Emerus");
    tap(VK_DOWN); tap(VK_RETURN); frames(20);
    check(g_spawned.size() == 2 && g_removed == 1, "the next one replaces it");
    tap(VK_DOWN); tap(VK_DOWN); tap(VK_RETURN); frames(20);
    check(g_spawned.size() == 2 && said("The game doesn't have the Thrax"), "a model the game lacks is only said");
    tap(VK_BACK);
    pick("Remove Spawned");
    check(g_removed == 1 && said("Nothing to remove"), "the one you're in stays");
    g_inCar = false;
    tap(VK_RETURN);
    check(g_removed == 2, "Remove Spawned");
    const size_t spawned = g_spawned.size();
    pick("Search");
    const auto row = [](const char* text) { return drawn(text) || drawn((std::string(text) + "|").c_str()); };
    check(row("Type a name") && drawn("8F Drafter"), "Search: every vehicle until you type");
    for (const char c : std::string("COQUETTE D")) tap(DWORD(c));
    check(row("COQUETTE D") && drawn("Coquette D10") && !drawn("Coquette") && drawn("1 found") && drawn("Erase"), "typing narrows it down");
    if (pictures) picture("search_keys");
    tap(VK_BACK); tap(VK_BACK);
    check(row("COQUETTE") && drawn("Coquette") && drawn("Coquette Classic"), "Backspace takes letters off");
    tap(VK_RIGHT);
    check(pictured("star") && drawn("Favorite"), "Right makes it a favorite");
    tap(VK_RETURN); frames(20);
    check(g_spawned.size() == spawned + 1 && g_spawned.back() == spawner::modelKey("coquette"), "Enter spawns the best match");
    g_inCar = false;
    tap('W'); tap('W'); tap('Q');
    check(drawn("No vehicle has that name"), "and it says when there is none");
    for (int i = 0; i < 11; ++i) tap(VK_BACK);
    check(row("Type a name"), "Backspace down to nothing stays");
    tap(VK_BACK);
    check(drawn("Get In"), "once more goes back");
    tap(VK_DOWN); tap(VK_RETURN);
    check(drawn("Coquette") && drawn("Sports"), "Favorites lists it");
    if (pictures) picture("search_stars");
    frames(90);
    check(settings().find("spawner.favorites=coquette,") != std::string::npos, "settings.ini remembers it");
    tap(VK_LEFT); tap(VK_BACK); tap(VK_RETURN);
    check(!drawn("Coquette") && drawn("Press right on a vehicle to add it"), "Left takes it off");
    tap(VK_GAMEPAD_B); tap(VK_GAMEPAD_DPAD_UP); tap(VK_GAMEPAD_A);
    check(row("Pick letters") && drawn("< 2 >"), "on a pad you pick letters");
    tap(VK_GAMEPAD_DPAD_LEFT);
    check(drawn("< Z >"), "the last one that starts a name");
    tap(VK_GAMEPAD_A);
    check(row("Z") && drawn("Zorrusso") && !drawn("Emerus"), "A adds it");
    if (pictures) picture("search_pad");
    tap(VK_GAMEPAD_X);
    check(row("Pick letters"), "X takes it off");
    tap(VK_GAMEPAD_B); on("Get In");
    g_removed = 2;
    tap(VK_BACK);
    g_ride = kCar;
    check(std::count(g_parts.begin(), g_parts.end(), 0x8BC8BE8Du) == 0, "a spawned vehicle loses its tracker");
    g_parts = {1, 2, 3, 0x8BC8BE8D};
    const auto sorted = [] { auto p = g_parts; std::sort(p.begin(), p.end()); return p; };
    using Ids = std::vector<uint32_t>;
    const auto withGlow = [](Ids p) {  // and the second color that goes with the first base color
        p.push_back(kPaintGlow1[kPaintPairs[0]]);
        std::sort(p.begin(), p.end());
        return p;
    };
    check(std::all_of(std::begin(kPaintPairs), std::end(kPaintPairs), [](int p) { return p >= 0 && p < int(std::size(kPaintGlow1)); }) &&
          std::all_of(std::begin(kRimPairs), std::end(kRimPairs), [](int p) { return p >= 0 && p < int(std::size(kRimGlow1)); }) &&
          std::size(kRimColors1) == std::size(kRimColors2) && std::size(kRimColors1) == std::size(kRimColors3) &&
          std::count(std::begin(kRimColors1), std::end(kRimColors1), 0x04C790B8u) == 0, "every color has its second color, and no rim color is empty");
    pick("Mod Shop");
    check(drawn("Get in a vehicle first"), "the Mod Shop on foot");
    tap(VK_BACK);
    g_inCar = true;
    tap(VK_RETURN);
    check(drawn("Paint") && drawn("Remove Tracker"), "the Mod Shop");
    tap(VK_RETURN);
    check(drawn("Main Color") && drawn("Livery"), "Paint");
    tap(VK_UP); tap(VK_RETURN);
    check(drawn("Twin Stripe") && drawn("2") && !drawn("3"), "only the model's own liveries, named where the game has a name");
    tap(VK_BACK); tap(VK_DOWN);
    tap(VK_RIGHT);
    check(drawn("< Black >") && sorted() == withGlow(Ids{1, 3, 0x8BC8BE8D, kMainColors[0]}), "Right: the first of the palette, the darkest black");
    tap(VK_LEFT);
    check(sorted() == Ids{1, 2, 3, 0x8BC8BE8D} && drawn("< Stock >"), "Left: its own color again");
    tap(VK_RETURN);
    check(drawn("Black & Gray") && drawn("Red") && drawn("Blue") && !drawn("More"), "Enter: the colors by family");
    if (pictures) picture("palette");
    pick("Red");
    check(drawn("HOME  >  MOD SHOP  >  PAINT  >  MAIN COLOR  >  RED") || drawn(">  MOD SHOP  >  PAINT  >  MAIN COLOR  >  RED") || drawn(">  PAINT  >  MAIN COLOR  >  RED"), "the reds");
    if (pictures) picture("reds");
    tap(VK_RETURN);
    check(drawn("On") && sorted().size() == 5 && !std::count(g_parts.begin(), g_parts.end(), 2u), "one of them goes on");
    tap(VK_BACK); pick("Stock");
    check(sorted() == Ids{1, 2, 3, 0x8BC8BE8D}, "Stock: its own color again");
    tap(VK_BACK); on("Finish"); tap(VK_RIGHT); tap(VK_RIGHT);
    check(sorted() == Ids{1, 2, 31, 32, 0x8BC8BE8D} && drawn("< Smooth Gloss >"), "Right twice: the second finish");
    if (pictures) picture("paint");
    tap(VK_LEFT); tap(VK_LEFT);
    check(sorted() == Ids{1, 2, 3, 0x8BC8BE8D} && drawn("< Stock >"), "back to stock puts everything back");
    tap(VK_RIGHT);
    tap(VK_BACK); pick("Lights & Glass");
    on("Neon"); for (int i = 0; i < 9; ++i) tap(VK_RIGHT);
    check(drawn("< Red >") && std::count(g_parts.begin(), g_parts.end(), 0x4B582EF5u) && std::count(g_parts.begin(), g_parts.end(), 0x3FF528DFu) &&
          std::count(g_parts.begin(), g_parts.end(), 0x7F011FA7u) && std::count(g_parts.begin(), g_parts.end(), 41u), "Neon: red on every side, with the tubes");
    if (pictures) picture("neon");
    pick("Neon"); pick("Stock"); tap(VK_BACK);
    check(sorted() == Ids{1, 2, 21, 22, 0x8BC8BE8D}, "and off again, with nothing left of it");
    tap(VK_BACK); on("Paint"); tap(VK_DOWN);
    tap(VK_DOWN); tap(VK_RETURN);
    check(drawn("Hood") && !drawn("Spoiler"), "a slot without choices isn't shown");
    check(!drawn("Towing"), "the Cargobob's hook isn't offered: the game crashes on it");
    tap(VK_LEFT);
    check(said("Hood: that one doesn't go on this vehicle") && drawn("< Stock >"), "a part that doesn't go on is said");
    tap(VK_RETURN);
    tap(VK_DOWN); tap(VK_DOWN); tap(VK_RETURN);
    check(sorted() == Ids{2, 12, 21, 22, 0x8BC8BE8D} && drawn("On"), "a hood from the list");
    tap(VK_BACK); tap(VK_BACK); tap(VK_DOWN); tap(VK_RETURN);
    pick("Rims");
    check(drawn("476 found") || drawn("475 found"), "every rim on one page");
    if (pictures) picture("rims");
    tap('Z'); tap(VK_DOWN); tap(VK_UP);
    while (here() == "Z" || here() == "Z|") tap(VK_DOWN);
    tap(VK_RETURN);
    check(g_parts.size() == 6 && drawn("On"), "rims by name");
    g_parts.push_back(0x1D07C02C);  // stage 1, from the game's own shop
    tap(VK_BACK); tap(VK_BACK); tap(VK_BACK); pick("Performance");
    check(drawn("Full Upgrade") && drawn("Engine") && drawn("Stage 1"), "an engine upgrade fitted elsewhere is shown");
    tap(VK_RETURN);
    check(said("Upgrades fitted: 2") && std::count(g_parts.begin(), g_parts.end(), 0x83FD8E1Au) == 1, "Full Upgrade takes stage 4");
    check(drawn("Electric Boost") && std::count(g_parts.begin(), g_parts.end(), 0x1B6F6504u) == 1, "and the boost of an electric car");
    g_parts.erase(std::remove(g_parts.begin(), g_parts.end(), 0x1B6F6504u), g_parts.end());
    if (pictures) picture("performance");
    tap(VK_DOWN); tap(VK_RIGHT);
    check(drawn("< Stock >") && !std::count(g_parts.begin(), g_parts.end(), 0x83FD8E1Au) &&
          !std::count(g_parts.begin(), g_parts.end(), 0x1D07C02Cu), "Stock takes off the engine fitted elsewhere too");
    tap(VK_BACK); pick("Remove Tracker");
    check(said("The tracker is off") && g_parts.size() == 5, "Remove Tracker");
    tap(VK_DOWN); tap(VK_RETURN);
    check(sorted() == Ids{1, 2, 3}, "Back to Stock, without the tracker");
    {
        constexpr uint32_t kGlass = 0xB8F23806, kTires = 0x814A5969, kLight = 0xCDFB47AB, kMost = 0x06F8B9A9;
        uint64_t tank = 0, fires = 0, burst = 1;
        int proof = 0, popped = 0;  // a bit for each tire
        const auto wasBurst = g_natives[0x0522993D57192214ull];
        g_natives[0x066BB7701A1F08A3ull] = [&](const Cells& a, uint64_t*) { proof = a[3] ? proof | 1 << a[2] : proof & ~(1 << a[2]); };
        g_natives[0x0522993D57192214ull] = [&](const Cells& a, uint64_t* r) { r[0] = popped >> a[2] & 1; };
        g_natives[0xE96DF8FD94B93678ull] = [&](const Cells& a, uint64_t*) { popped &= ~(1 << a[2]); };
        g_natives[0xCAEF901A142F5B16ull] = [&](const Cells& a, uint64_t*) { burst = a[2]; };
        g_natives[0x04A118052839F2CCull] = [&](const Cells&, uint64_t* r) { r[0] = burst; };
        g_natives[0x5DFFE3EBA86A0418ull] = [&](const Cells& a, uint64_t*) { tank = a[2]; };
        g_natives[0xE64FB50048F67954ull] = [&](const Cells& a, uint64_t*) { fires = a[2]; };
        g_parts.push_back(0x92);  // its windows
        pick("Armor");
        check(drawn("Full Armor") && drawn("Body Armor") && drawn("None") && drawn("Protect Fuel Tank"), "Armor");
        on("Body Armor"); tap(VK_RIGHT); frames(90);
        check(drawn("< Light >") && std::count(g_parts.begin(), g_parts.end(), kLight) && !tank, "Right: the first level, and the tank is as it was");
        tap(VK_LEFT);
        check(sorted() == Ids{1, 2, 3, 0x92}, "Left: none again");
        pick("Full Armor"); frames(90);
        check(said("Full Armor is on") && sorted() == Ids{1, 2, 3, kMost, kTires, kGlass} && drawn("Maximum"), "Full Armor: the best of each, one in a place");
        check(tank == 1 && fires == 1, "and the fuel tank is protected");
        check(!burst, "and nothing bursts the tires, spike strips included");
        burst = 1; frames(1);
        check(!burst, "also right after a repair handed them back");
        check(proof == 0xFF, "and each tire is bulletproof");
        proof = 0; popped = 0x12; frames(1);
        check(proof == 0xFF && !popped, "again after a repair, and tires that burst all the same are mended");
        if (pictures) picture("armor");
        pick("Protect Fuel Tank"); frames(90);
        check(!tank && !fires, "unless that is switched off");
        pick("Protect Fuel Tank"); frames(90);
        pick("Remove Armor"); frames(90);
        check(said("The armor is off") && sorted() == Ids{1, 2, 3, 0x92} && !tank && !fires && burst && !proof, "Remove Armor: the windows it had come back");
        g_parts = {1, 2, 3, kMost, kTires, kGlass};  // armored from the start, as one from My Garage or an armored model is
        frames(2);
        check(drawn("Maximum"), "armor it came with is shown");
        pick("Remove Armor");
        check(sorted() == Ids{1, 2, 3, 0x91}, "and comes off, with the model's own windows in place of the glass");
        g_parts = {1, 2, 3};
        frames(90);
        popped = 0x12; frames(90);
        check(popped == 0x12, "without armor a tire stays burst");
        g_natives.erase(0x5DFFE3EBA86A0418ull);
        g_natives.erase(0xCAEF901A142F5B16ull);
        g_natives.erase(0x04A118052839F2CCull);
        g_natives.erase(0xE64FB50048F67954ull);
        g_natives.erase(0x066BB7701A1F08A3ull);
        g_natives.erase(0xE96DF8FD94B93678ull);
        g_natives[0x0522993D57192214ull] = wasBurst;
        tap(VK_BACK);
    }
    tap(VK_BACK);

    const auto outfits = [](const char* text) {
        std::ifstream f(std::filesystem::path(hook::folder() + L"Octane\\outfits.txt"), std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(f), {}).find(text) != std::string::npos;
    };
    using body::wears;
    pick("Wardrobe");
    check(drawn("CLOTHES") && drawn("T-Shirts & Tops") && drawn("Hoodies") && !drawn("Skirts"), "Wardrobe: the kinds there is something of");
    if (pictures) picture("wardrobe");
    pick("My Outfits"); tap(VK_RETURN);
    check(said("Saved as Outfit") && outfits("Outfit|Jason|00000101:00000007,00000201:00000000,00000301:00000000\n"), "an outfit keeps the clothes and their packs, not the hair");
    tap(VK_BACK); pick("T-Shirts & Tops");
    check(drawn("Plain T-Shirt") && drawn("Slow T-Shirt") && !drawn("Her Top") && drawn("On"), "the styles for his body, and which one is on");
    pick("Plain T-Shirt");
    check(drawn("White") && drawn("Black") && !drawn("Nowhere"), "its colors, but for one the game has no version of");
    pick("Black"); frames(90);
    check(wears(0x102) && !wears(0x101) && wears(body::kPants) && body::g_on.size() == 4 && said("Plain T-Shirt is on") && drawn("On"), "another color takes its place");
    if (pictures) picture("wardrobe_colors");
    tap(VK_RETURN); frames(5);
    check(said("You have that on already") && wears(0x102), "and stays: a top isn't taken off");
    tap(VK_BACK); pick("Slow T-Shirt"); frames(500);
    check(said("Slow T-Shirt didn't load: try again") && wears(0x102), "one that never loads leaves you as you were");
    tap(VK_BACK); pick("Dresses & Jumpsuits"); tap(VK_RETURN); frames(90);
    check(wears(0x120) && !wears(0x102) && !wears(body::kPants) && wears(body::kShoes), "a dress replaces the top and the pants");
    tap(VK_BACK); pick("Hoodies");
    body::g_stuck = 0x110;
    tap(VK_RETURN); frames(500);
    check(wears(0x820C4204) && !wears(0x110), "a hoodie that the game refuses");
    body::g_stuck = 0;
    tap(VK_RETURN); frames(90);
    check(wears(0x110) && !wears(0x120) && wears(0x820C4204) && body::g_on.size() == 4, "a hoodie in place of the dress: with pants, and nothing left bare");
    tap(VK_BACK); pick("Hats & Caps"); tap(VK_RETURN); tap(VK_RETURN); frames(90);
    check(wears(0x401), "a cap");
    tap(VK_RETURN); frames(60);
    check(!wears(0x401) && said("Took off Sun Cap"), "picked again, it comes off");
    tap(VK_RETURN); frames(90);
    tap(VK_BACK); tap(VK_BACK); pick("Hair & Body"); pick("Hairstyles"); pick("Long Waves"); frames(90);
    check(wears(0x901) && !wears(body::kHair), "a new hairstyle replaces the last one");
    tap(VK_BACK); tap(VK_BACK); pick("Wearing Now");
    check(drawn("Warm Hoodie") && drawn("Sun Cap") && drawn("Red") && drawn("Unnamed piece"), "Wearing Now");
    if (pictures) picture("wearing");
    tap(VK_BACK); pick("My Outfits"); pick("Outfit"); tap(VK_RETURN); frames(120);
    check(wears(0x101) && wears(body::kPants) && wears(body::kShoes) && wears(0x901) && body::g_on.size() == 4 && said("Outfit is on"), "Wear It: all of the outfit and nothing else, with the hair as it is");
    tap(VK_RETURN); frames(5);
    check(said("You have that on already"), "and only once");
    pick("Rename");
    for (const char c : std::string("BEACH")) tap(DWORD(c));
    tap(VK_RETURN);
    check(outfits("Beach|Jason|"), "an outfit's new name");
    if (pictures) picture("outfit");
    pick("Delete"); tap(VK_RETURN);
    check(!outfits("Beach") && said("Deleted Beach"), "Delete, at the second press");
    tap(VK_BACK); pick("Pants"); tap(VK_RETURN); pick("Black"); frames(90);
    check(wears(0x202), "black jeans");
    tap(VK_BACK); tap(VK_BACK); pick("My Own Clothes"); frames(120);
    check(wears(body::kPants) && !wears(0x202) && said("Your own clothes are on"), "My Own Clothes: what was on before the first change");
    pick("My Outfits"); pick("Save What I Wear");
    pick("Save What I Wear");
    check(drawn("JASON'S OUTFITS (2)") && outfits("Outfit|Jason|") && outfits("Outfit 2|Jason|"), "two outfits of Jason's");
    if (pictures) picture("outfits");
    pick("Outfit 2");
    check(drawn("Wear It"), "one of them open");
    body::g_lucia = true;
    frames(3);
    check(drawn("My Outfits") && !drawn("Wear It"), "playing Lucia closes it: back at the Wardrobe");
    pick("My Own Clothes"); frames(5);
    check(said("You haven't changed anything yet"), "what Jason had on isn't hers to go back to");
    pick("My Outfits");
    check(!drawn("JASON'S OUTFITS") && !drawn("LUCIA'S OUTFITS") && !drawn("Outfit 2"), "Lucia doesn't see Jason's outfits");
    pick("Save What I Wear");
    check(drawn("LUCIA'S OUTFITS (1)") && outfits("Outfit|Lucia|") && outfits("Outfit|Jason|") && outfits("Outfit 2|Jason|"), "hers can have the same name, and his are kept");
    pick("Outfit"); pick("Delete"); tap(VK_RETURN);
    check(!outfits("|Lucia|") && outfits("Outfit|Jason|"), "deleting hers leaves his of that name");
    tap(VK_BACK); pick("T-Shirts & Tops");
    check(drawn("Her Top") && !drawn("Plain T-Shirt"), "the styles for her body");
    body::g_lucia = false;
    frames(3);
    check(drawn("My Outfits") && !drawn("Her Top"), "playing Jason again closes her styles");
    pick("My Outfits");
    check(drawn("JASON'S OUTFITS (2)"), "and his outfits are there");
    tap(VK_BACK);
    const auto wearing = [](const char* text) {
        std::ifstream f(std::filesystem::path(hook::folder() + L"Octane\\wearing.txt"), std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(f), {}).find(text) != std::string::npos;
    };
    pick("Keep My Clothes On"); frames(3);
    check(drawn("Keep My Clothes On") && wearing("Jason|") && wearing("00000201:"), "Keep My Clothes On keeps what you wear now");
    pick("Pants"); tap(VK_RETURN); pick("Black"); frames(90);
    check(wears(0x202) && wearing("00000202:") && !wearing("00000201:"), "a change here is what's kept");
    tap(VK_BACK); tap(VK_BACK);
    const std::vector<look::Worn> dressed = body::g_on;
    body::g_on = {{body::kHair, joaat("hair"), 0}, {body::kTee, joaat("tshirts"), 7}, {body::kPants, joaat("pants"), 0}, {body::kShoes, joaat("shoes"), 0}};
    g_self = {0x55, 0x66};  // a load: the game makes you anew, in its clothes
    frames(60);
    check(wears(body::kPants) && !wears(0x202), "not straight away: the game shows you first");
    frames(300);
    check(wears(0x202) && !wears(body::kPants) && said("Kept your clothes on"), "after a load, the kept clothes go back on");
    g_self = kMe; frames(300);
    check(wears(0x202), "and stay when nothing changed");
    pick("Keep My Clothes On");
    body::g_on = {{body::kHair, joaat("hair"), 0}, {body::kTee, joaat("tshirts"), 7}, {body::kPants, joaat("pants"), 0}, {body::kShoes, joaat("shoes"), 0}};
    g_self = {0x55, 0x66}; frames(300);
    check(wears(body::kPants) && !wears(0x202), "switched off, the game's clothes stay");
    g_self = kMe; frames(3);
    (void)dressed;
    tap(VK_BACK);

    {  // Armor, as Lucia
        const std::vector<look::Worn> mine = body::g_on;
        body::g_lucia = true; frames(20);
        pick("Player"); pick("Armor"); frames(120);
        check(wears(0xAA9DECEF) && !wears(body::kVest) && g_armor == 150, "Lucia gets a vest of her own");
        tap(VK_BACK);
        body::g_lucia = false; body::g_on = mine; g_armor = 0; frames(20);
    }
    {  // License Plate
        const bool wasIn = g_inCar;
        const auto write = [](const char* text) {
            pick("Plate Text");
            for (const char* c = text; *c; ++c) tap(DWORD(*c));
            tap(VK_RETURN);
        };
        g_inCar = false;
        pick("Vehicle");
        check(!drawn("License Plate"), "License Plate isn't under Vehicle any more");
        tap(VK_BACK); pick("Mod Shop");
        check(drawn("Get in a vehicle first") && drawn("License Plate"), "it is in the Mod Shop, on foot too");
        pick("License Plate");
        check(drawn("Plate Text") && drawn("None"), "License Plate: no text to begin with");
        pick("Put It On");
        check(said("Write your Plate Text first"), "nothing to put on yet");
        write("OCTANE");
        check(said("Your plate text is OCTANE") && drawn("OCTANE") && plateOf(g_ride) == "12AB345 ", "on foot the text is only kept");
        frames(60);
        check(settings().find("plate.text=OCTANE") != std::string::npos, "in the settings");
        if (pictures) picture("plate");
        pick("Put It On");
        check(said("Get in a vehicle first") && !g_plateWrites, "nor is there a plate on foot");
        g_inCar = true; frames(60);
        check(!g_plateWrites, "getting in changes nothing by itself");
        pick("Put It On");
        check(plateOf(g_ride) == " OCTANE " && said("The plate says OCTANE") && g_plateWrites == 1, "Put It On");
        frames(120);
        check(g_plateWrites == 1, "written once, not again and again");
        plateOf(g_ride) = "77XY123 "; frames(60);
        check(plateOf(g_ride) == " OCTANE ", "a repair that brings the old plate back is undone");
        write("VICE CITY 99");
        check(plateOf(g_ride) == "VICE CIT" && drawn("VICE CIT"), "no more than 8 letters");
        g_plated = false;
        size_t from = g_said.size();
        pick("Put It On");
        check(saidAfter(from, "There is no plate to write on here"), "a boat has no plate");
        g_plated = true;
        pick("Random Plate"); plateOf(g_ride) = "55CD678 "; frames(120);
        check(plateOf(g_ride) == "55CD678 ", "Random Plate: yours doesn't come back");
        pick("Every Vehicle You Drive"); frames(60);
        check(plateOf(g_ride) == "55CD678 ", "nor with Every Vehicle, on that one");
        const Entity ride = g_ride;
        g_ride = Entity{0x77, 0x44}; frames(60);
        check(plateOf(g_ride) == "VICE CIT", "the next one you drive gets it");
        write("LUCIA"); write("JASON 1"); frames(60);
        check(plateOf(g_ride) == "JASON 1 " && plateOf(ride) == "55CD678 ", "and a new text");
        pick("Every Vehicle You Drive");
        g_ride = Entity{0x78, 0x44}; frames(60);
        check(plateOf(g_ride) == "12AB345 ", "switched off: no more of them");
        g_ride = ride;
        pick("Put It On");
        tap(VK_BACK);
        check(drawn("Stickers & Plates") && drawn("License Plate") && drawn("Back to Stock"), "and among its pages in a vehicle");
        if (pictures) picture("shop_plate");
        tap(VK_BACK);
        g_inCar = wasIn; frames(2);
    }

    const auto garage = [] {
        std::ifstream f(std::filesystem::path(hook::folder() + L"Octane\\garage.txt"), std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(f), {});
    };
    const auto has = [&garage](const char* text) { return garage().find(text) != std::string::npos; };
    g_inCar = false;
    pick("My Garage");
    check(drawn("Old One") && drawn("SAVED (1)") && !drawn("Broken") && !drawn("No Parts"), "My Garage reads its file, without the damaged lines");
    tap(VK_RETURN);
    check(said("Get in a vehicle first") && drawn("SAVED (1)"), "there is nothing to save on foot");
    g_inCar = true;
    g_parts = {12, 21, 22, 0x83FD8E1A};  // another hood, another paint and an engine
    tap(VK_RETURN); tap(VK_RETURN);
    check(said("Saved as V-STR") && said("Saved as V-STR 2") && has("V-STR 2|") && has("|0000000C,00000015,00000016,83FD8E1A|JASON 1\n"),
          "Save This Vehicle keeps the model, its parts and your plate");
    pick("V-STR 2");
    check(drawn("Spawn It") && drawn("Model") && drawn("V-STR"), "its page");
    pick("Rename");
    for (const char c : std::string("RACE CAR")) tap(DWORD(c));
    tap(VK_RETURN);
    check(has("Race Car|") && !has("V-STR 2|") && drawn("Spawn It"), "Rename");
    if (pictures) picture("garage_vehicle");
    g_parts = {1, 2, 3, 0x8BC8BE8D};  // a new one, as it comes
    const size_t spawnedBefore = g_spawned.size();
    pick("Spawn It"); frames(120);
    check(g_spawned.size() == spawnedBefore + 1 && g_spawned.back() == spawner::modelKey("vstr") && said("Spawned Race Car") &&
          sorted() == Ids{12, 21, 22, 0x83FD8E1A}, "Spawn It brings the same model, with just the parts that were on it");
    check(plateOf(Entity{0x100 + g_spawned.size(), 0x44}) == "JASON 1 ", "and with your plate");
    g_parts = {11, 2, 3};
    pick("Update");
    check(said("Press again to replace what was saved") && !has("0000000B"), "Update asks first");
    tap(VK_DOWN); tap(VK_RETURN);
    check(said("Press again to delete it") && has("Race Car|"), "and its first press doesn't count for Delete");
    pick("Update"); tap(VK_RETURN);
    check(said("Updated Race Car") && has("|0000000B,00000002,00000003|JASON 1\n"), "twice: what is on it now");
    g_parts.push_back(0xAA5F0C9F);
    tap(VK_RETURN); tap(VK_RETURN);
    g_parts = {1, 2, 3};
    pick("Spawn It"); frames(120);
    check(said("Spawned Race Car") && sorted() == Ids{2, 3, 11} && g_crashes == 0, "a saved hook is left out when the vehicle comes without it");
    pick("Update"); tap(VK_RETURN);
    g_parts.push_back(13);
    tap(VK_RETURN); tap(VK_RETURN);
    g_parts = {1, 2, 3};
    pick("Spawn It"); frames(120);
    check(said("Spawned Race Car, but 1 part differs"), "a part that doesn't go on is said, and it gives up");
    tap(VK_BACK); pick("Old One"); pick("Update");
    check(said("That's another model: save it as a new one"), "Update wants the same model");
    tap(VK_BACK); pick("Race Car"); pick("Delete"); tap(VK_RETURN);
    check(said("Deleted Race Car") && !has("Race Car|") && has("Old One|") && drawn("V-STR") && drawn("SAVED (2)"), "Delete");
    if (pictures) picture("garage");
    tap(VK_BACK);
    g_parts = {1, 2, 3, 0x35};  // a livery from the start, and not one of the model's own
    g_ride = Entity{0x77, 0x88};  // a car the shop doesn't know yet
    pick("Mod Shop"); pick("Paint"); on("Livery"); tap(VK_LEFT);
    check(drawn("< None >") && sorted() == Ids{1, 2, 3}, "Livery None takes off the one it came with");
    tap(VK_RIGHT);
    check(drawn("< Stock >") && sorted() == Ids{1, 2, 3, 0x35}, "and Stock brings it back");
    tap(VK_BACK); tap(VK_BACK);
    g_parts = {1, 2, 3};
    g_ride = kCar;
    g_inCar = false;
    pick("Vehicle"); pick("Repair");
    check(said("Get in a vehicle first") && g_fixed == 0, "Repair on foot only says so");
    g_inCar = true;
    tap(VK_RETURN);
    check(g_fixed == 1 && g_washed == 3, "Repair in a car, which comes out clean");
    g_washed = 0;
    pick("Wash");
    check(g_washed == 3 && g_fixed == 1 && said("Washed"), "Wash: the dirt and the marks, without a repair");
    pick("Unbreakable"); frames(40);
    check(g_godCar && g_carProofs == 0x1FF, "Unbreakable protects the car");
    g_health[0] = -0.2f; g_health[1] = 0.3f; frames(1);
    check(g_health[0] == 1 && g_health[1] == 0.9f && g_fixed == 2, "damage that got through is undone at once");
    g_inCar = false; frames(40);
    check(g_godCar, "it stays protected when you get out");
    tap(VK_RETURN); frames(2);
    check(!g_godCar && g_carProofs == 0x100, "and is as the game had it when switched off");
    check(!drawn("MPH"), "no speedometer on foot");
    on("Never Fall Off Bikes"); tap(VK_RETURN); frames(40);
    check(g_offBike == 1, "Never Fall Off Bikes");
    tap(VK_RETURN); frames(2);
    check(g_offBike == 0, "off: the game decides again");

    g_entering = Entity{0x77, 0x88};
    pick("No Key Needed"); frames(20);
    check(g_lockState == 1 && g_immobilized == 0, "No Key Needed: the car you walk up to opens and starts");
    g_entering = Entity{}; g_lockState = 2; g_immobilized = 3; g_inCar = true; frames(20);
    check(g_lockState == 1 && g_immobilized == 0, "and the one you sit in");
    tap(VK_RETURN); g_lockState = 2; g_immobilized = 3; frames(20);
    check(g_lockState == 2 && g_immobilized == 3, "switched off, it leaves cars alone");
    g_inCar = false; frames(2);
    const int fixedBefore = g_fixed;
    pick("Auto Repair"); g_inCar = true; frames(20);
    check(g_fixed == fixedBefore + 1, "Auto Repair repairs the car you get in");
    frames(120);
    check(g_fixed == fixedBefore + 1, "and leaves a whole car alone");
    g_health[1] = 0.5f; frames(40);
    check(g_fixed == fixedBefore + 2, "it repairs it when it is damaged");
    g_burst = true; frames(40);
    check(g_fixed > fixedBefore + 2, "or a tyre bursts");
    g_burst = false; g_health[1] = 0.9f;
    tap(VK_RETURN); g_inCar = false; frames(2);
    on("Brake Power"); for (int i = 0; i < 5; ++i) tap(VK_RIGHT);
    check(drawn("< 5x >"), "Brake Power: 5x");
    g_inCar = true; g_forward = 20; frames(5);
    check(g_held0 == 1, "nothing happens while you don't brake");
    g_keys('S', 1, 0, FALSE, FALSE, FALSE, FALSE); frames(1);
    check(std::fabs(g_held0 - (20 - 4 * 7.f / 60)) < 0.01f, "braking: four times a car's own brakes more, each frame");
    g_held0 = 1; g_forward = -5; frames(2);
    check(g_held0 == 1, "reversing is left alone");
    g_forward = 20; g_onWheels = false; frames(2);
    check(g_held0 == 1, "and so is a car off the ground");
    g_onWheels = true; tap(VK_RIGHT); g_keys('S', 1, 0, FALSE, FALSE, FALSE, FALSE); frames(1);
    check(drawn("< Instant >") && g_held0 == 0, "Instant stops you dead");
    g_keys('S', 1, 0, FALSE, FALSE, TRUE, TRUE); g_held0 = 1;
    tap(VK_RIGHT); g_inCar = false; frames(2);
    check(drawn("< Stock >"), "and Stock is the game's own again");
    const Entity other{0x55, 0x66}, mineNow = g_ride;
    pick("Infinite Fuel"); frames(90);
    check(g_tank == 25 && g_leastFuel == 0, "Infinite Fuel does nothing on foot");
    g_inCar = true; frames(5);
    check(g_tank == 50 && g_leastFuel == 1 && g_fuelOf == g_ride, "in a car the tank is full");
    g_leastFuel = 0; g_tank = 49; frames(90);
    check(g_tank == 50 && g_leastFuel == 1, "and filled again when the game takes that off");
    g_inCar = false; frames(90);
    check(g_leastFuel == 1, "it stays so when you get out");
    g_ride = other; g_inCar = true; frames(5);
    check(g_leastFuel == 1 && g_fuelOf == other, "the next car gets it too");
    g_inCar = false; tap(VK_RETURN); frames(5);
    check(g_leastFuel == 0 && g_fuelOf == other, "switched off, fuel runs down as usual");
    g_ride = mineNow;
    g_inCar = true; on("Infinite Boost"); tap(VK_RETURN); frames(3);
    check(said("This vehicle has no boost: the Mod Shop has nitrous, under Performance") && g_nitrous == 0 && g_charge[0] == 0, "Infinite Boost says when a vehicle has none");
    g_bottle = 6; g_nitrous = 2; g_boosting = true; frames(2);
    check(g_nitrous == 6, "nitrous is full once it has some");
    g_nitrous = 5; frames(1);
    check(g_nitrous == 6, "and filled again every frame while you use it");
    tap(VK_RETURN); frames(2); g_nitrous = 3; frames(30);
    check(g_nitrous == 3, "switched off, it runs out as usual");
    g_bottle = 0; g_boosting = false; g_nitrous = 0;
    g_charge[0] = 1; g_charge[1] = 4; g_charge[2] = 1; frames(30);
    check(g_charge[0] == 1, "nor is an electric car's boost touched while it is off");
    size_t beforeCharge = g_said.size();
    tap(VK_RETURN); frames(2);
    check(g_charge[0] == 4 && !saidAfter(beforeCharge, "This vehicle has no boost: the Mod Shop has nitrous, under Performance"), "Infinite Boost fills an electric car's boost");
    g_charge[0] = 3; frames(1);
    check(g_charge[0] == 4 && g_charge[1] == 4 && g_nitrous == 0, "and again every frame, its size left alone");
    tap(VK_RETURN); frames(2);
    g_charge[0] = g_charge[1] = g_charge[2] = 0;
    g_inCar = true; g_carSpeed = 44.704f; frames(120);
    check(drawn("100") && drawn("MPH") && drawn("PEAK 100") && drawn("200"), "the speedometer: 100 mph");
    pick("Speedometer");
    if (pictures) picture("speedometer");
    on("Unit"); tap(VK_RIGHT); frames(5);
    check(drawn("161") && drawn("KM/H") && drawn("320"), "or 161 km/h");
    g_carSpeed = 150; frames(120);
    check(drawn("540") && drawn("640"), "a jet gets twice the scale");
    tap(VK_LEFT);
    g_carSpeed = 0; frames(240);
    check(drawn("PEAK 336"), "the highest speed stays");
    g_gameCam = false; frames(20);
    check(!drawn("MPH"), "Hide In Shops: gone while the game shows a camera of its own, as in a mod shop");
    g_cinematicCam = true; frames(20);
    check(drawn("MPH"), "but not for the cinematic camera");
    g_gameCam = true; g_cinematicCam = false; g_room = 193537; frames(20);
    check(!drawn("MPH"), "gone while the car stands still inside a building");
    g_carSpeed = 10; frames(20);
    check(drawn("MPH"), "back once it drives");
    g_carSpeed = 0; frames(60);
    on("Hide In Shops"); tap(VK_LEFT); frames(20);
    check(drawn("MPH"), "switched off, it stays");
    tap(VK_RIGHT); g_room = 0; frames(20);
    check(drawn("MPH"), "and outside, it's there as before");
    float mphX = 0, mphY = 0, nowX = 0, nowY = 0;
    writtenAt("MPH", &mphX, &mphY);
    on("Move Right"); for (int i = 0; i < 10; ++i) tap(VK_LEFT);
    on("Move Up"); for (int i = 0; i < 20; ++i) tap(VK_RIGHT);
    frames(2);
    check(writtenAt("MPH", &nowX, &nowY) && std::fabs(nowX - (mphX - 0.1f)) < 0.001f && std::fabs(nowY - (mphY - 0.2f)) < 0.001f,
          "Move Right and Move Up: 10% to the left and 20% up");
    if (pictures) picture("speedometer_moved");
    for (int i = 0; i < 100; ++i) tap(VK_RIGHT);
    frames(2);
    check(writtenAt("MPH", &nowX, &nowY) && nowY > 0 && nowY < mphY - 0.2f, "it stops at the top of the screen");
    on("Back In Its Place"); tap(VK_RETURN); frames(2);
    check(writtenAt("MPH", &nowX, &nowY) && std::fabs(nowX - mphX) < 0.001f && std::fabs(nowY - mphY) < 0.001f &&
          said("The speedometer is back in its place"), "Back In Its Place");
    pick("Reset Peak"); frames(5);
    check(drawn("PEAK 0"), "until you reset it");
    on("Speedometer"); tap(VK_LEFT); frames(2);
    check(!drawn("MPH"), "and it can be switched off");
    on("Speedometer"); tap(VK_RIGHT);
    tap(VK_BACK);

    // Performance Test: a car that gains 5 m/s every second, on the game's clock (16 ms a frame).
    const auto launch = [](float seconds, float gain) {
        for (int i = 0; i < int(seconds * 1000 / 16); ++i) {
            g_clock += 16;
            g_carSpeed = std::max(0.f, g_carSpeed + gain * 0.016f);
            frames(1);
        }
    };
    pick("Performance Test");
    if (pictures) picture("performance_test");
    g_carSpeed = 10; pick("Start Test"); launch(0.05f, 0);
    check(said("Performance test: stop, close the menu, then go flat out") && drawn("STOP TO START THE TEST"), "Start Test waits for you to stop");
    g_carSpeed = 0; launch(0.05f, 0);
    check(drawn("READY   GO FLAT OUT"), "then says go");
    launch(6, 5);
    check(drawn("0-60 mph   5.30 s") && drawn("0-100 km/h   5.49 s") && drawn("0-100 mph   -") && drawn("1/4 mile   312 m to go"),
          "0-60 mph and 0-100 km/h on the way, timed from the frame the car moves");
    if (pictures) picture("performance_test_running");
    launch(8, 5);
    check(drawn("RESULT") && drawn("0-100 mph   8.88 s") && drawn("1/4 mile   12.62 s at 142 mph"), "it ends at the quarter mile, with the speed there");
    check(drawn("12.62 s, 142 mph"), "and the page shows the run");
    if (pictures) picture("performance_test_result");
    g_carSpeed = 0; g_clock += 11000; frames(2);
    check(!drawn("RESULT"), "the result goes after a while");
    pick("Start Test"); launch(0.05f, 0);
    launch(21, 2);
    check(drawn("PERFORMANCE TEST") && drawn("0-100 mph   -"), "a slow car past the line: it keeps timing until 100 mph");
    launch(1.5f, -3);
    check(drawn("RESULT") && drawn("0-100 mph   -") && drawn("1/4 mile   19.90 s at 90 mph"), "until you lift off");
    check(drawn("19.90 s, 90 mph") && drawn("12.62 s, 142 mph"), "Last Run has the slow run, Best In This Vehicle keeps the quick one");
    g_carSpeed = 0; g_clock += 11000; frames(2);
    pick("Start Test"); launch(0.05f, 0);
    launch(3, 10);
    g_inCar = false; launch(0.05f, 0);
    check(said("Performance test stopped: you left the vehicle") && !drawn("PERFORMANCE TEST"), "getting out stops it");
    g_carSpeed = 0;
    tap(VK_BACK); tap(VK_BACK);

    g_pos = game::vec(1, 2, 3);
    pick("Teleport");
    tap(VK_RETURN);
    check(said("Set a waypoint on the map first"), "To Waypoint without a waypoint");
    g_waypoint = true;
    tap(VK_RETURN); frames(700);
    check(g_pos.x == 1 && g_pos.z == 3 && !g_frozen, "no ground ever loads: back to where you were");
    tap(VK_RETURN); frames(30);
    check(g_frozen && g_pos.z > 50, "held above the spot while it loads");
    g_loaded = true; frames(3);
    check(g_pos.x == 500 && g_pos.z > 13 && g_pos.z < 14 && !g_frozen, "then put on the ground");
    tap(VK_DOWN); tap(VK_RETURN); frames(3);
    check(g_pos.x == 1 && g_pos.y == 2, "Back returns");
    pick("Places");
    check(drawn("Search") && drawn("Vice City") && drawn("Kelly County"), "Places: a search, and the areas");
    if (pictures) picture("places");
    pick("Vice City");
    check(drawn("Crosstown") && drawn("Part 0") && drawn("Loose Bench"), "a big area shows its parts first, and its loose places after them");
    pick("Crosstown");
    check(drawn("Rideout Customs"), "a part lists its places");
    tap(VK_RETURN); frames(3);
    check(g_pos.x == 510 && g_pos.y == 20 && g_pos.z > 13 && g_pos.z < 14, "a place takes you to the ground there");
    tap(VK_BACK); tap(VK_BACK);
    pick("Kelly County");
    check(drawn("Ambrosia Hill") && !drawn("Crosstown"), "a small area lists its places at once");
    bool cut = false;
    for (const std::string& s : g_drawn) cut = cut || (s.find("A Place With A Name") == 0 && s.find("...") != std::string::npos);
    check(cut, "a name too long for the box is cut short");
    tap(VK_BACK);
    pick("Search");
    for (const char c : std::string("LOWB")) tap(DWORD(c));
    check(drawn("Lowballers Customs") && !drawn("Rideout Customs") && drawn("1 found"), "Search finds a place by name");
    tap(VK_RETURN); frames(3);
    check(g_pos.x == 300 && g_pos.y == 40, "Enter takes you to the best match");
    for (int i = 0; i < 6; ++i) tap(VK_BACK);
    g_pos = game::vec(505, 25, 13.5f);
    pick("Saved Places"); tap(VK_RETURN);
    check(said("Saved as Near Rideout Customs") && drawn("Near Rideout Customs"), "Save This Spot names it after the nearest place");
    tap(VK_RETURN);
    check(said("Saved as Near Rideout Customs 2"), "a second one there gets a number");
    std::ifstream savedNow(std::filesystem::path(hook::folder() + L"Octane\\saved_places.txt"));
    const std::string savedText((std::istreambuf_iterator<char>(savedNow)), {});
    check(savedText.find("505.00|25.00|13.50|") != std::string::npos && savedText.find("|Near Rideout Customs 2\n") != std::string::npos,
          "saved_places.txt keeps the spot, the way you face and the name");
    if (pictures) picture("saved_places");
    pick("Near Rideout Customs 2");
    pick("Rename");
    for (size_t i = 0; i < std::strlen("Near Rideout Customs 2"); ++i) tap(VK_BACK);
    for (const char c : std::string("HOME")) tap(DWORD(c));
    tap(VK_RETURN);
    check(drawn("Go There") && said("Saved as Near Rideout Customs 2") && savedFileHas("|Home\n"), "Rename: typed in capitals, kept as Home");
    g_pos = game::vec(1, 2, 3);
    pick("Go There"); frames(3);
    check(g_pos.x == 505 && g_pos.y == 25 && g_pos.z == 13.5f, "Go There puts you on the spot");
    pick("Delete");
    check(said("Press again to delete it"), "Delete asks first");
    tap(VK_RETURN);
    check(said("Deleted Home") && !drawn("Home") && drawn("Near Rideout Customs"), "then deletes it");
    tap(VK_BACK); tap(VK_BACK);

    pick("Player"); pick("Jason & Lucia");
    tap(VK_RETURN); frames(70);
    g_score[jason] = -80; g_condition[jason] = 0; frames(70);
    check(g_score[jason] == -26 && g_condition[jason] == 1, "Lock Jason's Profile puts it back");
    tap(VK_UP); tap(VK_RETURN); frames(70);
    g_bondNow = 10; frames(70);
    check(g_bondNow == 40, "Lock Relationship too (and the cursor skips the plain texts)");
    if (pictures) picture("story");
    fake::make();
    DeleteFileW((hook::folder() + L"Octane\\training_before.txt").c_str());
    tap(VK_BACK); pick("Training");
    check(drawn("Looking for their levels..."), "Training looks for their levels first");
    frames(3);
    check(drawn("2 of 4") && drawn("Lock Skills") && drawn("1 of 4") && drawn("3 of 4") && drawn("4 of 4"), "and shows them");
    on("Strength"); tap(VK_RIGHT);
    check(fake::field(0, 0x14) == 2 && fake::field(0, 0x18) == 0 && fake::field(0, 0x1C) == 0 && fake::field(0, 4) == 10 &&
          said("Jason's strength: 3 of 4"), "Right: Jason's strength goes up a level, from nothing in it, with the body to match");
    check(fake::g_attr[1][30] == 110 && fake::g_attr[1][29] == 80 && fake::g_pedAttr[30] == 110 &&
          !fake::g_stats.empty() && fake::g_stats.back() == std::make_pair(0xBA36579Au, 2), "10 more health, the muscles and the game's statistic");
    {
        std::ifstream f(std::filesystem::path(hook::folder() + L"Octane\\training_before.txt"), std::ios::binary);
        const std::string all((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        check(all.find("jason strength 1 50 2") != std::string::npos, "what it was is kept, for Back To Before");
    }
    pick("Max Out");
    check(fake::field(0, 0x14) == 3 && fake::field(0, 0x20) == 3 && fake::field(0, 0x2C) == 3 && fake::g_attr[1][30] == 120 &&
          fake::g_attr[1][31] == 130 && said("Jason's training is at the top"), "Max Out: all at 4, with the health and stamina they bring");
    tap(VK_DOWN);
    check(here() == "Strength", "Lucia's strength");
    tap(VK_RIGHT);
    check(fake::field(1, 0x14) == 4 && fake::field(1, 4) == 16 && fake::g_attr[2][30] == 130 && fake::g_attr[2][29] == 100 &&
          said("Lucia's strength: 5, her special body"), "Lucia has one more: her special body, which brings no health");
    tap(VK_RIGHT); tap(VK_LEFT); tap(VK_LEFT);
    check(fake::field(1, 0x14) == 2 && fake::field(1, 4) == 9 && fake::g_attr[2][30] == 120, "and back down, losing a level's health");
    if (pictures) picture("training");
    // Lock Skills
    const auto skill = [](int who, size_t at) -> int32_t& { return fake::field(who, at); };
    on("Lock Skills"); tap(VK_RETURN); frames(60);
    check(said("Training skills locked"), "Lock Skills");
    const int strength = skill(0, 0x14), health = fake::g_attr[1][30], points = skill(1, 0x24);
    skill(1, 0x24) = points + 40; frames(60);
    check(skill(1, 0x24) == points, "points from a workout are taken back");
    skill(0, 0x14) = strength - 1; skill(0, 4) = 4 * (strength - 1) + 2; frames(60);
    check(skill(0, 0x14) == strength && skill(0, 4) == 4 * strength + 2 && fake::g_attr[1][30] == health, "a level the game took is back, and no health too much");
    skill(0, 0x14) = strength - 1; skill(0, 4) = 4 * (strength - 1) + 2; fake::g_attr[1][30] = health - 10; frames(60);
    check(skill(0, 0x14) == strength && fake::g_attr[1][30] == health, "nor too little when the game took that as well");
    on("Focus"); tap(VK_LEFT); frames(60);
    check(skill(0, 0x2C) == 2, "the page can still change them");
    tap(VK_RIGHT); frames(60);
    check(skill(0, 0x2C) == 3, "and the lock holds the new level");
    tap(VK_BACK); frames(60);
    skill(1, 0x24) = points + 40; frames(60);
    check(skill(1, 0x24) == points, "it works with the page closed");
    g_testClock += 5; skill(1, 0x24) = points + 7; frames(900);
    check(skill(1, 0x24) == points + 7, "a loading screen: another save's levels are left as they are");
    skill(1, 0x24) = points; frames(60);
    check(skill(1, 0x24) == points + 7, "and held from then on");
    {
        const int32_t was[3] = {skill(0, 0x14), skill(0, 0x20), skill(0, 0x2C)};
        skill(0, 0x14) = skill(0, 0x20) = skill(0, 0x2C) = 0; skill(0, 4) = 2; frames(900);
        check(!skill(0, 0x14) && !skill(0, 0x20) && !skill(0, 0x2C), "all levels at once: a save too");
        skill(0, 0x14) = was[0]; skill(0, 0x20) = was[1]; skill(0, 0x2C) = was[2]; skill(0, 4) = 4 * was[0] + 2; frames(900);
        check(skill(0, 0x14) == was[0], "and back");
    }
    skill(1, 0x24) = points; pick("Training"); frames(3);
    on("Lock Skills"); tap(VK_RETURN); frames(60);
    skill(1, 0x24) = points + 9; frames(60);
    check(skill(1, 0x24) == points + 9, "switched off, they are the game's again");
    skill(1, 0x24) = points;
    on("Back To Before"); tap(VK_RETURN);
    check(fake::field(0, 0x14) == 1 && fake::field(0, 0x18) == 50 && fake::field(0, 0x1C) == 2 && fake::field(0, 4) == 6 &&
          fake::field(0, 0x20) == 0 && fake::field(0, 0x24) == 10 && fake::field(0, 0x2C) == 2 && fake::field(0, 0x30) == 5 &&
          fake::field(1, 0x14) == 3 && fake::field(1, 4) == 13, "Back To Before: every level as it was, points and workouts too");
    check(fake::g_attr[1][30] == 100 && fake::g_attr[1][31] == 100 && fake::g_attr[2][30] == 130 &&
          said("The training levels are back as they were") &&
          GetFileAttributesW((hook::folder() + L"Octane\\training_before.txt").c_str()) == INVALID_FILE_ATTRIBUTES,
          "with their health and stamina, and nothing more to put back");
    fake::g_there = false;
    on("Strength"); tap(VK_RIGHT); frames(2);
    check(said("The training levels have moved: looking for them again") && drawn("Load a story save first.") &&
          fake::field(0, 0x14) == 1, "a save loading: nothing is written, and the page says so");
    fake::g_there = true;
    pick("Look Again"); frames(3);
    check((drawn("2 of 4") || drawn("< 2 of 4 >")) && drawn("Lock Skills"), "Look Again finds them");
    // The pad and the open menu. GameInput's bits: 1 Menu, 4 A, 8 B, 0x100 D-pad Left, 0x800 R1.
    g_held = {0x4 | 0x1, 0, 1.f, 0.5f, 0, 0.7f, 0};
    check(gameSees().buttons == 0x1 && gameSees().rightTrigger == 0, "menu open: no shooting and no buttons, but Options still pauses");
    check(gameSees().leftX == 0.5f && gameSees().rightX == 0.7f, "walking and looking still work");
    g_inCar = true; frames(2);
    check(gameSees().buttons == 0x1 && gameSees().rightTrigger == 0, "R2 held since before stays hidden in a car");
    g_held.rightTrigger = 0; gameSees(); g_held.rightTrigger = 1;
    check(gameSees().rightTrigger == 1, "pressed anew it is the gas");
    g_inCar = false; frames(2);
    g_held = {0x8, 0, 0, 0, 0, 0, 0};
    gameSees();
    tap(VK_F12);
    frames(30);
    check(g_drawn.empty(), "F12 closes it");
    check(gameSees().buttons == 0, "the circle that closed the menu does nothing in the game");
    g_held.buttons = 0; gameSees(); g_held.buttons = 0x8;
    check(gameSees().buttons == 0x8, "the next one does");
    g_held.buttons = 0x900;
    check(gameSees().buttons == 0x800, "R1 + D-pad Left: the game doesn't get the D-pad");
    g_held = {};

    const float kQuarter = 1.5707963f;
    auto flyTo = [&](float dx, float dy, float dz) {
        const Vector3 from = g_camAt;
        g_keys('W', 1, 0, FALSE, FALSE, FALSE, FALSE);
        frames(60);
        g_keys('W', 1, 0, FALSE, FALSE, TRUE, TRUE);
        frames(60);
        const float x = g_camAt.x - from.x, y = g_camAt.y - from.y, z = g_camAt.z - from.z;
        return x * dx + y * dy + z * dz > 0.95f * std::sqrt(x * x + y * y + z * z) && x * x + y * y + z * z > 300;
    };
    g_look = game::vec(0, 0, kQuarter);  // facing west, in radians, from 4 m behind
    g_eye = game::vec(g_pos.x + 4, g_pos.y, g_pos.z + 0.5f);
    tap(VK_PRIOR); frames(2);
    check(g_frozen && !g_visible && g_camOn, "Page Up: Noclip on: a camera of our own, and you are hidden");
    const int moves = g_moves;
    frames(30);
    check(g_moves == moves, "hanging still moves nothing");
    check(flyTo(-1, 0, 0), "forward goes where the camera looks: west");
    check(g_moves > moves && g_moves - moves <= 8, "you are only brought along now and then");
    check(std::fabs(g_pos.x - g_camAt.x) < 25, "and stay near the camera");
    g_look = game::vec(0.7853982f, 0, -kQuarter);
    check(flyTo(0.7071f, 0, 0.7071f), "east and half up");
    g_padNow.thumbRX = 32767;  // to the right: from east to south in a good half second
    g_padOn = true;
    frames(34);
    check(g_camTo.y < g_camAt.y - 13 && std::fabs(g_camAt.x - g_camTo.x) < 6, "the right stick turns the camera");
    g_padNow.thumbRX = 0;
    g_padNow.thumbLY = 32767;
    const Vector3 before = g_camAt;
    frames(60);
    check(g_camAt.y < before.y - 8, "and forward follows it: south");
    g_padOn = false;
    g_held = {0x4, 1, 1, 1, 1, 0.5f, 0};
    check(gameSees().buttons == 0 && gameSees().leftX == 0 && gameSees().rightX == 0, "while flying the game gets nothing from the pad");
    g_held = {};
    g_loaded = false;
    tap(VK_PRIOR); frames(2);
    check(!g_camOn && g_visible && std::fabs(g_pos.x - g_camAt.x) + std::fabs(g_pos.y - g_camAt.y) + std::fabs(g_pos.z - g_camAt.z) < 0.01f,
          "off: the game's camera is back, and you are where ours was");
    check(g_frozen, "held still while the ground there loads");
    g_loaded = true;
    frames(2);
    check(!g_frozen, "and let go when it has");

    // Noclip's combo on the pad: RB held and a button of your choice, with the menu closed.
    const auto padKey = [](DWORD code, bool down) { g_keys(code, 1, 0, FALSE, FALSE, down ? FALSE : TRUE, down ? FALSE : TRUE); frames(1); };
    const auto combo = [&](DWORD code) {
        padKey(VK_GAMEPAD_RIGHT_SHOULDER, true); padKey(code, true); padKey(code, false); padKey(VK_GAMEPAD_RIGHT_SHOULDER, false);
    };
    for (int i = 0; i < 8 && !drawn("HOME"); ++i) tap(g_drawn.empty() ? VK_F12 : VK_BACK);
    pick("Player"); pick("Movement"); on("Noclip Combo");
    check(here() == "Noclip Combo" && drawn("None"), "Noclip Combo: none to begin with");
    tap(VK_GAMEPAD_A);
    check(drawn("Waiting for a button"), "it asks for a button");
    tap(VK_GAMEPAD_Y);
    check(drawn("Waiting for a button"), "one pressed without RB is no combo");
    combo(VK_GAMEPAD_DPAD_LEFT);
    check(said("That one opens the menu") && !drawn("RB + D-pad Left"), "not the menu's own");
    tap(VK_GAMEPAD_A);
    combo(VK_GAMEPAD_Y);
    check(drawn("RB + Y") && drawn("HOME  >  PLAYER  >  MOVEMENT"), "RB + Y, and the menu stays where it was");
    tap(VK_F12); frames(30);
    g_held.buttons = 0x820;
    check(gameSees().buttons == 0x800, "the game gets RB but not the Y");
    g_held.buttons = 0; gameSees(); g_held = {};
    padKey(VK_GAMEPAD_RIGHT_SHOULDER, true); padKey(VK_GAMEPAD_Y, true); frames(2);
    check(g_camOn && g_drawn.empty(), "RB + Y: Noclip on, and the menu stays closed");
    padKey(VK_GAMEPAD_Y, false); padKey(VK_GAMEPAD_Y, true); padKey(VK_GAMEPAD_Y, false); padKey(VK_GAMEPAD_RIGHT_SHOULDER, false);
    frames(2);
    check(!g_camOn, "and off again");
    tap(VK_GAMEPAD_Y); frames(2);
    check(!g_camOn, "Y alone does nothing");
    tap(VK_F12); frames(2);
    combo(VK_GAMEPAD_Y); frames(2);
    check(!g_camOn && drawn("HOME  >  PLAYER  >  MOVEMENT"), "nor does the combo while the menu is open");
    on("Noclip Combo"); tap(VK_GAMEPAD_A); tap(VK_GAMEPAD_X);
    check(said("Noclip has no combo now") && drawn("None"), "X alone removes it");
    frames(60);

    {  // Shortcuts, in Settings
        for (int i = 0; i < 8 && !drawn("HOME"); ++i) tap(g_drawn.empty() ? VK_F12 : VK_BACK);
        pick("Settings"); pick("Shortcuts");
        check(drawn("Noclip Key") && drawn("Repair Vehicle") && drawn("Flip Upright") && drawn("To Waypoint"), "Shortcuts: Noclip's and the rest");
        on("God Mode");
        tap(VK_GAMEPAD_A); combo(VK_GAMEPAD_Y);
        check(drawn("RB + Y"), "God Mode on RB + Y");
        if (pictures) picture("shortcuts");
        on("Noclip Combo"); tap(VK_GAMEPAD_A); combo(VK_GAMEPAD_Y);
        check(said("God Mode has that combo"), "two can't share a combo");
        on("Heal"); tap(VK_GAMEPAD_A); combo(VK_GAMEPAD_Y);
        check(said("God Mode has that combo"), "nor two of the list");
        tap(VK_F12); frames(2);
        size_t from = g_said.size();
        combo(VK_GAMEPAD_Y); frames(2);
        check(saidAfter(from, "God Mode on") && *player::godMode() && g_drawn.empty(), "RB + Y with the menu closed: God Mode on");
        combo(VK_GAMEPAD_Y); frames(2);
        check(saidAfter(from, "God Mode off") && !*player::godMode(), "and off");
        tap(VK_F12); frames(2);
        on("To Waypoint");
        tap(VK_RETURN); tap(VK_F12);
        check(said("That key opens the menu"), "a key: not the menu's");
        tap(VK_RETURN); tap(VK_PRIOR);
        check(said("That's Noclip's key"), "nor Noclip's");
        tap(VK_RETURN); tap(VK_F5);
        check(drawn("F5"), "To Waypoint on F5");
        tap(VK_F12); frames(2);
        from = g_said.size();
        g_waypoint = false; tap(VK_F5); frames(2);
        check(saidAfter(from, "Set a waypoint on the map first") && g_drawn.empty(), "F5 with the menu closed runs it");
        tap(VK_F12); frames(2);
        on("To Waypoint"); tap(VK_RETURN); tap(VK_DELETE);
        check(said("To Waypoint has no key now"), "Delete removes it");
        on("God Mode"); tap(VK_GAMEPAD_A); tap(VK_GAMEPAD_X);
        check(said("God Mode has no combo now"), "and Square or X the combo");
        frames(60);
    }

    {  // Rewind: the tape
        using namespace goback::logic;
        const auto alike = [](float a, float b) { return std::fabs(a - b) < 0.002f; };
        bool same = true;
        for (float x : {-1.2f, 0.f, 0.7f}) for (float y : {-3.f, 0.f, 1.5f}) for (float z : {-2.5f, 0.f, 3.f}) {
            const Point back = toAngles(fromAngles({x, y, z}));
            same = same && alike(back.x, x) && alike(back.y, y) && alike(back.z, z);
        }
        check(same, "Rewind: angles come back as they were");
        const Point half = toAngles(between(fromAngles({0, 0, 3.0f}), fromAngles({0, 0, -3.0f}), 0.5f));
        check(std::fabs(half.z) > 3.1f, "halfway goes the short way around");
        Tape tape;
        for (int i = 0; i <= 60 * 40; ++i) { Moment m; m.at.x = float(i) / 60 * 10; tape.add(1.0 / 60, m); }
        check(tape.length() > 29.9 && tape.length() < 30.1, "the tape keeps 30 seconds");
        check(alike(tape.speed(tape.end() - 5).x, 10) && alike(tape.at(tape.end() - 5).at.x, tape.at(tape.end()).at.x - 50), "where you were 5 seconds ago, and how fast");
        const double ended = tape.end();
        const Moment still = tape.at(ended);
        for (int i = 0; i < 600; ++i) tape.add(1.0 / 60, still);
        check(tape.end() == ended, "standing still takes no tape");
        Tape walk;
        for (int i = 0; i <= 600; ++i) { Moment m; m.at.x = float(i) / 60; walk.add(1.0 / 60, m); }
        check(std::fabs(walk.speed(walk.end() - 1).x - 1) < 0.05f, "a slow walk is as slow on the tape");
        tape.cut(ended - 10);
        check(std::fabs(tape.length() - 20) < 0.1 && tape.end() < ended - 9.9, "what came after is cut off");
    }
    {  // and in the game
        const auto drive = [](int n) { for (int i = 0; i < n; ++i) { g_pos.y += 20.f / 60; frames(1); } };
        const Vector3 wasAt = g_pos;
        const bool wasIn = g_inCar, wasLoaded = g_loaded;
        const float wasBody = g_health[1];
        for (int i = 0; i < 8 && !drawn("HOME"); ++i) tap(g_drawn.empty() ? VK_F12 : VK_BACK);
        pick("Player"); pick("Movement"); on("Rewind");
        check(here() == "Rewind" && drawn("None"), "Rewind: no button to begin with");
        tap(VK_GAMEPAD_A); combo(VK_GAMEPAD_LEFT_SHOULDER);
        check(drawn("RB + LB"), "RB + LB");
        on("Rewind Speed"); tap(VK_LEFT); tap(VK_LEFT);
        check(drawn("< 1.0x >"), "as fast as it happened");
        if (pictures) picture("movement");
        tap(VK_F12); frames(2);
        const auto hold = [&](bool down) {
            padKey(VK_GAMEPAD_RIGHT_SHOULDER, down); padKey(VK_GAMEPAD_LEFT_SHOULDER, down);
        };
        g_inCar = true; g_loaded = true; g_pos = game::vec(100, 0, 5); g_turned = Vector3{};
        frames(5); drive(300);
        const float farthest = g_pos.y;
        g_health[1] = 0.3f; frames(1);
        const int fixedUntil = g_fixed;
        g_held = {}; gameSees();
        g_held.buttons = 0x400; gameSees(); g_held.buttons = 0xC00;  // the game's wheel: LB held, RB turns its page
        check(gameSees().buttons == 0xC00 && gameSees().buttons == 0xC00, "LB before RB: the game keeps both");
        padKey(VK_GAMEPAD_LEFT_SHOULDER, true); padKey(VK_GAMEPAD_RIGHT_SHOULDER, true); frames(2);
        check(!g_frozen, "and it is no rewind");
        hold(false); g_held = {}; gameSees();
        g_held.buttons = 0x800; gameSees(); g_held.buttons = 0xC00;
        check(gameSees().buttons == 0x800 && gameSees().buttons == 0x800, "RB before LB: the game doesn't get the LB");
        g_held.buttons = 0x400;
        check(gameSees().buttons == 0, "not even when RB is let go first");
        g_held = {}; gameSees();
        hold(true); frames(120);
        check(g_frozen && drawn("REWIND") && g_pos.y < farthest - 30 && g_pos.y > farthest - 45, "held: you go back the way you came");
        if (pictures) picture("rewind");
        g_flings = 0;
        hold(false); frames(5);
        check(!g_frozen && !drawn("REWIND") && g_flings == 3 && std::fabs(g_flung.y - 20) < 0.5f, "let go: on from there, as fast as you were");
        check(g_fixed == fixedUntil + 1 && g_health[1] > 0.85f, "and the crash didn't happen to the car");
        const float there = g_pos.y;
        hold(true); frames(900);
        check(!g_frozen && g_pos.y < 1 && there > 1, "at the end of the tape it holds you, then lets go by itself");
        hold(false); frames(2);
        g_pos.y = 0; frames(2); drive(120);
        g_pos.x += 500; frames(5);
        size_t from = g_said.size();
        hold(true); frames(2);
        check(!g_frozen && saidAfter(from, "Nothing to rewind yet"), "never back across a teleport");
        hold(false); drive(120);
        g_mission = true; frames(2); from = g_said.size();
        hold(true); frames(2);
        check(!g_frozen && saidAfter(from, "No rewind during a mission"), "not in a mission");
        hold(false); g_mission = false; frames(2); drive(120);
        g_loaded = false;
        hold(true); frames(60); hold(false); frames(5);
        check(g_frozen, "held still while the ground there loads");
        g_loaded = true; frames(2);
        check(!g_frozen, "and let go when it has");
        drive(120);
        hold(true); frames(30);
        check(g_frozen, "going back once more");
        g_inCar = false; frames(2);
        check(!g_frozen, "taken out of the vehicle: it is let go");
        hold(false); frames(2);
        for (int i = 0; i < 8 && !drawn("HOME"); ++i) tap(g_drawn.empty() ? VK_F12 : VK_BACK);
        pick("Player"); pick("Movement"); on("Rewind"); tap(VK_GAMEPAD_A); tap(VK_GAMEPAD_X);
        check(said("Rewind has no combo now"), "X alone takes the button away");
        g_inCar = wasIn; g_loaded = wasLoaded; g_health[1] = wasBody; g_pos = wasAt; g_turned = Vector3{};
        frames(60);
    }

    for (int i = 0; i < 8 && !drawn("HOME"); ++i) tap(g_drawn.empty() ? VK_F12 : VK_BACK);
    pick("Player"); pick("Cash & Bank"); on("Fill Wallet");
    check(drawn("Fill Wallet") && drawn("$146"), "the wallet");
    tap(VK_RETURN); frames(20);
    check(g_cash == 20000 && said("Your wallet has $20,000 now") && drawn("$20,000"), "Fill Wallet");
    tap(VK_RETURN); frames(5);
    check(said("Your wallet is full: the game's limit is $20,000"), "a full one is said");
    tap(VK_DOWN); tap(VK_RETURN);
    g_cash = 6000; frames(200);
    check(g_cash == 6000, "Keep Wallet Full waits until you run low");
    g_cash = 4000; frames(200);
    check(g_cash == 20000, "and then fills it");
    tap(VK_UP); tap(VK_UP);
    check(drawn("Add to BuckMe") && drawn("< $100,000 >") && drawn("$50,000"), "BuckMe, and how much");
    if (pictures) picture("cash");
    tap(VK_RETURN); frames(5);
    check(g_bank == 100000 && said("$50,000 added: your BuckMe account is at its limit now"), "only what fits is added");
    tap(VK_RETURN); frames(5);
    check(said("Your BuckMe account is at its limit"), "a full account is said");
    g_bank = 0;
    for (int i = 0; i < 4; ++i) tap(VK_LEFT);
    tap(VK_RETURN); frames(5);
    check(g_bank == 1000 && said("$1,000 added to BuckMe"), "a small amount");
    tap(VK_DOWN); tap(VK_DOWN);
    g_cashRefused = true; g_cash = 100;
    const size_t talk = g_said.size();
    frames(1200);
    check(g_cash == 100 && g_said.size() == talk, "refused: it stays quiet");
    tap(VK_UP); tap(VK_RETURN); frames(30);
    check(said("The game added no cash: try again in a moment, outside a mission"), "by hand it says so");

    // Street Races, on a straight road to the north.
    {   // file by file: Windows may hold on to the folder itself for a moment
        std::error_code wrong;
        std::vector<std::filesystem::path> old;
        for (const auto& f : std::filesystem::directory_iterator(hook::folder() + L"Octane\\ghosts", wrong)) old.push_back(f.path());
        for (const auto& f : old) std::filesystem::remove(f, wrong);
    }
    const size_t ghostsBefore = g_spawned.size();
    const int goneBefore = g_removed;
    const auto ghostTold = [] { for (const std::string& t : g_drawn) if (t.rfind("GHOST   ", 0) == 0) return true; return false; };
    const auto drive = [](float metres, float speed) {  // metres a second, 60 frames a second
        for (float m = 0; m < metres; m += speed / 60) {
            g_pos.y += speed / 60;
            g_clock += 17;
            frames(1);
        }
    };
    for (int i = 0; i < 8 && !drawn("HOME"); ++i) tap(g_drawn.empty() ? VK_F12 : VK_BACK);
    check(read().find("race|Dock Run|0|0.50000|1") != std::string::npos, "the races of Octane 1.x come along");
    g_inCar = false;
    pick("Street Races");
    check(drawn("YOUR RACES") && drawn("Dock Run") && drawn("0:09.00"), "Street Races lists them with their best time");
    if (pictures) picture("races");
    pick("Record a Route");
    check(said("Get in the driver's seat first"), "on foot it only says so");
    g_inCar = true; g_loaded = true;
    g_pos = game::vec(50, 0, 12);
    tap(VK_RETURN); frames(1);
    check(drawn("Finish Recording") && drawn("RECORDING   0 m"), "recording");
    drive(500, 30);
    if (pictures) picture("recording");
    pick("Finish Recording"); frames(1);
    check(drawn("Race 2") && read().find("race|Race 2|0|") != std::string::npos, "a recorded route is saved");
    pick("Race 2");
    check(drawn("HOME  >  STREET RACES  >  RACE 2") && drawn("None yet") && drawn("Race"), "its page");
    tap(VK_RETURN); frames(3);
    check(g_pos.x == 50 && g_pos.y < 1 && !g_frozen && drawn("3") && drawn("0:00.00") && !drawn("Race Again"), "on the start line, the menu closes, 3");
    check(g_marks == 1 && g_marked.y > 150, "the first checkpoint is on the map");
    g_held0 = 1; g_carSpeed = 5; g_clock += 16; frames(1);
    check(g_held0 == 0, "held on the line until GO");
    if (pictures) picture("countdown");
    g_clock += 3000; frames(1);
    check(drawn("GO!") && drawn("CHECKPOINT 1 / 3"), "GO");
    g_held0 = 1; g_clock += 16; frames(1);
    check(g_held0 == 1, "and let go");
    const int began = g_clock;
    drive(200, 40);
    check(drawn("CHECKPOINT 2 / 3") && g_marked.y > 300, "a checkpoint");
    if (pictures) picture("racing");
    drive(310, 40);
    check(drawn("NEW BEST TIME") && g_marks == 0, "the finish");
    if (pictures) picture("result");
    check(g_clock - began > 12000, "the clock ran");
    const std::string first = read();
    check(first.find("best|1|") != std::string::npos, "the best time is saved");
    const std::filesystem::path ghosts = hook::folder() + L"Octane\\ghosts";
    const auto ghostFiles = [&ghosts] {
        std::error_code none;
        int n = 0;
        for (const auto& f : std::filesystem::directory_iterator(ghosts, none)) n += f.is_regular_file();
        return n;
    };
    check(ghostFiles() == 1 && g_spawned.size() == ghostsBefore, "and the run is kept as the ghost; there was none to race yet");
    frames(700);
    check(g_drawn.empty() || !drawn("NEW BEST TIME"), "the result goes away");
    tap(VK_F12);
    tap(VK_BACK); on("Race Again"); tap(VK_RETURN); frames(3);
    g_clock += 3000; frames(1);
    frames(70);  // its vehicle is made and dressed meanwhile
    check(g_spawned.size() == ghostsBefore + 1 && g_spawned.back() == spawner::modelKey("vstr"), "the second time the ghost's vehicle is made");
    check(g_ghost.frozen && !g_ghost.solid && !isGhost(g_ride), "held still, with nothing to bump into, and you stay in yours");
    drive(200, 20);
    check(std::fabs(g_ghost.at.x - 50) < 0.1f && g_ghost.at.y > g_pos.y + 100 && std::fabs(g_ghost.at.z - g_pos.z) < 0.1f, "it drives as fast as you did then, ahead of you");
    check(g_ghost.visible && g_ghost.look == ghost::logic::kLook && ghostTold(), "see-through, with how far away it is");
    if (pictures) picture("ghost");
    const auto behind = [] { for (const std::string& t : g_drawn) if (t.find("   +") != std::string::npos) return true; return false; };
    check(behind(), "the second time it says how far behind you are");
    frames(60);
    check(!drawn("CHECKPOINT 2 / 3"), "nothing is drawn while the game is paused");
    g_clock += 16; g_inCar = false; frames(200);
    check(said("Race stopped: you left the vehicle") && g_marks == 0, "leaving the vehicle ends it");
    check(g_removed == goneBefore + 1, "and the ghost goes with it");
    g_inCar = true;
    tap(VK_F12); pick("Race 2"); pick("Rename");
    for (const char c : std::string("BEACH RUN")) tap(DWORD(c));
    if (pictures) picture("rename");
    tap(VK_RETURN); frames(1);
    check(read().find("race|Beach Run|") != std::string::npos && drawn("HOME  >  STREET RACES  >  BEACH RUN"), "Rename");
    if (pictures) picture("race");
    // A slower run leaves the ghost as it is; a faster one takes its place; switched off there is none.
    const auto run = [&](float speed) {
        const size_t had = g_spawned.size();
        on("Race"); tap(VK_RETURN); frames(3);
        g_clock += 3000; frames(1);
        frames(80);
        drive(510, speed);
        frames(700);
        tap(VK_F12);
        return int(g_spawned.size() - had);
    };
    const auto ghostText = [&ghosts] {
        std::string all;
        for (const auto& f : std::filesystem::directory_iterator(ghosts)) all += std::string(std::istreambuf_iterator<char>(std::ifstream(f.path(), std::ios::binary).rdbuf()), {});
        return all;
    };
    const std::string slow = ghostText();
    const int gone = g_removed;
    check(run(25) == 1 && ghostText() == slow && g_removed == gone + 1, "a slower run leaves the ghost as it is, and its vehicle goes at the finish");
    check(run(60) == 1 && ghostText() != slow && ghostFiles() == 1, "a faster one becomes the ghost");
    check(settings().find("race.ghost") != std::string::npos, "its switch is saved");
    // Rivals.
    {
        const auto away = [](int i) { return std::next(g_rolling.begin(), i)->second; };
        const auto start = [&] { on("Race"); tap(VK_RETURN); frames(3); };
        float closest = 1000;            // that a rival came to the car standing on the road
        const auto race = [&](float metres, float speed) {
            for (float m = 0; m < metres; m += speed / 60) {
                roll();
                if (g_rolling.count(0xF001)) for (int i = 0; i < 3; ++i) closest = std::min(closest, std::hypot(away(i).at.x - g_rolling[0xF001].at.x, away(i).at.y - g_rolling[0xF001].at.y));
                g_pos.y += speed / 60; g_carSpeed = speed; g_clock += 17; frames(1);
            }
        };
        tap(VK_BACK);
        check(g_rolling.empty() && here() != "", "no rivals until you want some");
        pick("Rivals");
        on("How Many"); tap(VK_LEFT); tap(VK_LEFT); tap(VK_LEFT);
        check(drawn("< 3 >") && drawn("Medium"), "three of them");
        if (pictures) picture("rivals_page");
        tap(VK_BACK); pick("Dock Run");
        check(drawn("After your first finish"), "a race without a run of yours has none yet");
        tap(VK_RETURN); frames(3);
        check(said("No rivals yet: finish this race once, so they know the road") && drawn("3") && g_rolling.empty(), "and says why");
        g_clock += 16; g_inCar = false; frames(200); g_inCar = true;
        tap(VK_F12); tap(VK_BACK); pick("Beach Run");
        const size_t had = g_spawned.size();
        g_rolling.clear();
        start();
        check(drawn("YOUR RIVALS ARE COMING") && !drawn("0:00.00"), "the start waits for them");
        frames(80); g_clock += 16; frames(1);
        check(g_drivers == 3 && g_rolling.size() == 3 && g_spawned.size() >= had + 3 && drawn("0:00.00"), "three cars with a driver each, then the countdown");
        check(std::fabs(away(0).at.y - 10) < 1.5f && std::fabs(away(2).at.y - 30) < 1.5f && away(0).at.x < 49 && away(1).at.x > 51 && away(0).speed == 0, "one behind the other ahead of you, standing");
        check(drawn("4TH / 4") && g_inCar && !isGhost(g_ride), "you are the last, in your own car");
        check(!ghostTold(), "the ghost isn't there before GO");
        if (pictures) picture("rivals_start");
        g_clock += 3000; frames(1);
        g_rolling[0xF001].at = game::vec(48.4f, 95, g_pos.z);
        race(40, 10);
        {
            std::vector<float> rows;
            for (const std::string& s : g_strokes) {
                float x = 0, y = 0;
                if (s[0] == 'T' && s.size() > 2 && s.substr(s.size() - 2) == " m" && s.find("   ") != std::string::npos && std::istringstream(s.substr(2)) >> x >> y) rows.push_back(y);
            }
            bool apart = rows.size() == 8;  // three rivals and the ghost, each with its shadow
            for (size_t i = 0; i + 2 < rows.size(); i += 2) for (size_t k = i + 2; k < rows.size(); k += 2) apart = apart && std::fabs(rows[i] - rows[k]) > 0.015f;
            check(apart, "their names don't cover each other");
        }
        if (pictures) picture("rivals");
        race(110, 28);
        g_rolling.erase(0xF001);
        check(closest > 2.2f && closest < 4, "round a car that stands on the road");
        check(away(0).orders > 5 && away(0).at.y > g_pos.y - 60 && away(0).speed > 20, "they drive");
        g_jammed = true;
        for (auto& [id, r] : g_rolling) r.speed = 0;
        race(180, 60);
        check(drawn("1ST / 4"), "you pass them");
        const float stood = away(2).at.y;
        race(20, 5);
        check(away(2).at.y > stood + 2, "one that is stuck is put back on the road");
        g_jammed = false;
        race(200, 60);
        const auto told = [](const char* what) { for (const std::string& t : g_drawn) if (t.find(what) != std::string::npos) return true; return false; };
        check(told("1ST OF 4     "), "first at the finish");
        if (pictures) picture("rivals_result");
        const int removedBefore = g_removed;
        const size_t made = g_spawned.size();
        tap(VK_F12); tap(VK_BACK); on("Race Again"); tap(VK_RETURN); frames(3);
        check(g_drivers == 3 && std::fabs(away(1).at.y - 20) < 1.5f, "again: the same ones, back at the start");
        check(g_spawned.size() <= made + 1, "nobody new is made");
        for (int i = 0; i < 90; ++i) {  // drivers who don't wait
            for (auto& [id, r] : g_rolling) r.to = game::vec(50, 400, 5), r.told = 40;
            roll(); g_clock += 16; frames(1);
        }
        check(drawn("0:00.00") && std::fabs(away(0).at.y - 10) < 1.5f && std::fabs(away(1).at.y - 20) < 1.5f && away(0).speed < 0.1f, "nobody leaves before GO");
        g_log.clear();
        g_clock += 1560; frames(1);     // 3 s since the countdown began
        race(60, 1);                    // you crawl: they are gone, and finish without you
        check(drawn("4TH / 4") && away(0).at.y > 400, "they finish without you");
        int reports = 0, dodged = 0;
        for (const std::string& line : g_log) if (line.find("went round traffic") != std::string::npos) ++reports, dodged += line.find("traffic 0 times") == std::string::npos;
        check(reports == 3 && !dodged, "the ghost that overtakes them is no traffic");
        race(3, 1);
        g_pos.y += 1; g_clock += 16;
        g_inCar = false; frames(200); g_inCar = true;
        check(g_removed >= removedBefore + 6, "and go when the race is over, drivers and cars");
        g_noDrivers = true; g_rolling.clear();
        tap(VK_F12); pick("Beach Run"); start(); frames(120); g_clock += 16; frames(1);
        check(said("The rivals couldn't be made") && drawn("0:00.00"), "without them you race alone");
        g_clock += 16; g_inCar = false; frames(200); g_inCar = true;
        g_noDrivers = false;
        tap(VK_F12); tap(VK_BACK); pick("Beach Run"); start();
        g_inCar = false; frames(60); g_inCar = true;
        const int left = g_removed;
        frames(120);
        check(g_removed >= left && said("Race stopped: you left the vehicle"), "leaving while they are made");
        tap(VK_F12); tap(VK_BACK); pick("Rivals");
        on("How Many"); for (int i = 0; i < 3; ++i) tap(VK_RIGHT);
        check(settings().find("race.rivals") != std::string::npos, "their settings are saved");
        tap(VK_BACK); pick("Beach Run");
        g_rolling.clear(); g_carSpeed = 0;
    }
    {   // A missed checkpoint, and back to the one before.
        const auto told = [](const char* what) { for (const std::string& t : g_drawn) if (t.find(what) != std::string::npos) return true; return false; };
        race::backToLast(); frames(1);
        check(said("You're not in a race"), "no way back without a race");
        on("Race"); tap(VK_RETURN); frames(3);
        g_clock += 3000; frames(80);
        g_carSpeed = 40;
        drive(120, 40);
        g_turned = game::vec(0.05f, 0.3f, 0.1f);
        drive(80, 40);
        check(drawn("CHECKPOINT 2 / 3") && !drawn("CHECKPOINT MISSED"), "the first checkpoint");
        for (int i = 0; i < 30; ++i) g_pos.x += 1, drive(0.5f, 30);
        drive(150, 40);
        check(drawn("CHECKPOINT 2 / 3") && drawn("CHECKPOINT MISSED") && told("Settings > Shortcuts"), "driving by the second one is told, and what helps");
        if (pictures) picture("missed");
        const int clockThen = g_clock;
        g_loaded = false; g_held0 = 1;
        tap(VK_F12); tap(VK_BACK); on("Last Checkpoint"); 
        check(drawn("Restart Race"), "both are in the menu");
        if (pictures) picture("race_running");
        tap(VK_RETURN);
        for (int i = 0; i < 20; ++i) g_clock += 16, frames(1);
        const float line = g_pos.y;
        check(line > 155 && line < 165 && g_pos.x == 50 && g_held0 == 0 && !g_frozen, "back at the first one, held until the road is loaded");
        check(g_turned.x == 0.05f && g_turned.y == 0 && g_turned.z == 0.1f, "facing as you did, upright");
        g_loaded = true;
        for (int i = 0; i < 8; ++i) g_clock += 16, frames(1);
        check(g_held0 == 40 && !drawn("CHECKPOINT MISSED") && drawn("CHECKPOINT 2 / 3") && g_clock > clockThen, "on as fast as you were, with the clock running");
        drive(200, 40);
        check(drawn("CHECKPOINT 3 / 3"), "this time it counts");
        race::restart(); frames(3);
        check(g_pos.y < 1 && drawn("CHECKPOINT 1 / 3") && drawn("3"), "Restart Race");
        g_clock += 3000; frames(1); g_clock += 16; frames(1);
        drive(20, 40);
        race::backToLast(); frames(3);
        check(g_pos.y < 1 && drawn("3"), "before the first checkpoint it is the start line");
        g_clock += 16; g_inCar = false; frames(200); g_inCar = true;
        g_turned = {}; g_carSpeed = 0;
        tap(VK_F12); pick("Beach Run");
    }
    pick("Delete Race");
    check(said("Press again to delete this race") && drawn("Delete Race"), "deleting asks first");
    tap(VK_RETURN); frames(1);
    check(!drawn("Beach Run") && drawn("Dock Run") && read().find("Beach Run") == std::string::npos, "Delete Race");
    check(ghostFiles() == 0, "and its ghost");
    check(read().find("race|Dock Run|0|0.50000|1|0000000000000000") == std::string::npos, "a race from before has an id of its own now");
    g_inCar = false;

    // Unlocks.
    locks::build();
    const auto flagsAre = [](std::vector<uint8_t> want) { return std::equal(want.begin(), want.end(), locks::g_flags); };
    for (int i = 0; i < 8 && !drawn("HOME"); ++i) tap(g_drawn.empty() ? VK_F12 : VK_BACK);
    pick("Player"); pick("Unlocks"); frames(10);
    check(drawn("1 of 2") && drawn("1 of 1") && flagsAre({0, 9, 4, 14, 0, 0}), "Unlocks counts what is locked and changes nothing");
    if (pictures) picture("unlocks");
    pick("Vehicle Parts"); frames(60);
    check(flagsAre({14, 9, 4, 14, 0, 0}) && drawn("0 of 2"), "vehicle parts open, a paid edition's stays");
    check(said("Unlocks: the vehicle parts are open. Open the shop again to see them"), "and it says so");
    pick("Weapons"); pick("Clothes & Looks"); frames(60);
    check(flagsAre({14, 9, 14, 14, 14, 0}), "weapons and clothes too, but not what the game never hands out");
    locks::g_flags[0] = 0;
    frames(700);
    check(flagsAre({14, 9, 14, 14, 14, 0}), "loading a save locks it: it opens again");
    on("Vehicle Parts"); tap(VK_RETURN); frames(60);
    check(flagsAre({0, 9, 14, 14, 14, 0}) && said("Unlocks: the locks are back on the vehicle parts"), "switched off, the locks are back");
    on("Weapons"); tap(VK_RETURN); on("Clothes & Looks"); tap(VK_RETURN); frames(60);
    check(flagsAre({0, 9, 4, 14, 0, 0}), "on all of them");
    tap(VK_BACK); tap(VK_BACK);
    pick("Settings"); on("Reset to Default"); tap(VK_RETURN); frames(70);
    check(said("Press again to reset every option") && settings().find("story.lock_jason=1") != std::string::npos,
          "Reset to Default asks first");
    tap(VK_RETURN); frames(70);
    {
        const std::string now = settings();
        check(said("Every option is back to its default") && now.find("story.lock_jason=0") != std::string::npos &&
              now.find("story.lock_relationship=0") != std::string::npos && now.find("menu.key=123") != std::string::npos &&
              now.find("menu.seen=search,body_armor,clean,regen,") != std::string::npos, "then every option is back, but what you've seen stays");
    }

    check(g_hidden >= 3 && g_stale == 0, "nothing old is left in ViceHook's window to flash up later");
    {  // every page: the help of each row fits, and nothing drawn while the tests ran passed the box's edge
        std::vector<menu::Page*> todo{menu::first()}, seen;
        int helps = 0, long3 = 0;
        std::string wide;
        while (!todo.empty()) {
            menu::Page* p = todo.back();
            todo.pop_back();
            if (std::find(seen.begin(), seen.end(), p) != seen.end()) continue;
            seen.push_back(p);
            p->rows.clear();
            if (p->fill) p->fill(*p);
            for (const menu::Row& r : p->rows) {
                if (r.target) todo.push_back(r.target);
                if (r.help.empty()) continue;
                ++helps;
                const auto lines = menu::helpLines(r.help);
                if (lines.size() > 4) { ++long3; std::printf("      %d lines: %s\n", int(lines.size()), r.help.c_str()); }
                for (const auto& l : lines)
                    if (hud::width(l, 0.0175f) > 0.235f - 2 * 0.009f) wide = l;
            }
        }
        std::printf("      %d pages, %d helps\n", int(seen.size()), helps);
        check(helps > 50 && wide.empty(), wide.empty() ? "the help of every row fits its box" : ("too wide: " + wide).c_str());
        check(long3 == 0, "no help is longer than four lines");
        for (const auto& t : g_outside) std::printf("      past the edge: %s\n", t.c_str());
        check(g_outside.empty(), "no text of the menu passed its edges");
    }
    std::printf("\n%d passed, %d failed\n", g_passed, g_failed);
    return g_failed ? 1 : 0;
}
