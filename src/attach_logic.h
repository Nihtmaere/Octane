// Octane - which parts of a gun go together, without the game: the tests run it for every part there is.
#pragma once
#include "attach_data.h"

#include <array>
#include <cstring>
#include <vector>

namespace attach::logic {

using Build = std::array<int, kMostSlots>;  // for every slot of the gun the number of its part, -1 for none

inline const Gun* find(uint32_t key) {
    for (const Gun& g : kGuns) if (g.key == key) return &g;
    return nullptr;
}
inline const Slot& slot(const Gun& g, int s) { return kSlots[g.first + s]; }
inline const Part& part(const Gun& g, int s, int i) { return kParts[slot(g, s).first + i]; }
inline bool quiet(const Part& p) { return std::strstr(p.name, "Suppressor") != nullptr; }

// The standard part: a slot that has one is never empty. -1 when it can be.
inline int standard(const Gun& g, int s) {
    for (int i = 0; i < slot(g, s).count; ++i) if (part(g, s, i).standard) return i;
    return -1;
}

// What can be chosen: nothing, where the gun can do without, and every part with a name.
inline std::vector<int> choices(const Gun& g, int s) {
    std::vector<int> out;
    if (standard(g, s) < 0) out.push_back(-1);
    for (int i = 0; i < slot(g, s).count; ++i) if (*part(g, s, i).name) out.push_back(i);
    return out;
}

// The slot a suppressor goes in; -1 when the gun takes none.
inline int quietSlot(const Gun& g) {
    for (int s = 0; s < g.count; ++s) for (int i = 0; i < slot(g, s).count; ++i) if (quiet(part(g, s, i))) return s;
    return -1;
}

inline unsigned given(const Gun& g, const Build& b) {
    unsigned bits = 0;
    for (int s = 0; s < g.count; ++s) if (b[size_t(s)] >= 0) bits |= part(g, s, b[size_t(s)]).gives;
    return bits;
}
inline unsigned lacks(const Gun& g, const Build& b, int s) { return b[size_t(s)] < 0 ? 0 : part(g, s, b[size_t(s)]).needs & ~given(g, b); }

// Makes the rest of the gun fit what was chosen in one slot: adds what it needs, takes off what no longer holds. False: it can't be done.
inline bool settle(const Gun& g, Build& b, int chosen) {
    std::array<bool, kMostSlots> firm = {};
    firm[size_t(chosen)] = true;
    for (int round = 0; round < 40; ++round) {
        int at = -1;
        for (int s = 0; s < g.count; ++s) if (lacks(g, b, s) && (at < 0 || (firm[size_t(s)] && !firm[size_t(at)]))) at = s;
        if (at < 0) return true;
        const unsigned missing = lacks(g, b, at);
        if (firm[size_t(at)]) {
            int where = -1, what = -1;
            for (int s = 0; s < g.count; ++s) {
                if (firm[size_t(s)]) continue;
                for (int i = 0; i < slot(g, s).count; ++i) {
                    const Part& p = part(g, s, i);
                    if (!*p.name || !(p.gives & missing) || (what >= 0 && !(p.standard && !part(g, where, what).standard))) continue;
                    where = s;
                    what = i;
                }
            }
            if (what < 0) return false;
            b[size_t(where)] = what;
            firm[size_t(where)] = true;
            continue;
        }
        // A part nobody asked for just now: the first that holds takes its place.
        int instead = standard(g, at);
        b[size_t(at)] = -1;
        const unsigned bits = given(g, b);
        if (instead >= 0 && (part(g, at, instead).needs & ~bits)) {
            for (int i = 0; i < slot(g, at).count; ++i)
                if (*part(g, at, i).name && !(part(g, at, i).needs & ~bits)) { instead = i; break; }
            if (part(g, at, instead).needs & ~bits) return false;
        }
        b[size_t(at)] = instead;
    }
    return false;
}

}  // namespace attach::logic
