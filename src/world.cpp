// Octane - World: the time, the weather, the wind, and how busy the streets are.
//
// The weather is set the game's persistent way: SET_WEATHER_TYPE's cells are (type, now, persist, over time, seconds, flags, ?).
// With now and persist, both the weather before and after become that type, the game's weather cycle stops, and flag 2 switches
// the clouds at once; with now alone the game only jumps to the type if its cycle has it, and carries on from there. These
// meanings, and that a negative wind speed gives the wind back to the weather, come from Kerosene's published weather notes
// (research/weather/NOTES.md, Kerosene 0.9.2), read from game build 1.0.2.1; see CREDITS.md.
// A save that loads or a mission can set another weather over it, so a weather that should stay is looked at again and again.
#include "features.h"

namespace world {
namespace {

struct Weather { const char* id; const char* name; };  // id: the type's name in the game's weather.xml
const Weather kWeathers[] = {
    {"", "The Game's Own"},
    {"am_highpressure", "Bright and Clear"},
    {"am_clear", "Clear"},
    {"am_sunny", "Sunny"},
    {"am_scattered_clouds", "A Few Clouds"},
    {"am_clouds", "Cloudy"},
    {"am_mixed", "Mixed Clouds"},
    {"am_mixed_heavy", "Heavy Clouds"},
    {"am_overcast_light", "Light Overcast"},
    {"am_overcast", "Overcast"},
    {"am_haze", "Hazy"},
    {"am_misty", "Misty"},
    {"am_fog", "Fog"},
    {"am_veryfoggy", "Thick Fog"},
    {"am_seafog", "Sea Fog"},
    {"am_drizzle", "Drizzle"},
    {"am_shower", "Showers"},
    {"am_rain", "Rain"},
    {"am_heavyrain", "Heavy Rain"},
    {"am_thunder", "Thunder"},
    {"am_thunder_storm", "Thunderstorm"},
    {"am_tropical_storm", "Tropical Storm"},
    {"am_hurricane", "Hurricane"},
    {"sandstorm", "Sandstorm"},
};
constexpr int kWeatherCount = int(sizeof kWeathers / sizeof kWeathers[0]);

const char* const kWinds[] = {"The Weather's", "Still", "A Breeze", "Windy", "A Gale"};
const float kWindSpeed[] = {-1.f, 0.f, 3.f, 8.f, 12.f};
const char* const kBusy[] = {"Normal", "Quiet", "Empty"};
const float kBusyShare[] = {1.f, 0.3f, 0.f};

int g_weather = 0, g_wind = 0, g_traffic = 0, g_people = 0;
std::string g_savedWeather;     // settings.ini keeps the type's name, so the list can change between versions
Switch g_holdWeather, g_freezeTime;
float g_speed = 100;            // the game's speed, in percent
uint32_t g_before = 0;          // the game's own weather before Octane set one
uint32_t g_forced = 0;          // the weather that has to stay: one you picked, or the one Keep This Weather found; 0: none
bool g_fresh = false;           // Keep This Weather's was just set, and the game may tell another name for it
int g_lost = 0;                 // how often in a row it had to be set again
double g_look = 0;              // when to look at it next
int g_setWeather = -1, g_setWind = -1;  // what was last put into the game; -1: nothing yet
float g_setSpeed = 100;

int weatherOf(const std::string& id) {
    for (int i = 0; i < kWeatherCount; ++i)
        if (id == kWeathers[i].id) return i;
    return 0;
}

void force(uint32_t weather) {
    g_forced = weather;
    MISC::SET_WEATHER_TYPE(weather, TRUE, TRUE, FALSE, 0.f, 2, FALSE);
}

// Back to the game's cycle: the persistent type goes, and the weather from before is set the cycle's way, which also ends a
// persistent type the cycle doesn't have.
void release() {
    MISC::CLEAR_OVERRIDE_WEATHER();
    MISC::CLEAR_WEATHER_TYPE_PERSIST();
    if (g_before) MISC::SET_WEATHER_TYPE(g_before, TRUE, FALSE, FALSE, 0.f, 0, FALSE);
    g_before = g_forced = 0;
    note("weather: the game's own again");
}

void applyWeather(double now) {
    if (g_weather == g_setWeather) return;
    const bool first = g_setWeather < 0;
    g_setWeather = g_weather;
    g_savedWeather = kWeathers[g_weather].id;
    if (g_weather > 0) {
        if (!g_before) g_before = MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME();
        force(joaat(kWeathers[g_weather].id));
        g_fresh = false;
        g_lost = 0;
        g_look = now + 2;
        note(format("weather: %s", kWeathers[g_weather].id));
        return;
    }
    if (first) return;  // the game's own from the start: nothing to give back
    release();
}

void holdWeather(double now) {
    if (g_holdWeather.step() == Change::Off && g_weather == 0 && g_forced) release();
    if (g_holdWeather.on && !g_forced) {
        const uint32_t current = MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME();
        if (!current) return;  // the game has none yet
        g_before = current;
        force(current);
        g_fresh = true;
        g_lost = 0;
        g_look = now + 2;
        note(format("weather: keeping %08X", current));
    }
    if (!g_forced || now < g_look) return;
    g_look = now + 2;
    const uint32_t current = MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME();
    if (g_fresh && current) g_forced = current;
    g_fresh = false;
    if (current == g_forced) { g_lost = 0; return; }
    if (++g_lost > 5) g_look = now + 30;  // something holds on to its own weather, such as a mission: no tug of war
    if (g_lost < 8) note(format("weather: the game went to %08X, set %08X again", current, g_forced));
    force(g_forced);
}

void applyWind() {
    if (g_wind == g_setWind) return;
    const bool first = g_setWind < 0;
    g_setWind = g_wind;
    if (first && g_wind == 0) return;
    MISC::SET_WIND_SPEED(kWindSpeed[g_wind]);
}

std::string clockText() { return format("%02d:%02d", CLOCK::GET_CLOCK_HOURS(), CLOCK::GET_CLOCK_MINUTES()); }

void setHour(int hour, int minute) {
    CLOCK::SET_CLOCK_TIME((hour % 24 + 24) % 24, minute, 0, FALSE);
    if (g_freezeTime.on) CLOCK::PAUSE_CLOCK(TRUE, FALSE);
}

void at(int hour, int minute, const char* what) {
    setHour(hour, minute);
    say(format("%s: %02d:%02d", what, hour, minute));
}

}  // namespace

void start() {
    config::bind("world.weather", &g_savedWeather);
    config::bind("world.hold_weather", &g_holdWeather.on);
    config::bind("world.wind", &g_wind, 0, 4);
    config::bind("world.traffic", &g_traffic, 0, 2);
    config::bind("world.people", &g_people, 0, 2);
    config::bind("world.freeze_time", &g_freezeTime.on);
}

menu::Page* page() {
    static menu::Page s_page;
    s_page.title = "World";
    s_page.news = {"world"};  // all of it is new: seen once you have been on its first row
    s_page.fill = [](menu::Page& p) {
        p.heading("Time");
        menu::Row& time = p.text("Clock", clockText);
        time.quiet = false;
        time.fresh = "world";
        time.help = "Left and Right move the clock an hour.";
        time.turn = [](int by) { setHour(CLOCK::GET_CLOCK_HOURS() + by, CLOCK::GET_CLOCK_MINUTES()); };
        p.button("Morning", "The clock to 08:00.", [] { at(8, 0, "Morning"); });
        p.button("Noon", "The clock to 12:00.", [] { at(12, 0, "Noon"); });
        p.button("Sunset", "The clock to 19:30.", [] { at(19, 30, "Sunset"); });
        p.button("Midnight", "The clock to 00:00.", [] { at(0, 0, "Midnight"); });
        p.toggle("Freeze Time", &g_freezeTime.on, "The clock stops where it is. You can still move it from here.");
        p.number("Game Speed", &g_speed, 10.f, 100.f, 10.f, "%.0f%%", "Slow motion for everything. 100% is normal.");
        p.heading("Weather");
        std::vector<std::string> names;
        for (const Weather& w : kWeathers) names.push_back(w.name);
        p.choice("Weather", &g_weather, names, "Left and Right change it at once, and it stays. The Game's Own lets the weather change by itself again.");
        p.toggle("Keep This Weather", &g_holdWeather.on, "Whatever the weather is now, the game doesn't change it.");
        p.choice("Wind", &g_wind, {std::begin(kWinds), std::end(kWinds)}, "How hard the wind blows. The Weather's lets each weather bring its own.");
        p.heading("Streets");
        p.choice("Traffic", &g_traffic, {std::begin(kBusy), std::end(kBusy)}, "How many cars drive and park around you. Quiet is about a third.");
        p.choice("People", &g_people, {std::begin(kBusy), std::end(kBusy)}, "How many people walk around you. Quiet is about a third.");
    };
    return &s_page;
}

void tick(double now) {
    // Read from settings.ini, or reset to default; not while a weather picked in the menu is still to be set.
    if ((g_weather == g_setWeather || g_setWeather < 0) && g_savedWeather != kWeathers[g_weather].id) g_weather = weatherOf(g_savedWeather);
    applyWeather(now);
    holdWeather(now);
    applyWind();

    const Change freeze = g_freezeTime.step();
    static Timer again{0.5};
    if (freeze == Change::Off) CLOCK::PAUSE_CLOCK(FALSE, FALSE);
    else if (g_freezeTime.on && (freeze == Change::On || again.due(now))) CLOCK::PAUSE_CLOCK(TRUE, FALSE);  // missions start it again

    static Timer slow{1.0};
    if (g_speed != g_setSpeed || (g_speed < 100 && slow.due(now))) {
        MISC::SET_TIME_SCALE(g_speed / 100.f);
        g_setSpeed = g_speed;
    }

    // These last one frame each.
    if (g_traffic) {
        const float share = kBusyShare[g_traffic];
        VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(share);
        VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(share);
        VEHICLE::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(share);
    }
    if (g_people) {
        const float share = kBusyShare[g_people];
        PED::SET_PED_DENSITY_MULTIPLIER_THIS_FRAME(share);
        PED::SET_SCENARIO_PED_DENSITY_MULTIPLIER_THIS_FRAME(share);
    }
}

}  // namespace world
