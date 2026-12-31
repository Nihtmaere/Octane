// Octane - a trainer for GTA VI story mode, on ViceHook. This file joins the parts and runs them once a frame.
#include "features.h"
#include "guard.h"
#include "pad.h"
#include "version.h"

namespace {

menu::Page g_home, g_settings;

void fillHome(menu::Page& p) {
    search::row(p);
    p.open("Player", player::page(), "Health, police, movement, money, and Jason and Lucia.");
    p.open("Weapons", weapons::page(), "Every weapon in the game, and ammo.");
    if (wardrobe::ready()) p.open("Wardrobe", wardrobe::page(), "Every piece of clothing in the game, hairstyles, and outfits you save.");
    p.open("Vehicle", vehicle::page(), "Repair and protect the one you're in, and the speedometer.");
    p.open("Spawn Vehicle", spawner::page(), "Over 300 vehicles, by name or by kind.");
    if (hook::canChangeParts()) p.open("Mod Shop", shop::page(), "Paint, body, wheels and upgrades for the vehicle you're in.");
    if (hook::canChangeParts()) p.open("My Garage", garage::page(), "Save the vehicle you're in with everything on it, and bring it back any time.");
    p.open("Street Races", race::page(), "Record a route by driving it, then race the clock.");
    p.open("Teleport", teleport::page(), "To your waypoint, saved places, and named places on the map.");
    p.open("World", world::page(), "The time, the weather, the wind, and how busy the streets are.");
    p.open("Settings", &g_settings, "Where the menu is and the key that opens it.");
}

void fillSettings(menu::Page& p) {
    menu::fillSettings(p);
    p.open("Shortcuts", shortcuts::page(), "Teleport, repair, heal and more on a key, or on R1 / RB + a button, with the menu closed.").fresh = "shortcuts";
    p.text("Octane", [] { return std::string(OCTANE_VERSION); });
    p.text("ViceHook", hook::name);
}

// On ViceHook's script thread, where natives may not be called: the keys are only remembered here.
void onKey(DWORD code, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL isUp) {
    const bool press = !isUp && !wasDown;
    const bool typed = menu::types(code);  // a letter for the search isn't a key to fly with
    hook::setKeyDown(int(code), !isUp && !typed);
    if (isUp) shortcuts::released(code);
    if (press && !typed && !menu::askingKey() && (noclip::key(code) || race::key(code) || shortcuts::key(code))) return;
    menu::key(code, !isUp, wasDown != FALSE);
}

void onPad(DWORD code, bool down) {
    if (!down) shortcuts::released(code);
    if (down && !menu::askingKey() && (noclip::key(code) || shortcuts::key(code))) return;
    menu::key(code, down, false);
}

void script() {
    note(format("Octane %s on ViceHook %s, game build %u", OCTANE_VERSION, hook::name().c_str(), getGameVersion()));
    g_home.title = "Home";
    g_home.fill = fillHome;
    g_settings.title = "Settings";
    g_settings.fill = fillSettings;
    g_settings.news = {"reset"};
    menu::start(&g_home);
    player::start();
    noclip::start();
    goback::start();
    cash::start();
    vehicle::start();
    plate::start();
    shop::start();
    shortcuts::start();
    spawner::start();
    speedo::start();
    race::start();
    ghost::start();
    rivals::start();
    story::start();
    training::start();
    unlocks::start();
    world::start();
    wardrobe::start();
    config::load();
    bool greeted = false;
    for (;;) {
        const double now = seconds();
        if (game::me().valid()) {
            if (!greeted) say("Octane is ready: " + menu::openKeys());
            greeted = true;
            pad::tick(now, onPad);
            wardrobe::tick();
            menu::frame(now);
            player::tick(now);
            attach::tick(now);
            noclip::tick(now);
            cash::tick(now);
            shop::tick(now);     // before Unbreakable, which protects the tank as well
            vehicle::tick(now);
            plate::tick(now);
            speedo::tick(now);
            perf::tick(now);
            shortcuts::tick();
            teleport::tick(now);
            race::tick(now);
            goback::tick(now);
            story::tick(now);
            unlocks::tick(now);
            world::tick(now);
            training::tick(now);
            guard::tick(now);
        }
        hud::wipe(now);
        config::tick(now);
        WAIT(0);
    }
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        scriptRegister(module, script);
        scriptRegister(module, later::script);
        keyboardHandlerRegister(onKey);
    } else if (reason == DLL_PROCESS_DETACH) {
        keyboardHandlerUnregister(onKey);
        guard::close();
        pad::close();
        scriptUnregister(module);
    }
    return TRUE;
}
