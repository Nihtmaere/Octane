// Octane - Story: locks that keep Jason's and Lucia's criminal profile, and their relationship, as they are. The game's missions
// and free roam move these values; a lock remembers the value from when you switched it on and puts it back once a second.
//
// Written for Octane. What the natives below mean was found by worldsmith by worldsmithh (github.com/worldsmithh/WorldSmithTrainerVI)
// and by oakboat's gta6master; no code of theirs is used.
#include "features.h"

#include <cmath>

namespace story {
namespace {

constexpr float kUnset = -99999.f;

struct Profile {
    const char* name;
    const char* key;
    Switch lock;
    float score = kUnset;       // the locked value, saved with the settings: it holds across game starts
    int condition = 0;
};
Profile g_profiles[] = {{"Jason", "jason", {}, kUnset, 0}, {"Lucia", "lucia", {}, kUnset, 0}};
Switch g_bondLock;
float g_bond = kUnset;

float readScore(const Profile& p) { return PLAYER::_0xDBC5FD94E329B1B7(int(joaat(p.key))); }
int readCondition(const Profile& p) { return PLAYER::_0x8E7E5529D775CC9F(int(joaat(p.key))); }
float readBond() { return PLAYER::_0x90E741FD01D39097(); }

}  // namespace

void start() {
    config::bind("story.lock_jason", &g_profiles[0].lock.on);
    config::bind("story.jason_score", &g_profiles[0].score, kUnset, 10000.f);
    config::bind("story.jason_condition", &g_profiles[0].condition, 0, 10);
    config::bind("story.lock_lucia", &g_profiles[1].lock.on);
    config::bind("story.lucia_score", &g_profiles[1].score, kUnset, 10000.f);
    config::bind("story.lucia_condition", &g_profiles[1].condition, 0, 10);
    config::bind("story.lock_relationship", &g_bondLock.on);
    config::bind("story.relationship", &g_bond, kUnset, 10000.f);
}

menu::Page* page() {
    static menu::Page s_page;
    s_page.title = "Jason & Lucia";
    s_page.active = [] { return g_profiles[0].lock.on || g_profiles[1].lock.on || g_bondLock.on; };
    s_page.fill = [](menu::Page& p) {
        for (Profile& who : g_profiles) {
            p.toggle(format("Lock %s's Profile", who.name), &who.lock.on,
                     "Keeps this criminal profile as it is now, whatever you do.");
            p.text(format("%s's score now", who.name), [&who] { return format("%.0f", double(readScore(who))); });
        }
        p.toggle("Lock Relationship", &g_bondLock.on, "Keeps Jason and Lucia's relationship as it is now.");
        p.text("Relationship now", [] { return format("%.0f", double(readBond())); });
    };
    return &s_page;
}

void tick(double now) {
    static Timer timer{1.0};
    if (!timer.due(now)) return;
    for (Profile& who : g_profiles) {
        const Change change = who.lock.step();
        if (change == Change::Off) who.score = kUnset;  // locking again later takes the value from then
        if (!who.lock.on) continue;
        if (who.score == kUnset) {
            who.score = readScore(who);
            who.condition = readCondition(who);
            say(format("%s's profile locked at %.0f", who.name, double(who.score)));
            continue;
        }
        const int key = int(joaat(who.key));
        if (readCondition(who) != who.condition) PLAYER::_0xB99BA0E3611EFFBB(key, who.condition);
        if (std::fabs(readScore(who) - who.score) > 0.01f) PLAYER::_0x4FA3A918D3A62600(Hash(key), who.score);
    }
    if (g_bondLock.step() == Change::Off) g_bond = kUnset;
    if (!g_bondLock.on) return;
    if (g_bond == kUnset) {
        g_bond = readBond();
        say(format("Relationship locked at %.0f", double(g_bond)));
    } else if (std::fabs(readBond() - g_bond) >= 1.f) {
        PLAYER::_0xE511D254B392363D(int(std::lround(g_bond)), 0);
    }
}

}  // namespace story
