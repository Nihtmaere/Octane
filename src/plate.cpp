// Octane - License Plate: your own text on a vehicle's plates, up to 8 letters and digits. The game has no native for it any more, but
// still the routines that write a plate and show it (found by VISE, see CREDITS.md). Repairs and new parts may bring the old plate
// back, so what was asked for is looked after while the vehicle exists.
#include "features.h"

#include <algorithm>
#include <cstring>

#ifdef OCTANE_TEST
bool testPlate(const Vehicle& v, std::string* text);         // what is on it; false: it has none
bool testSetPlate(const Vehicle& v, const std::string& text);
#endif

namespace plate {
namespace {

constexpr size_t kMost = 8, kKept = 40;
constexpr int kTries = 5;       // in a row, before a plate that doesn't take it is left alone

struct Plate {
    Vehicle v;
    std::string text;            // empty: this one is left as it is
    bool yours = false;          // from Every Vehicle You Drive: follows your text when you change it
    int tries = 0;
};
std::vector<Plate> g_plates;     // oldest first
std::string g_text;
bool g_every = false;
menu::Naming g_naming;

// Capitals and digits, and no more than fit: also for what stands in a file.
std::string clean(const std::string& text) {
    std::string out;
    for (char c : text) {
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c == ' ' && !out.empty())) out += c;
    }
    if (out.size() > kMost) out.resize(kMost);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

#ifdef OCTANE_TEST
bool shown(const Vehicle& v, std::string* text) { return testPlate(v, text); }
bool write(const Vehicle& v, const std::string& text) { return testSetPlate(v, text); }
#else
constexpr uint32_t kObject = 0xD35050, kLooks = 0x4EC8C40, kParts = 0x4E68150, kPlate = 0x37D880, kWrite = 0x38A34C0, kRead = 0x12941F0,
                   kShow = 0x3D3B2B0;

uint8_t* base() { return static_cast<uint8_t*>(getGameBase()); }
template <typename Fn> Fn routine(uint32_t place) { return reinterpret_cast<Fn>(base() + place); }

bool peek(const void* from, void* to, size_t size) {
    SIZE_T got = 0;
    return reinterpret_cast<uintptr_t>(from) >= 0x10000 && ReadProcessMemory(GetCurrentProcess(), from, to, size, &got) && got == size;
}

bool known() {
    static const bool s_known = [] {
        struct Start { uint32_t at; std::vector<uint8_t> bytes; };
        const Start starts[] = {
            {kObject, {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x76, 0x22, 0x70, 0xFF, 0x48, 0x85, 0xC0, 0x74}},
            {kLooks, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x04, 0x00, 0x75, 0x3A, 0x81, 0xE1, 0xFF, 0xFF, 0x01, 0x00,
                      0x0F, 0xAF, 0x0D, 0x89, 0x53, 0xCF, 0x05}},
            {kParts, {0x89, 0xC8, 0x25, 0x00, 0x00, 0x3E, 0x00, 0x3D, 0x00, 0x00, 0x04, 0x00, 0x75, 0x3A, 0x81, 0xE1, 0xFF, 0xFF, 0x01, 0x00,
                      0x0F, 0xAF, 0x0D, 0x79, 0x5E, 0xD5, 0x05}},
            {kPlate, {0x48, 0x83, 0xE1, 0xF0, 0x48, 0x8B, 0x41, 0x28, 0x48, 0x85, 0xC0, 0x74, 0x12, 0x8B, 0x88, 0x54, 0x08}},
            {kWrite, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xB9, 0x88, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x84,
                      0x32, 0x01, 0x00, 0x00, 0x31, 0xC0, 0x45, 0x89, 0xCB}},
            {kRead, {0x48, 0x8B, 0x81, 0x88, 0x00, 0x00, 0x00, 0x48, 0x8D, 0x91, 0x80, 0x00, 0x00, 0x00, 0x48, 0x89, 0xC1, 0xE9}},
            {kShow, {0x48, 0x83, 0xE1, 0xF0, 0x48, 0x8B, 0x41, 0x28, 0x48, 0x85, 0xC0, 0x74, 0x15, 0x49, 0x89, 0xD0, 0x8B, 0x88, 0x54, 0x08}},
        };
        bool ok = base() && getGameVersion() == 1794606036;
        for (const Start& s : starts) {
            uint8_t now[32];
            ok = ok && peek(base() + s.at, now, s.bytes.size()) && !std::memcmp(now, s.bytes.data(), s.bytes.size());
        }
        note(ok ? "plate: this build's plate routines are known" : "plate: this game build's plates are unknown");
        return ok;
    }();
    return s_known;
}

struct Place { void* owner = nullptr; uint8_t* plate = nullptr; uint32_t handle = 0; };

// Where the vehicle's plate is; nothing while its model isn't drawn, or when it has no plate.
bool find(const Vehicle& v, Place* out) {
    if (!known() || !v.valid() || !ENTITY::DOES_ENTITY_EXIST(v)) return false;
    alignas(16) Vehicle ref = v;
    const uint8_t* object = routine<const uint8_t* (*)(const Vehicle*)>(kObject)(&ref);
    if (!object || !peek(object + 0x9C, &out->handle, sizeof out->handle) || !out->handle) return false;
    const uint8_t* looks = routine<const uint8_t* (*)(uint32_t)>(kLooks)(out->handle);
    if (!looks || !peek(looks + 8, &out->owner, sizeof out->owner) || !out->owner) return false;
    out->plate = routine<uint8_t* (*)(void*)>(kPlate)(out->owner);
    void* font = nullptr;
    return out->plate && peek(out->plate + 0x88, &font, sizeof font) && font;
}

