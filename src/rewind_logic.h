// Octane - Rewind's tape: where you were over the last seconds, and the way between two of those moments. No game calls in here.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <deque>

namespace goback::logic {

struct Point { float x = 0, y = 0, z = 0; };
inline float apart(const Point& a, const Point& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

// A direction in space. The game tells it as three angles (radians, its order 2: around z, then x, then y), but halfway between two sets
// of angles isn't halfway between the directions: a car that rolls over would tumble the wrong way.
struct Turn { float w = 1, x = 0, y = 0, z = 0; };

inline Turn times(const Turn& a, const Turn& b) {
    return {a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z, a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w};
}
inline Turn fromAngles(const Point& a) {
    const Turn z{std::cos(a.z / 2), 0, 0, std::sin(a.z / 2)}, x{std::cos(a.x / 2), std::sin(a.x / 2), 0, 0},
        y{std::cos(a.y / 2), 0, std::sin(a.y / 2), 0};
    return times(times(z, x), y);
}
inline Point toAngles(const Turn& q) {
    const float up = std::clamp(2 * (q.y * q.z + q.w * q.x), -1.f, 1.f);  // the sine of the angle around x
    Point a;
    a.x = std::asin(up);
    if (std::fabs(up) > 0.99999f) {  // straight up or down: the other two are one and the same
        a.z = std::atan2(2 * (q.x * q.y + q.w * q.z), 1 - 2 * (q.y * q.y + q.z * q.z));
        return a;
    }
    a.y = std::atan2(-2 * (q.x * q.z - q.w * q.y), 1 - 2 * (q.x * q.x + q.y * q.y));
    a.z = std::atan2(-2 * (q.x * q.y - q.w * q.z), 1 - 2 * (q.x * q.x + q.z * q.z));
    return a;
}
inline Turn between(const Turn& a, Turn b, float part) {
    if (a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z < 0) b = {-b.w, -b.x, -b.y, -b.z};  // the short way around
    Turn q{a.w + (b.w - a.w) * part, a.x + (b.x - a.x) * part, a.y + (b.y - a.y) * part, a.z + (b.z - a.z) * part};
    const float length = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    if (length < 1e-6f) return a;
    return {q.w / length, q.x / length, q.y / length, q.z / length};
}

struct Moment {
    double time = 0;             // on the tape
    Point at;
    Turn turn;
    float engine = 1, body = 1;  // a vehicle's health
    bool burst = false;          // one of its tyres
};

class Tape {
public:
    static constexpr double kLength = 30, kStep = 1.0 / 30;  // seconds kept, and between two moments

    void clear() { moments_.clear(), end_ = pending_ = 0; }
    bool empty() const { return moments_.empty(); }
    double start() const { return moments_.empty() ? 0 : moments_.front().time; }
    double end() const { return moments_.empty() ? 0 : moments_.back().time; }
    double length() const { return end() - start(); }

    // `dt` later you are here. Standing still takes no tape, so a rewind never waits at a red light.
    void add(double dt, Moment m) {
        pending_ += dt;
        if (!moments_.empty() && (pending_ < kStep || apart(moments_.back().at, m.at) < 0.03f)) return;
        end_ += std::min(pending_, 0.25);  // longer than that for 3 cm is standing still
        pending_ = 0;
        m.time = end_;
        moments_.push_back(m);
        while (moments_.front().time < end_ - kLength) moments_.pop_front();
    }

    Moment at(double time) const {
        if (moments_.empty()) return {};
        const auto after = std::lower_bound(moments_.begin(), moments_.end(), time, [](const Moment& m, double t) { return m.time < t; });
        if (after == moments_.begin()) return moments_.front();
        if (after == moments_.end()) return moments_.back();
        const Moment& b = *after;
        Moment m = *(after - 1);     // the health is the one from before
        const float part = float((time - m.time) / (b.time - m.time));
        m.at = {m.at.x + (b.at.x - m.at.x) * part, m.at.y + (b.at.y - m.at.y) * part, m.at.z + (b.at.z - m.at.z) * part};
        m.turn = between(m.turn, b.turn, part);
        m.time = time;
        return m;
    }

    // How you were moving then, in metres a second.
    Point speed(double time) const {
        const double from = std::max(start(), time - 0.1), to = std::min(end(), std::max(time, from + 0.1));
        if (to - from < 0.01) return {};
        const Point a = at(from).at, b = at(to).at;
        const float t = float(to - from);
        return {(b.x - a.x) / t, (b.y - a.y) / t, (b.z - a.z) / t};
    }

    // What came after is gone: you go on from here.
    void cut(double time) {
        const Moment here = at(time);
        while (!moments_.empty() && moments_.back().time >= time) moments_.pop_back();
        moments_.push_back(here);
        end_ = here.time;
        pending_ = 0;
    }

private:
    std::deque<Moment> moments_;
    double end_ = 0, pending_ = 0;
};

}  // namespace goback::logic
