// Octane - Street Races, the part that is only arithmetic: checkpoints from a drive, crossing them, splits and best
// times, and races.txt. No game and no menu in here.
#pragma once

#include "common.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace race {
namespace logic {

inline float dist2d(const Vector3& a, const Vector3& b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); }
inline float dist(const Vector3& a, const Vector3& b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z)); }

constexpr float kStep = 3.f;          // m between two looks at the route while recording
constexpr float kSpacing = 160.f;     // m: a checkpoint at least this often
constexpr float kCorner = 45.f;       // m: ... or after a turn, but never closer than this
constexpr float kTurnCos = 0.766f;    // a turn: 40 degrees or more since the last checkpoint
constexpr float kMinLength = 200.f;   // m: the shortest race
constexpr float kLoopRange = 35.f;    // m: a drive that ends this close to its start, going the same way, is a circuit
constexpr float kLoopLength = 400.f;  // m: the shortest circuit
constexpr float kMinLast = 25.f;      // m: a checkpoint closer than this to the finish is dropped
constexpr float kHalfWidth = 16.f;    // m to each side of a checkpoint that still counts
constexpr float kHeight = 10.f;       // m above or below it (a bridge over the road doesn't count)
constexpr size_t kMaxGates = 300;

// A checkpoint: a line across the road at p, crossed going (dx, dy).
struct Gate {
    Vector3 p;
    float dx = 0, dy = 1;
};

// Did the move a -> b cross the line the right way? *at: where between the two (0..1), for times finer than a frame.
inline bool crosses(const Gate& g, Vector3 a, Vector3 b, float* at) {
    const float s0 = (a.x - g.p.x) * g.dx + (a.y - g.p.y) * g.dy;
    const float s1 = (b.x - g.p.x) * g.dx + (b.y - g.p.y) * g.dy;
    if (!(s0 < 0.f && s1 >= 0.f)) return false;
    const float f = s0 / (s0 - s1);
    const float x = a.x + (b.x - a.x) * f - g.p.x, y = a.y + (b.y - a.y) * f - g.p.y, z = a.z + (b.z - a.z) * f - g.p.z;
    if (std::fabs(x * g.dy - y * g.dx) > kHalfWidth || std::fabs(z) > kHeight) return false;
    if (at) *at = f;
    return true;
}

// How far beyond the line p is, seen the way it is crossed.
inline float past(const Gate& g, const Vector3& p) { return (p.x - g.p.x) * g.dx + (p.y - g.p.y) * g.dy; }
// Did the move a -> b go by it, close enough to have been meant for it?
inline bool wentBy(const Gate& g, const Vector3& a, const Vector3& b) { return past(g, a) < 0 && past(g, b) >= 0 && dist2d(b, g.p) < 60 && !crosses(g, a, b, nullptr); }

// A best time: one per number of laps and vehicle. splits: seconds from GO at every checkpoint, the last one is the time.
struct Record {
    int laps = 1;
    uint64_t car = 0;
    std::string carName;
    double time = 0;
    std::vector<double> splits;
};

struct Race {
    std::string name;
    uint64_t id = 0;          // its own for good, whatever its name: the ghosts' files go by it
    std::vector<Gate> gates;  // the start line first. Point to point: the last one is the finish; a circuit: the start is
    bool loop = false;
    float heading = 0.f;      // which way the vehicle faces at the start (the game's own unit)
    int laps = 1;
    std::vector<Record> records;

    int lapCount() const { return loop ? std::max(1, laps) : 1; }
    int perLap() const { return loop ? int(gates.size()) : int(gates.size()) - 1; }
    int total(int lapsRun) const { return perLap() * (loop ? std::max(1, lapsRun) : 1); }
    const Gate& target(int i) const { return gates[size_t(i + 1) % gates.size()]; }
    float length() const {  // straight lines between the checkpoints
        float d = 0;
        for (size_t i = 1; i < gates.size(); ++i) d += dist(gates[i - 1].p, gates[i].p);
        if (loop && gates.size() > 1) d += dist(gates.back().p, gates.front().p);
        return d;
    }
    const Record* best(int lapsRun) const {
        const Record* r = nullptr;
        for (const Record& x : records)
            if (x.laps == lapsRun && (!r || x.time < r->time)) r = &x;
        return r;
    }
    // Keeps r if it's this vehicle's best over that many laps. True: kept.
    bool put(const Record& r) {
        for (Record& x : records)
            if (x.laps == r.laps && x.car == r.car) {
                if (r.time >= x.time) return false;
                x = r;
                return true;
            }
        records.push_back(r);
        return true;
    }
};