std::string readAt(const Place& p) {
    char text[kMost + 1] = {};
    const char* now = routine<const char* (*)(void*)>(kRead)(p.plate);
    return now && peek(now, text, kMost) ? std::string(text) : std::string();
}

bool shown(const Vehicle& v, std::string* text) {
    Place p;
    if (!find(v, &p)) return false;
    *text = readAt(p);
    return true;
}

bool write(const Vehicle& v, const std::string& text) {
    Place p;
    if (!find(v, &p)) return false;
    routine<int (*)(void*, const char*, int, int)>(kWrite)(p.plate, text.c_str(), 0, int(kMost));  // it centers the text
    routine<void (*)(void*, void*)>(kShow)(p.owner, p.plate);
    // The vehicle's parts keep a copy, for when its model is made anew. As the game does it when it gives out a plate.
    const std::string now = readAt(p);
    uint8_t* parts = routine<uint8_t* (*)(uint32_t)>(kParts)(p.handle);
    uint8_t was[9];
    if (now.size() == kMost && parts && peek(parts + 0x508, was, sizeof was)) {
        std::memcpy(parts + 0x508, now.data(), kMost);
        parts[0x510] = uint8_t(was[8] | 1);
    }
    return true;
}
#endif

Plate* of(const Vehicle& v) {
    for (Plate& p : g_plates) if (p.v == v) return &p;
    return nullptr;
}

void remember(const Vehicle& v, const std::string& text, bool yours) {
    if (Plate* p = of(v)) {
        *p = Plate{v, text, yours, 0};
        return;
    }
    if (g_plates.size() >= kKept) g_plates.erase(g_plates.begin());
    g_plates.push_back({v, text, yours, 0});
}

// Puts it back if the vehicle shows something else.
void look(Plate& p) {
    std::string now;
    if (p.text.empty() || p.tries >= kTries || !shown(p.v, &now)) return;
    if (clean(now) == p.text) {
        p.tries = 0;
        return;
    }
    write(p.v, p.text);
    if (!p.tries || p.tries == kTries - 1)
        note(format("plate: '%s' was '%s'%s", p.text.c_str(), now.c_str(), p.tries ? ", and it doesn't stay: left alone" : ""));
    ++p.tries;
}

void putOn(const Vehicle& v) {
    std::string now;
    if (!shown(v, &now)) return say("There is no plate to write on here");
    remember(v, g_text, false);
    look(g_plates[size_t(of(v) - g_plates.data())]);
    say("The plate says " + g_text);
}

void random() {
    const Vehicle v = game::myVehicle();
    if (!v.valid()) return say("Get in a vehicle first");
    remember(v, "", false);
    vh::invoke<void>(0x627BE048D91DF1C7ull, v);  // _RESET_VEHICLE_NUMBER_PLATE_TEXT: the game gives it a new one
    std::string now;
    say(shown(v, &now) && !clean(now).empty() ? "The plate says " + clean(now) : std::string("A new plate from the game"));
}

void fillText(menu::Page& p) {
    g_naming.fill(p, kMost, [](const std::string& text) {
        if (clean(text).empty()) return say("Letters and digits only");
        g_text = clean(text);
        for (Plate& plate : g_plates) if (plate.yours) plate.text = g_text, plate.tries = 0;
        const Vehicle v = game::myVehicle();
        if (v.valid()) putOn(v);
        else say("Your plate text is " + g_text);
        menu::back();
    }, "text");
}

}  // namespace

std::string own(const Vehicle& v) {
    const Plate* p = of(v);
    return p ? p->text : std::string();
}

void give(const Vehicle& v, const std::string& text) {
    if (v.valid() && !clean(text).empty()) remember(v, clean(text), false);
}

void start() {
    config::bind("plate.text", &g_text);
    config::bind("plate.every", &g_every);
}

menu::Page* page() {
    static menu::Page s_page, s_text;
    s_text.title = "Plate Text";
    s_text.fill = fillText;
    s_page.title = "License Plate";
    s_page.fill = [](menu::Page& p) {
        menu::Row& text = p.open("Plate Text", &s_text, "Your text: up to 8 letters, digits and spaces. Saving it also puts it on the vehicle you're in.");
        text.pick = [] { g_naming.start(); };
        text.value = [] { return g_text.empty() ? std::string("None") : g_text; };
        p.button("Put It On", "Your text on the plates of the vehicle you're in.", [] {
            const Vehicle v = game::myVehicle();
            if (g_text.empty()) return say("Write your Plate Text first");
            if (!v.valid()) return say("Get in a vehicle first");
            putOn(v);
        });
        p.toggle("Every Vehicle You Drive", &g_every, "Each one gets your text as you drive it. One that has a plate of its own from here or from My Garage keeps that.");
        p.button("Random Plate", "The game gives the vehicle you're in a new plate, as cars on the street have.", random);
    };
    return &s_page;
}

void tick(double now) {
    static Timer timer{0.5};
    if (!timer.due(now)) return;
    g_text = clean(g_text);      // it may come from the file
    if (g_every && !g_text.empty()) {
        const Vehicle v = game::driving();
        if (v.valid() && !of(v)) remember(v, g_text, true);
    }
    g_plates.erase(std::remove_if(g_plates.begin(), g_plates.end(), [](const Plate& p) { return !ENTITY::DOES_ENTITY_EXIST(p.v); }), g_plates.end());
    for (Plate& p : g_plates) look(p);
}

}  // namespace plate
