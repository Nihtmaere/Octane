// Octane - the rivals of Street Races, the part that is only arithmetic: the road they follow, how fast they want to be on it, and which
// side they pass on. No game calls in here.
#pragma once
#include "ghost_logic.h"

#include <functional>

namespace rivals::logic {

using goback::logic::apart;
using goback::logic::Point;
using goback::logic::Turn;

struct Spot { float s = 0, speed = 0; Point at; Turn turn; };  // `s`: metres from the start line; `speed`: metres a second

struct Heading { float x = 0, y = 1; };
inline Heading ahead(const Turn& t) {
    const float z = goback::logic::toAngles(t).z;
    return {-std::sin(z), std::cos(z)};
}

// The way your fastest run took, without the times it stood still or went back.
class Line {
public:
    bool make(const ghost::logic::Ghost& run, const race::logic::Race& race, int laps) {
        spots_.clear();
        gates_.clear();
        if (!run.usable()) return false;
        for (size_t i = 0; i < run.moments.size(); ++i) {
            const ghost::logic::Moment& m = run.moments[i];
            if (spots_.empty()) {
                spots_.push_back({0, 0, m.at, m.turn});
                continue;
            }
            const ghost::logic::Moment& before = run.moments[i - 1];
            const Heading h = ahead(m.turn);
            const float moved = apart(m.at, before.at), forward = (m.at.x - before.at.x) * h.x + (m.at.y - before.at.y) * h.y;
            if (moved > 3 + 120 * float(m.time - before.time)) {  // put back at a checkpoint: what came after it is driven again
                size_t back = spots_.size();
                while (back > 0 && apart(spots_[back - 1].at, m.at) > 8) --back;
                if (back > 0) spots_.resize(back);
                continue;
            }
            if (moved > 0.02f && forward < -0.3f * moved) {  // backwards: what lies in front of it now is driven again
                while (spots_.size() > 1 && apart(spots_.back().at, m.at) < 30 && along(spots_.back().at, m.at, h) > 0) spots_.pop_back();
                continue;
            }
            const bool last = i + 1 == run.moments.size();
            if (apart(m.at, spots_.back().at) < (last ? 0.05f : 1.f) || along(m.at, spots_.back().at, h) <= 0) continue;
            spots_.push_back({0, moved / float(m.time - before.time), m.at, m.turn});
        }
        for (size_t i = 1; i < spots_.size(); ++i) spots_[i].s = spots_[i - 1].s + apart(spots_[i - 1].at, spots_[i].at);
        for (size_t i = 1; i < spots_.size(); ++i) {
            float part = 0;
            while (int(gates_.size()) < race.total(laps) &&
                   race::logic::crosses(race.target(int(gates_.size())), vector(spots_[i - 1].at), vector(spots_[i].at), &part) &&
                   (gates_.empty() || spots_[i - 1].s + (spots_[i].s - spots_[i - 1].s) * part >= gates_.back()))
                gates_.push_back(spots_[i - 1].s + (spots_[i].s - spots_[i - 1].s) * part);
        }
        return usable_ = int(gates_.size()) == race.total(laps) && !gates_.empty();
    }
    bool usable() const { return usable_; }
    void clear() { *this = Line(); }
    float length() const { return gates_.empty() ? 0 : gates_.back(); }
    float gate(int i) const { return i < 0 || gates_.empty() ? 0 : gates_[std::min(size_t(i), gates_.size() - 1)]; }

    // There, `side` metres to the right of it. After the end it goes straight on.
    Spot at(float s, float side = 0) const {
        if (spots_.empty()) return {};
        Spot r;
        const size_t i = after(s);
        if (i == 0) r = spots_.front();
        else if (i == spots_.size()) {
            r = spots_.back();
            const Heading h = ahead(r.turn);
            r.at.x += h.x * (s - r.s);
            r.at.y += h.y * (s - r.s);
        } else {
            const Spot &a = spots_[i - 1], &b = spots_[i];
            const float part = b.s > a.s ? (s - a.s) / (b.s - a.s) : 0;
            r.at = {a.at.x + (b.at.x - a.at.x) * part, a.at.y + (b.at.y - a.at.y) * part, a.at.z + (b.at.z - a.at.z) * part};
            r.turn = goback::logic::between(a.turn, b.turn, part);
            r.speed = a.speed + (b.speed - a.speed) * part;
        }
        const Heading h = ahead(r.turn);
        r.s = s;
        r.at.x += h.y * side;
        r.at.y -= h.x * side;
        return r;
    }