// Turns a drive into checkpoints: one every kSpacing metres, and one after each corner.
class Recorder {
public:
    void start(Vector3 p, float heading) {
        *this = Recorder();
        last_ = p;
        heading_ = heading;
        Gate g;
        g.p = p;
        gates_.push_back(g);
    }
    void add(Vector3 p) {
        const float d = dist(p, last_);
        if (gates_.empty() || d < kStep) return;
        const float dx = p.x - last_.x, dy = p.y - last_.y, flat = std::sqrt(dx * dx + dy * dy);
        last_ = p;
        length_ += d;
        since_ += d;
        if (flat < 0.5f * d) return;  // falling: no direction to take from it
        ux_ = dx / flat;
        uy_ = dy / flat;
        if (!moved_) {
            moved_ = true;
            gates_[0].dx = rx_ = ux_;
            gates_[0].dy = ry_ = uy_;
        }
        if (since_ >= kSpacing || (since_ >= kCorner && ux_ * rx_ + uy_ * ry_ <= kTurnCos)) {
            Gate g;
            g.p = p;
            g.dx = rx_ = ux_;
            g.dy = ry_ = uy_;
            gates_.push_back(g);
            since_ = 0;
        }
    }
    float length() const { return length_; }
    size_t gates() const { return gates_.size(); }
    bool full() const { return gates_.size() >= kMaxGates; }
    // The race this drive makes, ending at p. False: too short.
    bool finish(Vector3 p, Race* out) const {
        if (!moved_ || length_ + dist(p, last_) < kMinLength) return false;
        Race r;
        r.heading = heading_;
        r.gates = gates_;
        const Gate& s = gates_.front();
        if (length_ >= kLoopLength && dist2d(p, s.p) <= kLoopRange && std::fabs(p.z - s.p.z) <= kHeight &&
            ux_ * s.dx + uy_ * s.dy > 0.3f) {
            while (r.gates.size() > 1 && dist2d(r.gates.back().p, s.p) < kMinLast + kLoopRange) r.gates.pop_back();
            if (r.gates.size() >= 3) {
                r.loop = true;
                r.laps = 3;
                *out = r;
                return true;
            }
            r.gates = gates_;
        }
        while (r.gates.size() > 1 && dist2d(r.gates.back().p, p) < kMinLast) r.gates.pop_back();
        Gate f;
        f.p = p;
        f.dx = ux_;
        f.dy = uy_;
        r.gates.push_back(f);
        *out = r;
        return true;
    }

private:
    std::vector<Gate> gates_;
    Vector3 last_;
    float heading_ = 0, length_ = 0, since_ = 0, ux_ = 0, uy_ = 1, rx_ = 0, ry_ = 1;
    bool moved_ = false;
};

// One attempt. step() with every frame's move and its two times (seconds on one clock).
struct Run {
    const Race* race = nullptr;
    int laps = 1;
    double go = 0;               // the clock at GO
    std::vector<double> splits;  // seconds from GO

    int next() const { return int(splits.size()); }
    bool done() const { return !race || next() >= race->total(laps); }
    int step(Vector3 a, Vector3 b, double t0, double t1) {
        int n = 0;
        float f = 0;
        while (!done() && crosses(race->target(next()), a, b, &f)) {
            const double t = t0 + (t1 - t0) * double(f) - go;
            if (!splits.empty() && t < splits.back()) break;  // two lines in one frame, in the wrong order
            splits.push_back(std::max(0.0, t));
            ++n;
        }
        return n;
    }
};

// 83.456 -> "1:23.45" (cut, not rounded: a time never shows better or worse than its neighbour's order).
inline std::string timeText(double s) {
    const long long cs = (long long)std::floor(std::max(0.0, s) * 100.0 + 1e-6);
    char b[48];
    if (cs >= 360000) snprintf(b, sizeof(b), "%lld:%02lld:%02lld.%02lld", cs / 360000, cs / 6000 % 60, cs / 100 % 60, cs % 100);
    else snprintf(b, sizeof(b), "%lld:%02lld.%02lld", cs / 6000, cs / 100 % 60, cs % 100);
    return b;
}
inline std::string gapText(double s) {
    char b[32];
    snprintf(b, sizeof(b), "%+.2f", s);
    return b;
}

