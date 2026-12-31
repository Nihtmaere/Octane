// Octane - a ghost: one drive of a race from GO to the finish, and its file. No game calls in here.
#pragma once
#include "race_logic.h"
#include "rewind_logic.h"

#include <cstdlib>

namespace ghost::logic {

using goback::logic::Point;
using goback::logic::Turn;

struct Moment { double time = 0; Point at; Turn turn; };  // `time`: seconds from GO

struct Ghost {
    static constexpr double kStep = 0.05;      // seconds between two moments
    static constexpr size_t kMost = 72000;     // an hour; a longer race gets no ghost

    uint64_t car = 0;
    std::string carName;
    std::vector<uint32_t> parts;               // what was on the vehicle
    std::vector<Moment> moments;
    bool full = false;                         // it went on for too long

    double time() const { return moments.empty() ? 0 : moments.back().time; }
    bool usable() const { return car && !full && moments.size() >= 2; }

    // `last`: the finish, which is kept however soon it comes.
    void add(const Moment& m, bool last = false) {
        if (last && !moments.empty() && m.time < moments.back().time + 0.002) return void(moments.back() = m);  // the file counts milliseconds
        if (!moments.empty() && m.time <= moments.back().time) return;
        if (!moments.empty() && !last && m.time < moments.back().time + kStep - 0.002) return;  // a frame that is a hair early counts
        if (moments.size() >= kMost) full = true;
        else moments.push_back(m);
    }

    // Where it was then. Before GO it stands at the start, and after its finish it stays there.
    Moment at(double t) const {
        if (moments.empty()) return {};
        const auto after = std::lower_bound(moments.begin(), moments.end(), t, [](const Moment& m, double when) { return m.time < when; });
        if (after == moments.begin()) return moments.front();
        if (after == moments.end()) return moments.back();
        const Moment &a = *(after - 1), &b = *after;
        const float part = float((t - a.time) / (b.time - a.time));
        Moment m;
        m.time = t;
        m.at = {a.at.x + (b.at.x - a.at.x) * part, a.at.y + (b.at.y - a.at.y) * part, a.at.z + (b.at.z - a.at.z) * part};
        m.turn = goback::logic::between(a.turn, b.turn, part);
        return m;
    }
};

// ---- the file: milliseconds, centimetres, and ten-thousandths of a radian -----------------------------------------------------------
inline std::string headLine(const Ghost& g) {
    char b[96];
    snprintf(b, sizeof b, "ghost|1|%lld|%016llX|", std::llround(g.time() * 1000), static_cast<unsigned long long>(g.car));
    std::string out = b + race::logic::cleanName(g.carName) + "|";
    for (size_t i = 0; i < g.parts.size(); ++i) {
        snprintf(b, sizeof b, i ? ",%08X" : "%08X", g.parts[i]);
        out += b;
    }
    return out + "\n";
}

inline std::string write(const Ghost& g) {
    std::string out = headLine(g);
    out.reserve(out.size() + g.moments.size() * 48);
    char b[160];
    for (const Moment& m : g.moments) {
        const Point a = goback::logic::toAngles(m.turn);
        snprintf(b, sizeof b, "%lld %ld %ld %ld %ld %ld %ld\n", std::llround(m.time * 1000), std::lround(m.at.x * 100), std::lround(m.at.y * 100),
                 std::lround(m.at.z * 100), std::lround(a.x * 10000), std::lround(a.y * 10000), std::lround(a.z * 10000));
        out += b;
    }
    return out;
}

// The first line alone: whose run it was, and *time.
inline bool readHead(const std::string& line, Ghost* out, double* time) {
    const std::vector<std::string> f = race::logic::cut(line, '|');
    if (f.size() < 6 || f[0] != "ghost" || f[1] != "1") return false;
    Ghost g;
    *time = double(std::strtoll(f[2].c_str(), nullptr, 10)) / 1000;
    g.car = std::strtoull(f[3].c_str(), nullptr, 16);
    g.carName = race::logic::cleanName(f[4]);
    for (const std::string& p : race::logic::cut(f[5], ','))
        if (const uint32_t id = uint32_t(std::strtoul(p.c_str(), nullptr, 16))) g.parts.push_back(id);
    if (!g.car || !(*time > 0)) return false;
    *out = g;
    return true;
}

// False: not a ghost, or not a whole one.
inline bool read(const std::string& text, Ghost* out) {
    size_t end = text.find('\n');
    Ghost g;
    double time = 0;
    if (end == std::string::npos || !readHead(text.substr(0, text[end ? end - 1 : 0] == '\r' ? end - 1 : end), &g, &time)) return false;
    const char* p = text.c_str() + end + 1;
    const char* const stop = text.c_str() + text.size();
    while (p < stop) {
        long long v[7];
        for (long long& x : v) {
            char* after = nullptr;
            x = std::strtoll(p, &after, 10);
            if (after == p) return false;
            p = after;
        }
        while (p < stop && (*p == '\r' || *p == '\n' || *p == ' ')) ++p;
        Moment m;
        m.time = double(v[0]) / 1000;
        for (int i = 1; i <= 3; ++i) if (v[i] > 10000000 || v[i] < -10000000) return false;  // 100 km away
        for (int i = 4; i <= 6; ++i) if (v[i] > 100000 || v[i] < -100000) return false;
        m.at = {float(v[1]) / 100, float(v[2]) / 100, float(v[3]) / 100};
        m.turn = goback::logic::fromAngles({float(v[4]) / 10000, float(v[5]) / 10000, float(v[6]) / 10000});
        if (m.time < 0 || (!g.moments.empty() && m.time <= g.moments.back().time) || g.moments.size() >= Ghost::kMost) return false;
        g.moments.push_back(m);
    }
    if (!g.usable() || std::fabs(g.time() - time) > 0.002) return false;  // cut short
    *out = g;
    return true;
}

// How solid it looks from `away` metres: gone where it would be in your way, and see-through further off.
constexpr int kLook = 150;
inline int look(float away) { return int(std::clamp((away - 3.f) / 7.f, 0.f, 1.f) * float(kLook)); }

}  // namespace ghost::logic

namespace ghost {
bool head(uint64_t id, int laps, logic::Ghost* out, double* time);  // whose fastest run it was, and its time; false: none kept
bool load(uint64_t id, int laps, logic::Ghost* out);                // all of it
}  // namespace ghost
