// Octane - Shortcuts: a fixed list of things worth having without the menu, each on a key and on R1 / RB + a pad button of your
// choice, as Noclip has. Keys come on ViceHook's script thread, where natives may not be called: a press is only remembered there,
// and what it does runs in tick().
#include "features.h"

#include "guard.h"

#include <atomic>

namespace shortcuts {
namespace {

struct Shortcut {
    const char* label;
    const char* help;
    const char* keyName;          // its settings
    const char* comboName;
    void (*run)();                // null: Rewind, which lasts while it is held
    int key = 0, combo = 0;
};

void god() {
    bool* on = player::godMode();
    *on = !*on;
    say(*on ? "God Mode on" : "God Mode off");
}

Shortcut g_list[] = {
    {"To Waypoint", "Takes you, and the vehicle you're in, to the waypoint on your map.", "shortcuts.waypoint.key", "shortcuts.waypoint.combo", teleport::goToWaypoint},
    {"Teleport Back", "Takes you to where you were before the last teleport.", "shortcuts.back.key", "shortcuts.back.combo", teleport::goBack},
    {"Repair Vehicle", "Fixes and washes the vehicle you're in.", "shortcuts.repair.key", "shortcuts.repair.combo", vehicle::repairIt},
    {"Flip Upright", "Puts the vehicle you're in back on its wheels.", "shortcuts.flip.key", "shortcuts.flip.combo", vehicle::flipIt},
    {"Heal", "Full health.", "shortcuts.heal.key", "shortcuts.heal.combo", player::healMe},
    {"Clear Wanted Level", "Ends the chase, and the police forget you.", "shortcuts.wanted.key", "shortcuts.wanted.combo", player::clearWantedLevel},
    {"Refill Ammo", "Fills the gun in your hands and your spare bullets for it.", "shortcuts.ammo.key", "shortcuts.ammo.combo", weapons::refillAmmo},
    {"God Mode", "Switches God Mode on and off.", "shortcuts.god.key", "shortcuts.god.combo", god},
    {"Restart Race", "Street Races: back to the start line of the race you're in, or of the last one.", "shortcuts.restart.key", "shortcuts.restart.combo", race::restart},
    {"Last Checkpoint", "Street Races: back to the last checkpoint you passed, as fast as you were there. The clock goes on.", "shortcuts.checkpoint.key", "shortcuts.checkpoint.combo", race::backToLast},
    {"Rewind", "Hold it to go back the way you came, up to 30 seconds. Not in missions or races.", "shortcuts.rewind.key", "shortcuts.rewind.combo", nullptr},
};
constexpr int kCount = int(sizeof g_list / sizeof g_list[0]);

Shortcut& g_rewind = g_list[kCount - 1];

std::atomic<int> g_pressed{-1};   // from the key handler: which one to run
std::atomic<int> g_holding{0};    // the key or button that is held for Rewind

void set(Shortcut& s) {
    const bool pad = menu::input() != menu::Input::Keyboard;
    if (pad)
        return menu::askCombo(s.label, [&s](int code) {
            if (code == -1) return s.combo = 0, say(std::string(s.label) + " has no combo now");
            if (!code || code == s.combo) return;
            const std::string why = refused(code, true);
            if (!why.empty()) return say(why);
            s.combo = code;
        });
    menu::askKey(s.label, [&s](int code) {
        if (code == VK_DELETE) return s.key = 0, say(std::string(s.label) + " has no key now");
        if (!code || code == s.key) return;
        const std::string why = refused(code, false);
        if (!why.empty()) return say(why);
        s.key = code;
    });
}

std::string shown(const Shortcut& s) {
    std::string text;
    if (s.combo) text = menu::padName(VK_GAMEPAD_RIGHT_SHOULDER) + " + " + menu::padName(s.combo);
    if (s.key) text += (text.empty() ? "" : ", ") + menu::keyName(s.key);
    return text.empty() ? std::string("None") : text;
}

void row(menu::Page& p, Shortcut& s) {
    const std::string how = menu::input() == menu::Input::Keyboard ?
        " Press Enter, then the key. Delete removes it." :
        " Press " + menu::padName(VK_GAMEPAD_A) + ", then hold " +
            menu::padName(VK_GAMEPAD_RIGHT_SHOULDER) + " and press a button. The game doesn't get that button.";
    p.button(s.label, std::string(s.help) + " With the menu closed." + how, [&s] { set(s); }).value = [&s] { return shown(s); };
}

}  // namespace

// Why a key or a pad button can't be a shortcut: another has it, or the menu needs it. Empty: it can.
std::string refused(int code, bool pad) {
    if (pad) {
        if (code == VK_GAMEPAD_DPAD_LEFT) return "That one opens the menu";
        if (code == VK_GAMEPAD_MENU || !guard::bitOf(DWORD(code))) return "That button can't be part of a combo";
        if (code == noclip::combo()) return "Noclip has that combo";
    } else {
        if (code == menu::menuKey()) return "That key opens the menu";
        if (code == noclip::keyCode()) return "That's Noclip's key";
        if (code == race::keyCode()) return "That's the race key";
    }
    for (const Shortcut& s : g_list)
        if ((pad ? s.combo : s.key) == code) return std::string(s.label) + (pad ? " has that combo" : " has that key");
    return {};
}

void start() {
    for (Shortcut& s : g_list) {
        config::bind(s.keyName, &s.key, 0, 254);
        config::bind(s.comboName, &s.combo, 0, 255);
    }
}

menu::Page* page() {
    static menu::Page s_page;
    s_page.title = "Shortcuts";
    s_page.fill = [](menu::Page& p) {
        noclip::shortcutRows(p);
        for (Shortcut& s : g_list) row(p, s);
    };
    return &s_page;
}

bool key(DWORD code) {
    if (menu::isOpen()) return false;
    const bool pad = menu::isPad(code);
    if (pad && !menu::shoulder()) return false;
    for (int i = 0; i < kCount; ++i)
        if ((pad ? g_list[i].combo : g_list[i].key) == int(code)) {
            if (g_list[i].run) g_pressed = i;
            else g_holding = int(code);
            return true;
        }
    return false;
}

void released(DWORD code) {
    int held = int(code);
    g_holding.compare_exchange_strong(held, 0);
}

void rewindRow(menu::Page& p) {
    row(p, g_rewind);
    p.rows.back().fresh = "rewind";
}
std::string shownFor(void (*run)()) {
    for (const Shortcut& s : g_list)
        if (s.run == run && (s.key || s.combo)) return shown(s);
    return {};
}
bool rewindSet() { return g_rewind.key || g_rewind.combo; }
bool rewindHeld() { return g_holding != 0; }

void tick() {
    uint32_t bits = guard::bitOf(DWORD(noclip::combo()));
    for (const Shortcut& s : g_list) bits |= guard::bitOf(DWORD(s.combo));
    guard::shortcuts(bits);
    const int i = g_pressed.exchange(-1);
    if (i >= 0 && i < kCount) {
        note(format("shortcut: %s", g_list[i].label));
        g_list[i].run();
    }
}

}  // namespace shortcuts