inline std::string cleanName(std::string s) {
    for (char& c : s)
        if (c == '|' || c == '\r' || c == '\n') c = ' ';
    const size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

// ---- races.txt ----
inline std::string write(const std::vector<Race>& races) {
    std::string out =
        "# Octane races. race|name|circuit 0/1|heading|laps|id, then its lines:\n"
        "#   gate|x|y|z|direction x|direction y   (the start line first)\n"
        "#   best|laps|vehicle key|vehicle|seconds at each checkpoint, the last is the time\n"
        "# Written by the menu. To share a race, copy its race and gate lines.\n";
    char b[256];
    for (const Race& r : races) {
        snprintf(b, sizeof(b), "|%d|%.5f|%d|%016llX\n", r.loop ? 1 : 0, r.heading, r.laps, (unsigned long long)r.id);
        out += "race|" + cleanName(r.name) + b;
        for (const Gate& g : r.gates) {
            snprintf(b, sizeof(b), "gate|%.3f|%.3f|%.3f|%.5f|%.5f\n", g.p.x, g.p.y, g.p.z, g.dx, g.dy);
            out += b;
        }
        for (const Record& x : r.records) {
            snprintf(b, sizeof(b), "best|%d|%016llX|", x.laps, (unsigned long long)x.car);
            out += b + cleanName(x.carName) + "|";
            for (size_t i = 0; i < x.splits.size(); ++i) {
                snprintf(b, sizeof(b), "%s%.3f", i ? "," : "", x.splits[i]);
                out += b;
            }
            out += "\n";
        }
    }
    return out;
}

inline std::vector<std::string> cut(const std::string& s, char sep) {
    std::vector<std::string> v;
    size_t a = 0;
    for (;;) {
        const size_t e = s.find(sep, a);
        v.push_back(s.substr(a, e == std::string::npos ? e : e - a));
        if (e == std::string::npos) return v;
        a = e + 1;
    }
}

// What can't be raced is left out: *dropped counts those races and times (logged).
inline std::vector<Race> read(const std::vector<std::string>& lines, int* dropped) {
    std::vector<Race> all, good;
    int bad = 0;
    auto num = [](const std::string& s) { return strtof(s.c_str(), nullptr); };
    for (std::string l : lines) {
        while (!l.empty() && (l.back() == '\r' || l.back() == '\n')) l.pop_back();
        const std::vector<std::string> f = cut(l, '|');
        if (f[0] == "race" && f.size() >= 5) {
            Race r;
            r.name = cleanName(f[1]);
            if (r.name.empty()) r.name = "Race";
            r.loop = atoi(f[2].c_str()) != 0;
            r.heading = num(f[3]);
            if (!std::isfinite(r.heading)) r.heading = 0.f;
            r.laps = std::max(1, std::min(20, atoi(f[4].c_str())));
            if (f.size() > 5) r.id = strtoull(f[5].c_str(), nullptr, 16);
            all.push_back(r);
        } else if (f[0] == "gate" && f.size() >= 6 && !all.empty()) {
            Gate g;
            g.p.x = num(f[1]), g.p.y = num(f[2]), g.p.z = num(f[3]);
            const float dx = num(f[4]), dy = num(f[5]), n = std::sqrt(dx * dx + dy * dy);
            if (!std::isfinite(g.p.x + g.p.y + g.p.z) || !std::isfinite(n) || n < 0.1f || all.back().gates.size() > kMaxGates + 1) {
                all.back().laps = 0;  // a line missing: not the route that was driven
                continue;
            }
            g.dx = dx / n, g.dy = dy / n;
            all.back().gates.push_back(g);
        } else if (f[0] == "best" && f.size() >= 5 && !all.empty()) {
            Record r;
            r.laps = atoi(f[1].c_str());
            r.car = strtoull(f[2].c_str(), nullptr, 16);
            r.carName = cleanName(f[3]);
            for (const std::string& t : cut(f[4], ',')) r.splits.push_back(strtod(t.c_str(), nullptr));
            r.time = r.splits.back();
            all.back().records.push_back(r);
        }
    }
    for (Race& r : all) {
        if (r.laps < 1 || r.gates.size() < (r.loop ? 3u : 2u)) {
            ++bad;
            continue;
        }
        std::vector<Record> times;
        times.swap(r.records);
        for (const Record& x : times) {
            bool ok = x.laps >= 1 && x.laps <= 20 && (r.loop || x.laps == 1) && int(x.splits.size()) == r.total(x.laps) && x.time > 0;
            for (size_t i = 0; ok && i < x.splits.size(); ++i)
                ok = std::isfinite(x.splits[i]) && (i == 0 || x.splits[i] >= x.splits[i - 1]);
            if (!ok || !r.put(x)) ++bad;
        }
        good.push_back(r);
    }
    if (dropped) *dropped = bad;
    return good;
}
}  // namespace logic
}  // namespace race
