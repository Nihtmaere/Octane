// Octane - Speedometer: a round dial that lights up with the speed of the vehicle you're in. The dial is Octane's own, from 1.1.0; its
// pictures are made by tools/dial.py. It shows speed, not revs: how to read the engine's isn't known.
#include "features.h"

#include <algorithm>
#include <cmath>

namespace speedo {
namespace {

const std::vector<std::string> kUnits = {"mph", "km/h"}, kPlaces = {"Bottom Right", "Bottom Centre", "Top Right"}, kSizes = {"Small", "Medium", "Large"};
constexpr float kPerMetre[] = {2.2369363f, 3.6f};      // a second, in each unit
constexpr int kStep[] = {25, 40};                      // from one number to the next: 200 mph or 320 km/h at the end
constexpr float kSize[] = {0.17f, 0.21f, 0.26f};       // of the window's height
// As in tools/dial.py: the ring's pieces, where it starts and how far it goes (degrees, clockwise from the right), its radius and a
// piece's picture as parts of the dial's size.
constexpr int kPieces = 54, kMarks = 8;
constexpr float kStart = 135.f, kSweep = 270.f, kRing = 0.425f, kBox = 0.125f;
constexpr uint32_t kGrey = 0xA59CBDFF, kCyan = 0x19F0FFFF, kWhite = 0xFFFFFFFF;

bool g_on = true;
int g_unit = 0, g_place = 0, g_size = 1;
Vehicle g_car;
float g_speed = 0, g_shown = 0, g_peak = 0;            // metres a second
double g_last = 0;

// A picture keeps its shape only if the window's is known.
float windowShape() {
    static float s_shape = 16.f / 9.f;
    const HWND window = GetForegroundWindow();
    DWORD process = 0;
    RECT r;
    GetWindowThreadProcessId(window, &process);
    if (process == GetCurrentProcessId() && GetClientRect(window, &r) && r.right > 0 && r.bottom > 0) s_shape = float(r.right) / float(r.bottom);
    return s_shape;
}

void write(const std::string& text, float x, float middle, float size, uint32_t color) { drawText(text.c_str(), x, middle - size * 0.74f, size, color, 1); }

void draw() {
    static int s_face = -1, s_pieces[kPieces];
    static bool s_loaded = false;
    if (!s_loaded) {
        s_face = createTexture("Octane\\dial\\face.png");
        for (int i = 0; i < kPieces; ++i) s_pieces[i] = createTexture(format("Octane\\dial\\seg_%02d.png", i).c_str());
    }
    s_loaded = true;
    const float shape = windowShape(), size = kSize[g_size], w = size / shape;
    const float x = g_place == 1 ? 0.5f - w / 2 : 1.f - w - 0.026f / shape, y = g_place == 2 ? 0.045f : 0.955f - size;
    const auto around = [&](float part, float radius, float* px, float* py) {
        const float a = (kStart + kSweep * part) * 0.01745329f;
        *px = x + w * (0.5f + radius * std::cos(a));
        *py = y + size * (0.5f + radius * std::sin(a));
    };
    int step = kStep[g_unit];
    while (g_peak * kPerMetre[g_unit] > float(step * kMarks) && step < 1000) step *= 2;  // faster than the dial: twice the scale
    const float speed = g_shown * kPerMetre[g_unit], lit = speed / float(step * kMarks) * float(kPieces);

    float px, py;
    if (s_face >= 0) drawImage(s_face, x, y, w, size, 1.f);
    for (int i = 0; i < kPieces && float(i) < lit; ++i) {
        around((float(i) + 0.5f) / float(kPieces), kRing, &px, &py);
        if (s_pieces[i] >= 0) drawImage(s_pieces[i], px - w * kBox / 2, py - size * kBox / 2, w * kBox, size * kBox, std::min(1.f, lit - float(i)));
    }
    for (int i = 0; i <= kMarks; ++i) {
        around(float(i) / float(kMarks), 0.295f, &px, &py);
        write(format("%d", step * i), px, py, 0.056f * size, kGrey);
    }
    write(format("%.0f", speed), x + w / 2, y + size * 0.49f, 0.2f * size, kWhite);
    write(g_unit ? "KM/H" : "MPH", x + w / 2, y + size * 0.625f, 0.062f * size, kCyan);
    write(format("PEAK %.0f", g_peak * kPerMetre[g_unit]), x + w / 2, y + size * 0.86f, 0.056f * size, kGrey);
}

}  // namespace

void start() {
    config::bind("speedometer.on", &g_on);
    config::bind("speedometer.unit", &g_unit, 0, 1);
    config::bind("speedometer.place", &g_place, 0, 2);
    config::bind("speedometer.size", &g_size, 0, 2);
}

menu::Page* page() {
    static menu::Page s_page;
    s_page.title = "Speedometer";
    s_page.active = [] { return g_on; };
    s_page.fill = [](menu::Page& p) {
        p.toggle("Speedometer", &g_on, "A dial with your speed while you drive, fly or sail.");
        p.choice("Unit", &g_unit, kUnits, "Miles or kilometres an hour.");
        p.choice("Place", &g_place, kPlaces, "Where it is on the screen.");
        p.choice("Size", &g_size, kSizes, "How large the dial is.");
        p.button("Reset Peak", "Your highest speed in this vehicle starts again.", [] { g_peak = g_speed; }).value = [] {
            return format("%.0f %s", g_peak * kPerMetre[g_unit], kUnits[size_t(g_unit)].c_str());
        };
    };
    return &s_page;
}

void tick(double now) {
    const float dt = float(std::clamp(now - g_last, 0.0, 0.25));
    g_last = now;
    const Vehicle v = g_on && !noclip::flying() ? game::myVehicle() : Vehicle{};
    if (!v.valid()) return;
    if (v != g_car) g_speed = g_shown = g_peak = 0;
    g_car = v;
    const float raw = ENTITY::GET_ENTITY_SPEED(v);
    if (std::isfinite(raw) && raw >= 0 && raw < 1000) g_speed += (raw - g_speed) * (1.f - std::exp(-dt / 0.12f));
    if (g_speed < 0.05f) g_speed = 0;
    g_peak = std::max(g_peak, g_speed);
    static Timer timer{1.0 / 15};  // the overlay is painted again whenever something on it changed: not every frame
    if (timer.due(now)) g_shown = g_speed;
    draw();
}

}  // namespace speedo