    // Where on it p is, looked for between two places only: a road can cross itself. *side: how far to its right.
    float find(const Point& p, float from, float to, float* side = nullptr) const {
        if (spots_.empty()) return 0;
        float best = 1e9f, s = std::clamp(from, 0.f, spots_.back().s);
        for (size_t i = std::max<size_t>(1, after(from)); i < spots_.size() && spots_[i - 1].s <= to; ++i) {
            const Point &a = spots_[i - 1].at, &b = spots_[i].at;
            const float dx = b.x - a.x, dy = b.y - a.y, flat = dx * dx + dy * dy;
            const float part = flat > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / flat, 0.f, 1.f) : 0;
            const Point on{a.x + dx * part, a.y + dy * part, a.z + (b.z - a.z) * part};
            if (const float d = apart(p, on); d < best) best = d, s = spots_[i - 1].s + (spots_[i].s - spots_[i - 1].s) * part;
        }
        s = std::max(0.f, std::clamp(s, from, std::max(from, to)));
        if (side) {
            const Spot on = at(s);
            const Heading h = ahead(on.turn);
            *side = (p.x - on.at.x) * h.y - (p.y - on.at.y) * h.x;
        }
        return s;
    }

    // The speed to go for at s, driving `now`: that of your run a little further on, and slow enough for the corner after it.
    float speed(float s, float now, float skill) const {
        constexpr float kBrakes = 7.f, kLeast = 8.f;  // metres a second, each second; nobody stops on the road
        const float look = reach(now);
        float want = std::max(kLeast, at(s + look).speed * skill);
        for (size_t i = after(s + 2); i < spots_.size() && spots_[i].s < s + 160; ++i) {
            const float corner = std::max(kLeast, spots_[i].speed * skill);
            want = std::min(want, std::sqrt(corner * corner + 2 * kBrakes * (spots_[i].s - s)));
        }
        return want;
    }
    static float reach(float now) { return std::clamp(now * 0.7f, 6.f, 30.f); }  // how far ahead a driver steers for

private:
    static float along(const Point& to, const Point& from, const Heading& h) { return (to.x - from.x) * h.x + (to.y - from.y) * h.y; }
    static Vector3 vector(const Point& p) {
        Vector3 v{};
        v.x = p.x, v.y = p.y, v.z = p.z;
        return v;
    }
    size_t after(float s) const {
        return size_t(std::lower_bound(spots_.begin(), spots_.end(), s, [](const Spot& a, float at) { return a.s < at; }) - spots_.begin());
    }
    std::vector<Spot> spots_;
    std::vector<float> gates_;  // where each checkpoint is on it, lap after lap
    bool usable_ = false;
};

struct Car { float s = 0, side = 0, speed = 0; };

// The side to drive on: `home`, unless someone slower is in the way there.
inline float pass(const Car& me, float home, const std::vector<Car>& others) {
    constexpr float kWidth = 2.4f, kMost = 3.2f;
    const Car* slow = nullptr;
    for (const Car& o : others) {
        const float gap = o.s - me.s;
        if (gap <= 1 || gap > 8 + me.speed * 0.6f || o.speed > me.speed + 1 || std::fabs(o.side - me.side) > kWidth) continue;
        if (!slow || o.s < slow->s) slow = &o;
    }
    if (!slow) return home;
    const float by = me.side >= slow->side ? kWidth : -kWidth, there = slow->side + by;
    return std::clamp(std::fabs(there) <= kMost ? there : slow->side - by, -kMost, kMost);  // no room on this side: the other one
}

// No faster than whoever is right in front, once close: they don't push each other off the road.
inline float behind(const Car& me, float want, const std::vector<Car>& others) {
    for (const Car& o : others) {
        const float gap = o.s - me.s;
        if (gap > 1 && gap < 6 + me.speed * 0.5f && std::fabs(o.side - me.side) < 1.9f) want = std::min(want, std::max(5.f, o.speed + (gap - 6) * 0.8f));
    }
    return want;
}

// A vehicle on the road that isn't racing. `speed` is along the road, below 0 when it comes towards you; `across` to the right of it.
struct Other { float s = 0, side = 0, speed = 0, across = 0; };
constexpr float kSpace = 4;    // metres between the middles of two cars, one behind the other, that nearly touch
constexpr float kWide = 3.6f;  // how far beside your line they go for it
inline float sight(float speed) { return std::clamp(20 + speed * 2.4f, 30.f, 120.f); }  // how far ahead they look

