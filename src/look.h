// Octane - what a person wears, as the game keeps it: a list of pieces, each an item in a category ("tshirts", "hats"). Only on the
// person in the world: the wardrobe in the safe house and the save stay as they are.
#pragma once
#include "common.h"

namespace look {
// The game's name for a piece: the item, the pack its model is in (0: the usual one), and the body it is for.
struct Key {
    uint32_t item = 0, pack = 0;
    uint8_t body = 0, spare = 0, detail = 0, end = 0;
};
static_assert(sizeof(Key) == 12);
struct Worn { uint32_t item, category, pack; };

bool ready();                                     // this game build's places are known
std::vector<Worn> on(const Ped& ped);             // empty when that can't be told
bool male(const Ped& ped);
bool key(uint32_t item, uint32_t pack, bool male, Key* out);  // false: there is none for this body
bool loaded(const Key& key);
void load(const Key& key);                        // asks for it; ask again every second until loaded()
bool putOn(const Ped& ped, const Key& key);       // it has to be loaded. The game does it in its own time: look at on()
void takeOff(const Ped& ped, uint32_t item);
void clear(const Ped& ped, const std::vector<uint32_t>& categories);  // everything in them
}  // namespace look
