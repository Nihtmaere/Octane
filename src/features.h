// Octane - the features. Each one has start() (binds its settings), a page, and tick(), which runs every frame.
#pragma once
#include "menu.h"

namespace player {
void start();
menu::Page* page();
void tick(double now);
}  // namespace player

namespace noclip {
void start();                   // also frees a player left floating by a plugin reload
void row(menu::Page& page);
bool key(DWORD code);           // true: it was Noclip's key
void tick(double now);
}  // namespace noclip

namespace vehicle {
void start();
menu::Page* page();
void tick(double now);
}  // namespace vehicle

namespace teleport {
menu::Page* page();
void tick(double now);
}  // namespace teleport

namespace story {
void start();
menu::Page* page();
void tick(double now);
}  // namespace story