// Seconds until you are level with it; far more than anyone looks ahead when you won't be.
inline float meets(const Car& me, const Other& o) {
    const float gap = o.s - me.s, closing = std::max(me.speed, 8.f) - o.speed;
    if (gap < -kSpace || (gap > kSpace && closing < 0.5f)) return 1000;
    return gap <= kSpace ? 0 : (gap - kSpace) / closing;
}

struct Way { float side = 0, want = 0; bool dodge = false; };

// Round the traffic: the side to drive on, near `home`, and how fast. `racers` are only kept clear of, as pass() and behind() are about them.
inline Way around(const Car& me, float home, float want, const std::vector<Other>& traffic, const std::vector<Car>& racers,
                  const std::function<bool(float)>& road = {}) {
    constexpr float kAhead = 2.8f, kClear = 2.6f, kAside = 3, kBrakes = 7;  // seconds; metres; metres a second sideways; each second
    struct Near { float in, side, clear, gap, speed; };
    std::vector<Near> list;
    for (const Other& o : traffic)
        if (const float in = meets(me, o); in < kAhead) list.push_back({in, o.side + o.across * in, kClear + std::min(2.f, std::fabs(o.across) * 0.25f), o.s - me.s, o.speed});
    const auto hits = [](const Near& n, float side) { return std::fabs(side - n.side) < n.clear; };
    Way way{home, want, false};
    if (std::none_of(list.begin(), list.end(), [&](const Near& n) { return hits(n, home) || hits(n, me.side); })) return way;
    float least = 1e9f;
    for (int i = -9; i <= 9; ++i) {
        const float side = float(i) * kWide / 9;
        float cost = std::fabs(side - home) * 0.4f + std::fabs(side - me.side) * 0.6f;
        for (const Near& n : list) if (hits(n, side)) cost += 40 / (0.4f + n.in) + 4 * (n.clear - std::fabs(side - n.side));
        for (const Car& r : racers) if (std::fabs(r.s - me.s) < 6 && std::fabs(side - r.side) < 2.2f) cost += 12;
        if (road && !road(side)) cost += 8;
        if (cost < least) least = cost, way.side = side;
    }
    way.dodge = true;
    for (const Near& n : list) {  // no way past it, or no time to get there: slow down to what it does
        const float aside = n.clear - std::fabs(me.side - n.side);
        if (n.gap > 0 && (hits(n, way.side) || (aside > 0 && n.in < aside / kAside + 0.3f)))
            way.want = std::min(way.want, std::max(2.f, std::sqrt(std::pow(std::max(0.f, n.speed), 2.f) + 2 * kBrakes * std::max(0.f, n.gap - kSpace - 2))));
    }
    return way;
}

// A driver slows down to stop at the point he is told, however fast he should go. So it lies in the same direction, but further away
// than he needs to stop.
inline Point beyond(const Point& from, const Point& to, float speed) {
    const float d = apart(from, to), away = std::max(d, 40 + speed * speed / 6);
    if (d < 0.1f) return to;
    return {from.x + (to.x - from.x) * away / d, from.y + (to.y - from.y) * away / d, from.z + (to.z - from.z) * away / d};
}

// The speed a vehicle is held at on its way to `want`: `pace` is what it was a frame ago, `now` what it really does.
inline float pace(float pace, float now, float want, float dt) {
    constexpr float kFaster = 6, kSlower = 9, kHit = 6;  // metres a second, each second; kHit: that far off, something was in the way
    if (std::fabs(now - pace) > kHit) pace = now;
    if (want < pace) return std::max(want, pace - kSlower * dt);
    return std::max(std::min(want, pace + kFaster * dt), std::min(now, want));  // one that is quicker by itself isn't held back
}

// The side of the road each one starts on: left and right in turn.
inline float lane(int i) { return i % 2 ? 1.6f : -1.6f; }

inline float skill(int level, int i) {
    constexpr float kLevels[] = {0.80f, 0.92f, 1.03f};
    return kLevels[std::clamp(level, 0, 2)] * (1 - 0.02f * float(i));  // the one furthest ahead at the start is the slowest
}

inline std::string placeText(int n) {
    const int ten = n % 100;
    const char* end = ten >= 11 && ten <= 13 ? "TH" : n % 10 == 1 ? "ST" : n % 10 == 2 ? "ND" : n % 10 == 3 ? "RD" : "TH";
    return format("%d%s", n, end);
}

}  // namespace rivals::logic
