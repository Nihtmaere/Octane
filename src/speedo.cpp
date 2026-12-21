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
bool g_hide = true;                                   // out of the way of the game's own screens
int g_unit = 0, g_place = 0, g_size = 1;
float g_right = 0, g_up = 0;                          // moved from its place, in hundredths of the screen
Vehicle g_car;
float g_speed = 0, g_shown = 0, g_peak = 0;            // metres a second
double g_last = 0;

void draw() {
    static int s_face = -1, s_pieces[kPieces];
    static bool s_loaded = false;
    if (!s_loaded) {
        s_face = hook::picture("dial\\face.png");
        for (int i = 0; i < kPieces; ++i) s_pieces[i] = hook::picture(format("dial\\seg_%02d.png", i));
    }
    s_loaded = true;
    const float shape = hud::shape(), size = kSize[g_size], w = size / shape;
    const float x0 = g_place == 1 ? 0.5f - w / 2 : 1.f - w - 0.026f / shape, y0 = g_place == 2 ? 0.045f : 0.955f - size;
    const float x = std::clamp(x0 + g_right / 100, 0.f, 1.f - w), y = std::clamp(y0 - g_up / 100, 0.f, 1.f - size);  // never off the screen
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
        hud::write(format("%d", step * i), px, py, 0.056f * size, kGrey);
    }
    hud::write(format("%.0f", speed), x + w / 2, y + size * 0.49f, 0.2f * size, kWhite);
    hud::write(g_unit ? "KM/H" : "MPH", x + w / 2, y + size * 0.625f, 0.062f * size, kCyan);
    hud::write(format("PEAK %.0f", g_peak * kPerMetre[g_unit]), x + w / 2, y + size * 0.86f, 0.056f * size, kGrey);
}

}  // namespace

void start() {
    config::bind("speedometer.on", &g_on);
    config::bind("speedometer.hide", &g_hide);
    config::bind("speedometer.unit", &g_unit, 0, 1);
    config::bind("speedometer.place", &g_place, 0, 2);
    config::bind("speedometer.size", &g_size, 0, 2);
    config::bind("speedometer.right", &g_right, -100, 100);
    config::bind("speedometer.up", &g_up, -100, 100);
}

bool metric() { return g_unit == 1; }

menu::Page* page() {
    static menu::Page s_page;
    s_page.title = "Speedometer";
    s_page.news = {"speedo_move", "speedo_hide"};
    s_page.fill = [](menu::Page& p) {
        p.toggle("Speedometer", &g_on, "A dial with your speed while you drive, fly or sail.");
        p.toggle("Hide In Shops", &g_hide, "Out of the way while the game shows its own screens: in mod shops, and in cutscenes. "
                 "It also hides while you stand still inside a building.").fresh = "speedo_hide";
        p.choice("Unit", &g_unit, kUnits, "Miles or kilometres an hour.");
        p.choice("Place", &g_place, kPlaces, "Where it is on the screen.");
        p.choice("Size", &g_size, kSizes, "How large the dial is.");
        p.number("Move Right", &g_right, -100.f, 100.f, 1.f, "%.0f%%", "Moves it sideways from its place, out of the way of the game's choices. Below 0 is to the left.").fresh = "speedo_move";
        p.number("Move Up", &g_up, -100.f, 100.f, 1.f, "%.0f%%", "Moves it up from its place. Below 0 is down.").fresh = "speedo_move";
        p.button("Back In Its Place", "Undoes the moving.", [] { g_right = g_up = 0; say("The speedometer is back in its place"); });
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
    // Mod shops show their own camera, and some of their menu's views the game's with the car standing still inside: the shop
    // is a building of its own (seen in game, 2026-12-19). Cutscenes have their own camera too.
    static Timer s_look{0.25};
    static bool s_hidden = false;
    if (s_look.due(now))
        s_hidden = g_hide && ((!CAM::IS_GAMEPLAY_CAM_RENDERING() && !CAM::IS_CINEMATIC_CAM_RENDERING()) ||
                              (g_speed < 0.5f && INTERIOR::GET_INTERIOR_FROM_ENTITY(v) != 0));
    if (s_hidden) return;
    static Timer timer{1.0 / 15};  // the overlay is painted again whenever something on it changed: not every frame
    if (timer.due(now)) g_shown = g_speed;
    draw();
}

}  // namespace speedo
