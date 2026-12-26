// Octane - keeps the pad from the game while the menu is open or you fly. The game reads every pad, whatever the emulator makes
// of it, through Microsoft's GameInput; Octane stands behind that one call and blanks what the game shouldn't see.
#pragma once
#include "common.h"

namespace guard {
// What GameInput hands out for a gamepad (v0 of the public interface, the console's).
struct PadState {
    uint32_t buttons;
    float leftTrigger, rightTrigger, leftX, leftY, rightX, rightY;
};
enum : uint32_t { kMenuButton = 0x1, kB = 0x8, kDpadLeft = 0x100, kRightShoulder = 0x800 };  // GameInput's own bits

enum What : uint32_t { kButtons = 1, kTriggers = 2, kMove = 4, kLook = 8 };  // all but Options / Menu; R2 and L2; the sticks
void hold(uint32_t what);       // for this frame: ask again every frame
void tick(double now);          // once a frame, last: puts what was asked for into force
void close();                   // before the plugin is unloaded

// One reading on its way to the game. A button that was down stays hidden until it is let go, so the press that closes the menu
// does nothing in the game either.
void filter(PadState* pad, uint32_t what);
// A pad button's bit in GameInput, 0 for one it has none for (the triggers).
uint32_t bitOf(DWORD code);
// Buttons that, pressed while RB / R1 is held, are a shortcut of Octane's and not for the game. D-pad Left, which opens the menu, always is.
void shortcuts(uint32_t bits);
}  // namespace guard
