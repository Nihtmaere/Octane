// Octane - what every file uses: the ViceHook SDK, the config store and small helpers.
#pragma once
#include "natives.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

uint32_t joaat(const char* text);                  // the game's hash of a name
std::string format(const char* pattern, ...);
void say(const std::string& text);                 // a message on screen, also written to ViceHook.log
void note(const std::string& text);                // ViceHook.log only
double seconds();                                  // a steady clock
bool sure(const std::string& ask);                 // asks for a second press: true when it comes within three seconds
bool keep(const std::wstring& path, const std::string& text);  // a whole file, through one beside it: a crash while writing loses nothing

// An option that has something to undo: step() tells when it was switched on or off since the last call.
enum class Change { None, On, Off };
struct Switch {
    bool on = false;
    Change step() {
        if (on == was_) return Change::None;
        was_ = on;
        return on ? Change::On : Change::Off;
    }

private:
    bool was_ = false;
};

// True once per `every` seconds.
struct Timer {
    double every;
    double next = 0;
    bool due(double now) {
        if (now < next) return false;
        next = now + every;
        return true;
    }
};

// Functions newer than the oldest ViceHook Octane runs on. Each one says whether it was there.
namespace hook {
std::wstring homeIn(std::wstring folder);  // Octane's own files, from where ViceHook is: there, if that is Octane's folder, or in Octane beside it
// Those of the two folders that has them. VISE keeps its ViceHook.dll in the folder above its plugins, so there it is Octane.asi's.
std::wstring homeOf(const std::wstring& hook, const std::wstring& plugin);
std::string pictureIn(const std::wstring& home, const std::wstring& hook, const std::string& file);  // ViceHook looks beside itself
std::string name();             // ViceHook's version, and whether it is the one VISE brings
int picture(const std::string& file);      // createTexture for a picture of Octane's own, such as "icons\\star.png"
std::wstring home();            // the same for this game, with the closing backslash
std::wstring folder();          // where ViceHook.dll is, with the closing backslash (plugins run from a temporary copy)
bool blockKey(int key);         // keeps one key from the game this frame (ViceHook 0.7.0)
bool keyDown(int key);          // is a key held? Also true for keys that are being kept from the game
void setKeyDown(int key, bool down);  // the key handler tells
bool canGiveWeapons();          // ViceHook 0.6.0
bool giveWeapon(const Ped& ped, uint32_t key);  // waits a few frames: only in a later:: job
bool canChangeParts();          // ViceHook 0.9.0
std::vector<uint32_t> parts(const Vehicle& v);      // every part it has now; empty when that can't be told
bool addPart(const Vehicle& v, uint32_t part);      // takes the place of what was there; never one that crashes()
bool crashes(uint32_t part);    // the game crashes when this part is put on a vehicle that is already there
bool removePart(const Vehicle& v, uint32_t part);
int vehicles(std::vector<Vehicle>* out);  // every one the game has now; -1 when that can't be told (before ViceHook 0.14.0)
bool canAddCash();              // newer than ViceHook 0.4.0
bool addCash();                 // the game's own cheat; false: it did not run. Only in a later:: job
bool pad(VhPad* out);           // the pads as they are now (ViceHook 0.6.0); false without one
}  // namespace hook

// Work that has to wait for the game, such as making a vehicle: done in a script of its own, so the menu keeps running.
namespace later {
void run(std::function<void()> job);  // one at a time: a second one is refused with a message
bool busy();
void script();
}  // namespace later

// Octane\settings.ini: variables are bound to a name once, filled by load(), and written back whenever one changed.
namespace config {
void bind(const char* name, bool* value);
void bind(const char* name, int* value, int low, int high);
void bind(const char* name, float* value, float low, float high);
void bind(const char* name, std::string* value);  // one line of text
int reset(const std::vector<std::string>& keep);  // every setting back to what it was bound with, but those named; how many changed
void load();
void tick(double now);
}  // namespace config

// Drawing on the screen: 0..1 across the window and down it.
namespace hud {
float shape();                  // the window's width for its height: what is round stays round
void write(const std::string& text, float x, float middle, float size, uint32_t color, int align = 1);  // `middle`: of the letters
void used();                    // something is on the screen this frame; write() tells it too
float width(const std::string& text, float size);  // how wide drawText draws it, as a share of the window's width
void wipe(double now);          // at the end of every frame
}  // namespace hud

namespace game {
constexpr uint32_t kLeads[2] = {0x072B3FF4, 0xD058819F};  // Jason and Lucia, as the game numbers its characters
int lead();                     // who you play: 0 Jason, 1 Lucia, -1 neither
Ped me();
Vehicle myVehicle();            // none when on foot
Vehicle driving();              // the one you drive: none as a passenger
Entity mover();                 // the vehicle you're in, else you
Vector3 vec(float x, float y, float z);
Vector3 position(const Entity& e);
bool ground(const Vector3& under, float* z);  // the first ground below that point, if it is loaded
}  // namespace game
