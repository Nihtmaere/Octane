#include "common.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <dwrite.h>
#include <filesystem>
#include <fstream>
#include <unordered_map>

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

bool sure(const std::string& ask) {
    static std::string s_asked;
    static double s_until = 0;
    const double now = seconds();
    if (s_asked == ask && now <= s_until) {
        s_asked.clear();
        return true;
    }
    s_asked = ask;
    s_until = now + 3;
    say(ask);
    return false;
}

bool keep(const std::wstring& path, const std::string& text) {
    const std::filesystem::path file(path), fresh(path + L".new");
    std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
    out << text;
    out.close();
    std::error_code wrong;
    if (out) std::filesystem::rename(fresh, file, wrong);
    return out && !wrong;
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

namespace {
std::wstring folderOf(HMODULE module) {
    wchar_t path[MAX_PATH] = L"";
    const DWORD n = GetModuleFileNameW(module, path, MAX_PATH);
    std::wstring s(path, n);
    const size_t slash = s.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : s.substr(0, slash + 1);
}

std::wstring ownFolder() {
    static const char s_here = 0;
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&s_here), &self);
    return folderOf(self);
}
}  // namespace

std::wstring folder() { return folderOf(GetModuleHandleW(L"ViceHook.dll")); }

std::wstring homeIn(std::wstring folder) {
    const std::wstring own = L"\\Octane\\";
    const bool inside = folder.size() >= own.size() && _wcsicmp(folder.c_str() + folder.size() - own.size(), own.c_str()) == 0;
    return inside ? folder : folder + L"Octane\\";
}
std::wstring homeOf(const std::wstring& hook, const std::wstring& plugin) {
    const std::wstring beside = homeIn(hook), own = homeIn(plugin);
    const auto there = [](const std::wstring& home) { return GetFileAttributesW((home + L"clothes.txt").c_str()) != INVALID_FILE_ATTRIBUTES; };
    return !there(beside) && there(own) ? own : beside;
}
std::wstring home() {
    static const std::wstring s_home = homeOf(folder(), ownFolder());
    return s_home;
}
std::string pictureIn(const std::wstring& home, const std::wstring& hook, const std::string& file) {
    if (home == hook) return file;
    if (home == homeIn(hook)) return "Octane\\" + file;
    const int size = WideCharToMultiByte(CP_UTF8, 0, home.c_str(), int(home.size()), nullptr, 0, nullptr, nullptr);
    std::string full(size_t(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, home.c_str(), int(home.size()), full.data(), size, nullptr, nullptr);
    return full + file;
}
int picture(const std::string& file) { return createTexture(pictureIn(home(), folder(), file).c_str()); }

std::string name() {
    const uint32_t v = getHookVersion();
    const HMODULE dll = GetModuleHandleW(L"ViceHook.dll");
    const bool vise = dll && GetProcAddress(dll, "vise_compat_vicehook_init");
    return format("%u.%u.%u%s", v >> 16, (v >> 8) & 255, v & 255, vise ? " (VISE)" : "");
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

int vehicles(std::vector<Vehicle>* out) {
    static const auto fn = find<int (*)(int, Entity*, int)>("worldGetAll");
    out->resize(1024);
    const int n = fn ? fn(1, out->data(), int(out->size())) : -1;
    out->resize(size_t(std::clamp(n, 0, int(out->size()))));
    return n;
}

std::vector<uint32_t> parts(const Vehicle& v) {
    std::vector<uint32_t> out(1024);
    const int n = reader() ? reader()(v, out.data(), int(out.size())) : 0;
    out.resize(size_t(n < 0 ? 0 : n > int(out.size()) ? int(out.size()) : n));
    return out;
}

// The Cargobob's cargo hook, and the hook it brings (Towhook Large 1). The game makes an object of its own for it, and crashed in the
// same moment reading something that object didn't have (1.0.2.1, 2026-12-17). No other model has either.
bool crashes(uint32_t part) { return part == 0xAA5F0C9F || part == 0x11106FD2; }

bool addPart(const Vehicle& v, uint32_t part) {
    if (crashes(part)) return false;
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

namespace {
// ViceHook draws text with DirectWrite in Segoe UI Semibold, `size` times the window's height (its GDI way: the same font).
// Measured here the same way at 100 units, so the measure is a share of that size.
IDWriteFactory* writer() {
    static IDWriteFactory* s_factory = [] {
        IDWriteFactory* f = nullptr;
        using Make = HRESULT(WINAPI*)(DWRITE_FACTORY_TYPE, REFIID, IUnknown**);
        const HMODULE dll = LoadLibraryW(L"dwrite.dll");
        const auto make = dll ? reinterpret_cast<Make>(reinterpret_cast<void*>(GetProcAddress(dll, "DWriteCreateFactory"))) : nullptr;
        if (make && FAILED(make(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&f)))) f = nullptr;
        return f;
    }();
    return s_factory;
}

float measure(const std::string& text) {  // at a height of 100; -1 without DirectWrite
    static IDWriteTextFormat* s_format = nullptr;
    IDWriteFactory* f = writer();
    if (f && !s_format &&
        FAILED(f->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                   100.f, L"en-us", &s_format)))
        s_format = nullptr;
    if (!s_format) return -1;
    std::wstring wide(text.size() + 1, L'\0');
    wide.resize(size_t(MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), &wide[0], int(wide.size()))));
    IDWriteTextLayout* layout = nullptr;
    if (FAILED(f->CreateTextLayout(wide.c_str(), UINT32(wide.size()), s_format, 1e6f, 1e3f, &layout))) return -1;
    DWRITE_TEXT_METRICS m{};
    const bool ok = SUCCEEDED(layout->GetMetrics(&m));
    layout->Release();
    return ok ? m.widthIncludingTrailingWhitespace : -1;
}
}  // namespace

float width(const std::string& text, float size) {
    static std::unordered_map<std::string, float> s_known;
    if (s_known.size() > 4000) s_known.clear();
    auto it = s_known.find(text);
    if (it == s_known.end()) {
        float w = measure(text);
        if (w < 0) w = 58.f * float(text.size());  // without DirectWrite: wider than most letters
        it = s_known.emplace(text, w).first;
    }
    return it->second / 100.f * size / shape();
}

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

int lead() {
    const uint32_t who = uint32_t(PLAYER::VI_GET_PLAYER_CHARACTER_HASH(PLAYER::GET_PLAYER_INDEX()));
    return who == kLeads[0] ? 0 : who == kLeads[1] ? 1 : -1;
}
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
