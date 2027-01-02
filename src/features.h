// Octane - the features. Each one has start() (binds its settings), a page, and tick(), which runs every frame.
#pragma once
#include "menu.h"

namespace player {
void start();
menu::Page* page();
void ammoRows(menu::Page& page);  // Infinite Ammo and No Reload, shown with the weapons
void healMe();
void clearWantedLevel();
bool* godMode();
void tick(double now);
}  // namespace player

namespace weapons {
menu::Page* page();
bool fillSpare(const Ped& me);  // the spare bullets for the gun in your hands; false: no gun there
uint32_t held(const Ped& me);   // the weapon in your hands, 0 for none
void refillAmmo();
}  // namespace weapons

namespace attach {
void rows(menu::Page& page);    // Suppressor and Attachments, shown with the weapons
void tick(double now);
}  // namespace attach

namespace noclip {
void start();                   // also frees a player left floating by a plugin reload
void rows(menu::Page& page);
bool flying();
bool key(DWORD code);           // true: it was Noclip's key, or its combo on the pad
int keyCode();
int combo();                    // its pad button, held with R1 / RB; 0: none
void shortcutRows(menu::Page& page);  // Noclip Key and Noclip Combo
void tick(double now);
}  // namespace noclip

namespace goback {
void start();                   // also frees a player left floating by a plugin reload
void rows(menu::Page& page);
void tick(double now);
}  // namespace goback

namespace vehicle {
void start();
menu::Page* page();
void repairIt();
void flipIt();
void tick(double now);
}  // namespace vehicle

namespace speedo {
void start();
menu::Page* page();
bool metric();                  // the speedometer is in km/h
void tick(double now);
}  // namespace speedo

namespace perf {
menu::Page* page();             // Performance Test: 0-60, 0-100 and the quarter mile
bool busy();
void tick(double now);
}  // namespace perf

namespace shop {
void start();
void tick(double now);
menu::Page* page();
int removeTracker(const Vehicle& v);  // how many came off
// Makes these the vehicle's parts, no more and no less. How many still differ; -1: its parts can't be told. Only in a later:: job.
int wear(const Vehicle& v, const std::vector<uint32_t>& parts);
}  // namespace shop

namespace cash {
void start();
menu::Page* page();
void tick(double now);
}  // namespace cash

namespace spawner {
void start();
menu::Page* page();
uint64_t modelKey(const char* name);
std::string nameOf(uint64_t key);  // of a model; empty when the list doesn't have it
// Spawns a model with the options of the spawner's page. `dress` gets the vehicle, and what it returns is added to the message. Only
// in a later:: job.
void bring(uint64_t model, const std::string& name, const std::function<std::string(const Vehicle&)>& dress);
Vehicle create(uint64_t model, const Vector3& at, float heading);  // nothing but the vehicle; none if it can't be. Only in a later:: job
Ped person(uint64_t model, const Vector3& at, float heading);      // the same for someone on foot
std::string kindOf(uint64_t model, float* room);  // the list it is in, and the metres one needs; empty: none
void erase(const Entity& e);
}  // namespace spawner

namespace plate {
void start();
menu::Page* page();
std::string own(const Vehicle& v);  // the text it was given here; empty: none
void give(const Vehicle& v, const std::string& text);  // put on as soon as the vehicle is drawn, and kept there
void tick(double now);
}  // namespace plate

namespace garage {
menu::Page* page();  // the vehicles you saved
}  // namespace garage

namespace wardrobe {
bool ready();        // this game build's clothes are known
bool wearVest();     // body armor, if you have none on. False: it isn't on, and you were told why. Only in a later:: job
void start();        // before config::load
menu::Page* page();
void tick();
}  // namespace wardrobe

namespace teleport {
menu::Page* page();
bool busy();
void goToWaypoint();
void goBack();
bool toSpot(const Vector3& at, float heading, bool remember);  // exactly there, facing that way. `remember`: Back undoes it
bool toGround(const Vector3& at);  // onto the ground at x, y, as to a waypoint
void tick(double now);
}  // namespace teleport

namespace training {
menu::Page* page();  // Jason's and Lucia's strength, cardio and focus levels
void start();
void tick(double now);  // the search for them, a step a frame while the page or the lock wants it, and Lock Skills
}  // namespace training

namespace places {
menu::Page* page();   // the named places of the map
menu::Page* saved();  // the spots you saved
}  // namespace places

namespace race {
void start();
menu::Page* page();
bool busy();                    // racing, or recording a route
bool key(DWORD code);           // true: it was the race key
int keyCode();
void restart();                 // the race that runs, or the last one
void backToLast();              // checkpoint
void tick(double now);
}  // namespace race

namespace ghost {
void start();
void row(menu::Page& page);     // its switch
std::string about(uint64_t id, int laps);  // the time of a race's ghost
void ready(uint64_t id, int laps, const Vector3& at, float heading, const Vehicle& mine);  // you are being put on this start line
void record(const Vehicle& mine, const Vector3& at, double time, bool last);  // you are here, so many seconds after GO
void finished(uint64_t id, int laps, const std::string& carName);  // what was recorded becomes the ghost if it is faster
void tick(double now, double time, const Vector3& me);  // every frame of a race. `time`: from GO, below 0 until then
bool visible(Vector3* at);
bool is(const Vehicle& v);      // its vehicle: nobody has to make way for it
void drop();                    // the race is over
void forget(uint64_t id);       // its ghosts, for every number of laps
}  // namespace ghost

namespace race::logic { struct Race; }
namespace rivals {
void start();
void row(menu::Page& page);     // the page with their settings
std::string about(uint64_t id, int laps);  // what a race's page says about them
void ready(const race::logic::Race& race, int laps, const Vehicle& mine);  // you are being put on its start line
bool coming(double now);        // the start waits while they are being made. Every frame before the countdown
void tick(double now, double clock, double time, int passed, const Vehicle& mine);  // every frame. `clock`: the game's, `time`: from GO
void finished();                // you are at the finish: your place is settled
bool racing();                  // there are some
int field();                    // how many race, you too
int place();
std::string placeText();        // "2ND"
void each(const std::function<void(const std::string& name, const Vector3& at)>& show);
void drop();
}  // namespace rivals

namespace unlocks {
void start();
menu::Page* page();
void tick(double now);
}  // namespace unlocks

namespace world {
void start();
menu::Page* page();
void tick(double now);
}  // namespace world

namespace shortcuts {
void start();
menu::Page* page();             // in Settings
std::string refused(int code, bool pad);  // why it can't be a shortcut; empty: it can
bool key(DWORD code);           // true: a shortcut's key or combo, run at the next tick
void released(DWORD code);
void rewindRow(menu::Page& page);  // Rewind's button, which works while it is held
std::string shownFor(void (*run)());  // the key or combo of the shortcut that runs it; empty: none
bool rewindSet();
bool rewindHeld();
void tick();
}  // namespace shortcuts

namespace search {
void row(menu::Page& home);     // the Search row on Home, and the page it opens
}  // namespace search

namespace story {
void start();
menu::Page* page();
void tick(double now);
}  // namespace story
