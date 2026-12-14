// Octane - the features. Each one has start() (binds its settings), a page, and tick(), which runs every frame.
#pragma once
#include "menu.h"

namespace player {
void start();
menu::Page* page();
void ammoRow(menu::Page& page);  // Infinite Ammo, shown with the weapons
void tick(double now);
}  // namespace player

namespace weapons {
menu::Page* page();
}  // namespace weapons

namespace noclip {
void start();                   // also frees a player left floating by a plugin reload
void rows(menu::Page& page);
bool flying();
bool key(DWORD code);           // true: it was Noclip's key
void tick(double now);
}  // namespace noclip

namespace vehicle {
void start();
menu::Page* page();
void tick(double now);
}  // namespace vehicle

namespace speedo {
void start();
menu::Page* page();
void tick(double now);
}  // namespace speedo

namespace shop {
menu::Page* page();
int removeTracker(const Vehicle& v);  // how many came off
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
}  // namespace spawner

namespace teleport {
menu::Page* page();
void tick(double now);
}  // namespace teleport

namespace story {
void start();
menu::Page* page();
void tick(double now);
}  // namespace story
