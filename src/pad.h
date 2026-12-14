// Octane - PlayStation pads. ViceHook hands over Xbox pads; a DualSense or DualShock 4 is read here, straight from Windows (read
// only, USB or Bluetooth), because the emulator keeps it to itself.
#pragma once
#include "common.h"

namespace pad {
extern bool lookForPads;      // the tests bring their own pad: the one on this PC would mix in
// One report from the pad as an Xbox-style state (cross is A, circle is B). False: not a report with buttons in it.
bool decode(const uint8_t* report, size_t length, bool dualSense, VhPad* out);
// Looks for a pad, takes in what it sent since the last frame and tells `key` about every button that changed.
void tick(double now, void (*key)(DWORD code, bool down));
bool state(VhPad* out);         // any pad, PlayStation or not, as it is now
bool playStation();             // the pad in use is a PlayStation one: cross and circle, not A and B
#ifdef OCTANE_TEST
bool testState(VhPad* out);     // the tests' own pad
#endif
void close();                   // before the plugin is unloaded: no read may be left running
}  // namespace pad
