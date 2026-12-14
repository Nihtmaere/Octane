#include "common.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

uint32_t joaat(const char* text) {
    uint32_t h = 0;
    for (; *text; ++text) {
        const unsigned char c = static_cast<unsigned char>(*text >= 'A' && *text <= 'Z' ? *text + 32 : *text);
        h += c;
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    return h + (h << 15);
}

std::string format(const char* pattern, ...) {
    char text[512];
    va_list args;
    va_start(args, pattern);
    vsnprintf(text, sizeof text, pattern, args);
    va_end(args);
    return text;
}

void note(const std::string& text) { logLine(("[Octane] " + text).c_str()); }

void say(const std::string& text) {
    showNotification(text.c_str());
    note(text);
}

#ifdef OCTANE_TEST
double g_testClock = 100.0;  // the tests move time themselves
double seconds() { return g_testClock; }
#else
double seconds() {  // GetTickCount64 only moves every 16 ms: too coarse for anything that flies
    static const double s_rate = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return double(f.QuadPart);
    }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return double(t.QuadPart) / s_rate;
}
#endif

namespace hook {

std::wstring folder() {
    wchar_t path[MAX_PATH] = L"";
    const DWORD n = GetModuleFileNameW(GetModuleHandleW(L"ViceHook.dll"), path, MAX_PATH);
    std::wstring s(path, n);
    const size_t slash = s.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : s.substr(0, slash + 1);
}

std::wstring homeIn(std::wstring folder) {
    const std::wstring own = L"\\Octane\\";
    const bool inside = folder.size() >= own.size() && _wcsicmp(folder.c_str() + folder.size() - own.size(), own.c_str()) == 0;
    return inside ? folder : folder + L"Octane\\";
}
std::wstring home() { return homeIn(folder()); }
int picture(const std::string& file) {  // ViceHook looks beside itself
    return createTexture((home() == folder() ? file : "Octane\\" + file).c_str());
}

namespace {
template <typename Fn>
Fn find(const char* name) {
#ifdef OCTANE_TEST
    const HMODULE dll = GetModuleHandleW(nullptr);  // the test program stands in for it
#else
    const HMODULE dll = GetModuleHandleW(L"ViceHook.dll");
#endif
    return dll ? reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(dll, name))) : nullptr;
}
}  // namespace

bool blockKey(int key) {
    static const auto fn = find<decltype(&blockGameKey)>("blockGameKey");
    if (!fn) return false;
    fn(key);
    return true;
}

namespace { bool g_keyDown[256]; }
bool keyDown(int key) { return key > 0 && key < 256 && g_keyDown[key]; }
void setKeyDown(int key, bool down) { if (key > 0 && key < 256) g_keyDown[key] = down; }

static auto giver() {
    static const auto fn = find<decltype(&::giveWeapon)>("giveWeapon");
    return fn;
}
bool canGiveWeapons() { return giver() != nullptr; }
bool giveWeapon(const Ped& ped, uint32_t key) { return giver() && giver()(ped, key); }

static auto reader() {
    static const auto fn = find<decltype(&getVehicleParts)>("getVehicleParts");
    return fn;
}
bool canChangeParts() { return reader() != nullptr; }

std::vector<uint32_t> parts(const Vehicle& v) {
    std::vector<uint32_t> out(1024);
    const int n = reader() ? reader()(v, out.data(), int(out.size())) : 0;
    out.resize(size_t(n < 0 ? 0 : n > int(out.size()) ? int(out.size()) : n));
    return out;
}

bool addPart(const Vehicle& v, uint32_t part) {
    static const auto fn = find<decltype(&addVehiclePart)>("addVehiclePart");
    return fn && fn(v, part);
}

bool removePart(const Vehicle& v, uint32_t part) {
    static const auto fn = find<decltype(&removeVehiclePart)>("removeVehiclePart");
    return fn && fn(v, part);
}

static auto payer() {
    static const auto fn = find<decltype(&addStoryCash)>("addStoryCash");
    return fn;
}
bool canAddCash() { return payer() != nullptr; }
bool addCash() { return payer() && payer()(); }

bool pad(VhPad* out) {
    static const auto fn = find<decltype(&getPadState)>("getPadState");
    return fn && fn(out);
}

}  // namespace hook

namespace later {
namespace { std::function<void()> g_job; }

bool busy() { return bool(g_job); }

void run(std::function<void()> job) {
    if (g_job) return say("One at a time");
    g_job = std::move(job);
}

void script() {
    for (;;) {
        if (g_job && game::me().valid()) {
            g_job();
            g_job = nullptr;
        }
        WAIT(0);
    }
}
}  // namespace later

namespace hud {
namespace {
bool g_used = false, g_dirty = false;
double g_wipeUntil = 0;
}  // namespace

void used() { g_used = true; }

// ViceHook hides its window when nothing is drawn, with the last picture still in it, and the next time shows it before painting: the
// closed menu flashed up when the speedometer came on. So an empty picture goes in before the window is hidden: a rectangle without a
// size, long enough for ViceHook's own thread to paint it.
void wipe(double now) {
    if (g_used) {
        g_dirty = true;
        g_wipeUntil = 0;
    } else if (g_dirty) {
        if (g_wipeUntil <= 0) g_wipeUntil = now + 0.5;
        drawRect(0, 0, 0, 0, 0xFF);
        g_dirty = now < g_wipeUntil;
    }
    g_used = false;
}

float shape() {
    static float s_shape = 16.f / 9.f;
    const HWND window = GetForegroundWindow();
    DWORD process = 0;
    RECT r;
    GetWindowThreadProcessId(window, &process);
    if (process == GetCurrentProcessId() && GetClientRect(window, &r) && r.right > 0 && r.bottom > 0) s_shape = float(r.right) / float(r.bottom);
    return s_shape;
}
void write(const std::string& text, float x, float middle, float size, uint32_t color, int align) {
    used();
    drawText(text.c_str(), x, middle - size * 0.74f, size, color, align);
}
}  // namespace hud

namespace game {

Ped me() { return PLAYER::PLAYER_PED_ID(); }
Vehicle myVehicle() { return PED::GET_VEHICLE_PED_IS_USING(me(), FALSE); }
Vehicle driving() {
    const Vehicle v = myVehicle();
    const Ped self = me();
    return v.valid() && VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1) == self ? v : Vehicle{};
}
Entity mover() {
    const Vehicle v = myVehicle();
    return v.valid() ? v : me();
}
Vector3 vec(float x, float y, float z) {
    Vector3 v;
    v.x = x;
    v.y = y;
    v.z = z;
    return v;
}
bool ground(const Vector3& under, float* z) {
    uint64_t height[2] = {0, 0};  // whole cells: the game may write more than the float
    Vector3 normal;
    if (!MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(under, reinterpret_cast<Any>(height), reinterpret_cast<Any>(&normal))) return false;
    std::memcpy(z, height, sizeof *z);
    return true;
}

Vector3 position(const Entity& e) { return ENTITY::GET_ENTITY_COORDS(e, FALSE); }

}  // namespace game
