// Dragon: everything that needs no game. Size, flight, ground, walls, camera, which clip plays, flame, gust, voice.
// Metres, seconds, radians.
// Yaw 0 looks along +Y and grows to the left, pitch is nose up, roll is right side down: R = Rz(yaw) Rx(pitch) Ry(roll).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace dragon {
namespace core {

constexpr float kPi = 3.14159265f, kG = 9.81f;
struct V3 { float x = 0, y = 0, z = 0; };
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float len(V3 a) { return std::sqrt(dot(a, a)); }
inline float flat(V3 a) { return std::sqrt(a.x * a.x + a.y * a.y); }
inline V3 unit(V3 a) { const float l = len(a); return l > 1e-5f ? a * (1.f / l) : V3{}; }
inline bool finite(V3 a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }
inline float clampf(float v, float lo, float hi) { return !(v == v) ? lo : v < lo ? lo : v > hi ? hi : v; }
inline float mix(float a, float b, float t) { return a + (b - a) * t; }
inline V3 mix(V3 a, V3 b, float t) { return a + (b - a) * t; }
inline float ease(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }
inline float near(float now, float want, float half, float dt) { return half <= 0 ? want : want + (now - want) * std::exp2(-dt / half); }
inline float step(float now, float want, float most) { return now + clampf(want - now, -most, most); }
inline float wrap(float a) { a = std::fmod(a + kPi, 2 * kPi); return a < 0 ? a + kPi : a - kPi; }
inline V3 ahead(float yaw) { return {-std::sin(yaw), std::cos(yaw), 0}; }
inline V3 aside(float yaw) { return {std::cos(yaw), std::sin(yaw), 0}; }
inline V3 toward(float yaw, float pitch) { return {-std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch)}; }
inline float yawOf(V3 d) { return std::atan2(-d.x, d.y); }
inline float pitchOf(V3 d) { return std::atan2(d.z, std::max(1e-5f, flat(d))); }

struct Quat { float x = 0, y = 0, z = 0, w = 1; };
inline Quat operator*(Quat a, Quat b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline Quat about(V3 axis, float a) { const float s = std::sin(a * 0.5f); return {axis.x * s, axis.y * s, axis.z * s, std::cos(a * 0.5f)}; }
inline Quat turned(float yaw, float pitch, float roll) { return about({0, 0, 1}, yaw) * about({1, 0, 0}, pitch) * about({0, 1, 0}, roll); }
inline V3 rotate(Quat q, V3 v) {
    const V3 u{q.x, q.y, q.z}, t = cross(u, v) * 2.f;
    return v + t * q.w + cross(u, t);
}

// ---- what the world answers ------------------------------------------------------------------------------------------
struct Hit { V3 at, normal; float d = 0; };
struct World {
    virtual bool ray(V3 a, V3 b, Hit* h) = 0;       // houses, ground, big things
    virtual bool leaf(V3 a, V3 b, Hit* h) { return ray(a, b, h); }   // the same, and leaves count too: for the camera
    virtual bool floor(V3 from, float* z) = 0;      // the ground or a roof below that point
    virtual bool water(V3 at, float* z) = 0;        // the surface there
    virtual ~World() {}
};

// ---- size ------------------------------------------------------------------------------------------------------------
constexpr float kLeast = 6.f, kMost = 25.f, kMean = 15.f;
struct Size {
    float L = 15, k = 1;            // nose to tail; how speeds grow with it
    float body = 2, high = 3, reach = 6, wing = 9;  // radius of the trunk, its middle over the ground, nose from the middle, half the span
    float stall = 10.5f, cruise = 18, top = 42;
    static Size of(float metres, float speed) {
        Size s;
        s.L = clampf(metres, kLeast, kMost);
        s.k = std::sqrt(s.L / kMean);
        s.body = 0.13f * s.L, s.high = 0.20f * s.L, s.reach = 0.40f * s.L, s.wing = 0.58f * s.L;
        s.stall = 10.5f * s.k, s.cruise = 1.75f * s.stall * std::sqrt(clampf(speed, 0.4f, 2.5f)), s.top = 4.1f * s.stall * clampf(speed, 0.4f, 2.5f);
        return s;
    }
};

struct Tune {
    float speed = 1, turn = 1, weight = 1, far = 1;
    bool keeps = true;     // flaps by itself to keep height
    bool dodges = true;    // turns away from houses by itself
    bool settles = true;   // lands by itself when low and slow
    bool climbsOnPush = false;
};
struct In {
    float sx = 0, sy = 0, cx = 0, cy = 0, go = 0, hold = 0;  // left stick (up +), right stick (up +), RT, LT
    bool jump = false;     // A, pressed now
    bool fire = false;
    float camYaw = 0;
};

enum class Mode : uint8_t { Ground, Crouch, Leap, Air, Hover, Land };
inline const char* nameOf(Mode m) {
    static const char* const n[] = {"ground", "crouch", "leap", "air", "hover", "land"};
    return n[int(m)];
}

// ---- the body that flies and walks -----------------------------------------------------------------------------------
struct Flight {
    Size s;
    Tune t;
    Mode mode = Mode::Ground;
    V3 p, v;
    float yaw = 0, pitch = 0, roll = 0;
    float bank = 0, bankV = 0;        // the turn as flown
    float load = 1, tuck = 0, brake = 0, flap = 0, alpha = 0;
    float beat = 0, stride = 0;       // turns of the wing beat, of the steps
    float turning = 0;                // rad/s
    float since = 0, boost = 0, want = 0;
    float height = 0, floorZ = 0;     // over what lies below
    float jolt = 0;                   // set for one tick when something was hit, m/s
    bool landed = false, tookOff = false, stalled = false, rescued = false, noRoom = false, noPlace = false;
    float lean = 0, tilt = 0;         // the ground's slope as the feet stand
    bool afloat = false;

    void begin(V3 at, float facing, float metres, const Tune& tune) {
        *this = Flight{};
        t = tune, s = Size::of(metres, tune.speed);
        p = at, yaw = facing, floorZ = at.z;
        for (float& f : foot_) f = at.z;
        good_ = at, goodYaw_ = facing;
    }
    void resize(float metres) { s = Size::of(metres, t.speed); }
    V3 middle() const { return p + rotate(turned(yaw, pitch, roll), {0, 0, s.high}); }
    float speed() const { return len(v); }
    bool carried() const { return help_ > 0; }
    bool flying() const { return mode == Mode::Air || mode == Mode::Hover || mode == Mode::Leap || mode == Mode::Land; }

    void tick(const In& in, World& w, float dt) {
        dt = clampf(dt, 0.f, 0.1f);
        jolt = 0, landed = tookOff = rescued = noRoom = noPlace = false;
        if (dt <= 0) return;
        ++frame_;
        since += dt;
        if (!finite(p) || !finite(v)) p = good_, v = {}, mode = Mode::Hover, rescued = true;
        if (help_ > 0) return pulled(w, dt);
        look(in, w, dt);
        if (in.jump) pressed(w);
        const V3 from = p, inside = middle();
        const int n = std::max(1, int(std::ceil(dt / 0.0085f)));
        const float h = dt / float(n);
        V3 go;
        for (int i = 0; i < n; ++i) {
            switch (mode) {
                case Mode::Ground: case Mode::Crouch: walk(in, h); break;
                case Mode::Leap: leap(in, h); break;
                case Mode::Air: air(in, h); break;
                case Mode::Hover: hover(in, h); break;
                case Mode::Land: land(in, h); break;
            }
            go = go + v * h;
        }
        const float hinge = mode == Mode::Ground || mode == Mode::Crouch ? 0.f : mode == Mode::Land ? clampf(height / (0.4f * s.L), 0.f, 1.f) : 1.f;
        if (hinge > 0) p = p + (inside - middle()) * hinge;
        if (mode == Mode::Ground || mode == Mode::Crouch) stand(go, w, dt);
        else fly(go, w, dt);
        boost = std::max(0.f, boost - dt);
        const V3 still = middle();
        shape(dt);
        if (flying()) p = p + (still - middle()) * hinge;
        roomy(w, dt);
        Hit h1;
        if (w.ray(inside, middle(), &h1)) {
            p = from;
            if (w.ray(inside, middle(), &h1)) p = p + (inside - middle());
            v = v * std::exp2(-dt / 0.1f);
        }
        watch(from, go, in, w, dt);
    }

  private:
    uint32_t frame_ = 0;
    float foot_[4] = {}, wallAt_ = 1e9f, dodge_ = 0, dodgeUp_ = 0, holdZ_ = 0, push_ = 0, stuck_ = 0, help_ = 0, goodYaw_ = 0, sideL_ = 1e9f, sideR_ = 1e9f, floorAhead_ = 0, restT_ = 0, free_ = 0, slideT_ = 0, dodgeT_ = 0, hurry_ = 0, faced_ = 0;
    bool holds_ = false, ltFree_ = false, known_ = false;
    V3 good_;

    void to(Mode m) {
        if (mode == m) return;
        mode = m, since = 0;
        if (m == Mode::Hover) ltFree_ = false, holds_ = false, push_ = 0;
        if (m == Mode::Air) holds_ = false;
    }
    float under(World& w, V3 at, bool* wet = nullptr) const {
        float z = 0, sea = 0;
        const bool g = w.floor(at, &z), a = w.water(at, &sea) && (!g || sea > z) && sea < at.z + 2.f * s.L;
        if (wet) *wet = false;
        if (a && (!g || sea - 0.17f * s.L > z)) { if (wet) *wet = true; return sea - 0.17f * s.L; }
        return g ? z : at.z - 400.f;
    }
    void look(const In& in, World& w, float dt) {
        const V3 c = middle();
        bool wet = false;
        const float z = under(w, {p.x, p.y, flying() ? std::max(c.z, p.z + 0.6f * s.high) : p.z + 0.3f * s.L}, &wet);
        afloat = wet && !flying();
        floorZ = z, height = p.z - z, known_ = true;
        if (!flying()) return;
        const float V = len(v);
        const V3 on = p + V3{v.x, v.y, 0} * 0.9f;
        floorAhead_ = V > 3.f ? under(w, {on.x, on.y, std::max(c.z, p.z + 0.6f * s.L)}) : z;
        wallAt_ = 1e9f;
        const V3 dir = V > 1.f ? v * (1.f / V) : ahead(yaw);
        Hit h;
        const float far = s.body + s.reach + V * 2.9f;
        if (mode == Mode::Air && w.ray(c, c + dir * far, &h) && h.normal.z < 0.6f) {
            wallAt_ = h.d - s.body;
            if (t.dodges && frame_ % 3 == 0) {
                float best = h.d * 1.25f, way = 0, up = 0;
                const auto ask = [&](float turn, float climb) {
                    Hit o;
                    const V3 d = toward(yawOf(dir) + turn, clampf(pitchOf(dir) + climb, -0.3f, 1.25f));
                    const float got = (w.ray(c, c + d * far, &o) ? o.d : far) * (climb > 0 ? 0.92f : 1.f) * ((turn > 0) == (dodge_ < 0) && dodge_ != 0 ? 1.25f : 1.f) *
                                      (turn != 0 && in.sx * turn < -0.02f ? 1.35f : 1.f);
                    if (got > best) best = got, way = turn == 0 ? 0.f : turn > 0 ? -1.f : 1.f, up = climb > 0 ? 1.f : 0.f;
                };
                ask(0.6f, 0), ask(-0.6f, 0), ask(0, 0.75f), ask(1.2f, 0.2f), ask(-1.2f, 0.2f);
                if (way != 0 || up > 0 || dodgeT_ <= 0) dodge_ = way, dodgeUp_ = up;
            }
            dodgeT_ = 0.7f;
            hurry_ = clampf((dodgeUp_ > 0 ? 2.5f : 1.6f) - wallAt_ / (std::max(V, 8.f) * 1.7f), 0.f, 1.f);
        } else {
            dodgeT_ -= dt;
            if (dodgeT_ <= 0) dodge_ = dodgeUp_ = hurry_ = 0;
        }
        const V3 right = aside(yaw);
        const float span = 0.85f * s.wing;
        float& side = frame_ & 1 ? sideR_ : sideL_;
        side = w.ray(c, c + right * (frame_ & 1 ? span : -span), &h) ? h.d : 1e9f;
    }
    void roomy(World& w, float dt) {   // two looks a frame, once round in four: a wall beside the trunk pushes it off
        const V3 c = middle();
        const float R = s.body;
        for (int i = 0; i < 2; ++i) {
            const float a = yaw + float((frame_ * 2 + uint32_t(i)) % 8) * 0.25f * kPi;
            Hit h;
            if (!w.ray(c, c + ahead(a) * R, &h) || h.normal.z > 0.6f || h.normal.z < -0.6f) continue;
            p = p + unit(V3{h.normal.x, h.normal.y, 0}) * std::min(R - h.d, 9.f * dt);
            const float into = -dot(v, h.normal);
            if (into > 0) v = v + h.normal * into;
        }
    }
    void pressed(World& w) {
        if (mode == Mode::Ground) {
            Hit h;
            const V3 c = middle();
            if (w.ray(c, c + V3{0, 0, 1.1f * s.L}, &h)) { noRoom = true; return; }
            to(Mode::Crouch);
        } else if (mode == Mode::Land) {
            to(len(v) > 1.1f * s.stall ? Mode::Air : Mode::Hover);
            boost = 1.5f;
        } else if (mode == Mode::Air || mode == Mode::Hover) {
            if (height > 380.f) { noPlace = true; return; }
            to(Mode::Land);
        }
    }

    // ---- in the air: speed, height and turn trade against each other ----
    void air(const In& in, float dt) {
        const float V = std::max(3.f, len(v)), q = (V / s.stall) * (V / s.stall);
        float path = std::asin(clampf(v.z / V, -1.f, 1.f)), head = flat(v) > 0.3f + 0.15f * V ? yawOf(v) : yaw;
        const float stick = (t.climbsOnPush ? -1.f : 1.f) * in.sy, dive = std::max(0.f, stick), climb = std::max(0.f, -stick);
        brake = near(brake, in.hold > 0.55f ? (in.hold - 0.55f) / 0.45f : 0.f, 0.15f, dt);
        tuck = near(tuck, dive > 0.5f && path < -0.25f && in.hold < 0.2f ? clampf((dive - 0.5f) * 2.f, 0.f, 1.f) : 0.f, 0.25f, dt);
        const bool glides = in.hold > 0.08f;
        constexpr float kGlide = 11.f, kBest = 2.4f;
        const float cd = kBest > 0 ? 1.f / (2.f * kGlide * kBest) : 0, ci = kBest / (2.f * kGlide);
        const float topPush = cd * (s.top / s.stall) * (s.top / s.stall) * 1.35f;

        float aim = 0;
        if (stick != 0) aim = stick > 0 ? -1.25f * dive : 0.85f * climb, holds_ = false;
        else if (glides || (!t.keeps && in.go < 0.05f)) aim = clampf(-1.f / kGlide + (V - 1.45f * s.stall) * 0.03f / s.k, -0.45f, 0.10f), holds_ = false;
        else {
            if (!holds_ && std::fabs(path) < 0.10f) holds_ = true, holdZ_ = p.z;
            aim = holds_ ? clampf((holdZ_ - p.z) * 0.06f / s.k, -0.16f, 0.16f) : 0.f;
        }
        const float liftUp = boost > 0 ? 1.35f : 0.75f * clampf(flap, 0, 1) * clampf(1.9f - V / s.stall, 0.f, 1.f);
        const float most = std::min(3.4f, q * (1.f + 0.4f * brake) + liftUp);
        if (climb > 0 && V < 1.35f * s.stall && boost <= 0) aim = std::min(aim, mix(-0.12f, aim, clampf((V / s.stall - 0.95f) / 0.4f, 0.f, 1.f)));

        float quick = 1.7f / s.k;
        const float low = p.z - std::max(floorZ, floorAhead_) - 0.10f * s.L, arc = V * V / (kG * std::max(0.35f, std::min(3.0f, most) - 1.f));
        float steep = 0, deepest = 1.45f;   // the steepest way down from which it still comes round in time
        for (int i = 0; i < 9; ++i) { const float m = 0.5f * (steep + deepest); (arc * (1.f - std::cos(m)) * 1.3f + V * 0.34f * std::sin(m) < low ? steep : deepest) = m; }
        if (aim < -steep) aim = low < 0.05f * s.L ? 0.08f : -steep;
        if (aim > path && low < V * 4.f && path < -0.02f) quick = 3.6f / s.k;
        float side = in.sx;
        if (hurry_ > 0) {
            if (dodge_ != 0) side = mix(side, dodge_, hurry_);
            if (dodgeUp_ > 0) aim = std::max(aim, 0.95f * hurry_), quick = 3.4f / s.k, holds_ = false;
        }

        const float need = clampf(std::cos(path) + V * clampf((aim - path) * quick, -1.1f / s.k, 1.1f / s.k) / kG, -1.2f, 3.4f);
        const float room = std::acos(clampf(std::max(0.25f, std::fabs(need)) / std::max(0.3f, most), 0.f, 1.f));
        const float over = clampf(side * 0.96f, -room, room), w = 3.1f / s.k * t.turn;
        bankV += (w * w * (over - bank) - 2.f * w * bankV) * dt;
        bankV = clampf(bankV, -2.2f / s.k, 2.2f / s.k);
        bank = clampf(bank + bankV * dt, -1.25f, 1.25f);
        const float asked = need / std::max(0.30f, std::cos(bank));
        load = clampf(asked, -1.2f, most);
        stalled = asked > most + 0.12f && q < 1.1f && boost <= 0;

        float beats = in.go;
        const float drag0 = cd * q + ci * load * load / std::max(q, 0.35f);
        if (t.keeps && !glides && in.go < 0.05f && dive < 0.35f) beats = clampf((drag0 + std::max(0.f, std::sin(path)) + (s.cruise - V) * 0.09f / s.k) / 0.72f, 0.f, 0.72f);
        if (glides) beats *= 1.f - clampf((in.hold - 0.08f) * 3.f, 0.f, 1.f);
        if (boost > 0) beats = std::max(beats, 1.f);
        flap = near(flap, clampf(beats, 0, 1), 0.16f, dt);
        beat += flap > 0.04f ? (0.50f + 0.62f * flap + (boost > 0 ? 0.35f : 0.f)) * std::pow(kMean / s.L, 0.4f) * dt : 0.f;
        const float pulse = 1.f + 0.55f * std::sin(beat * 2.f * kPi);
        const float strong = std::max(topPush, 0.62f) * (boost > 0 ? 1.45f : 1.f);
        const float thrust = strong * flap * pulse * clampf(1.45f - 0.62f * V / s.top, 0.25f, 1.f);
        const float drag = cd * q * (1.f - 0.42f * tuck) + ci * load * load / std::max(q, 0.35f) + std::min(1.15f, 0.30f * brake * q);

        const float speed = std::max(2.5f, V + kG * (thrust - drag - std::sin(path)) * dt);
        path = clampf(path + kG * (load * std::cos(bank) - std::cos(path)) / V * dt, -1.45f, 1.25f);
        const float rate = kG * load * std::sin(bank) / (V * std::max(0.25f, std::cos(path)));
        turning = -clampf(rate, -1.7f, 1.7f);
        head = wrap(head + turning * dt);
        v = toward(head, path) * speed;
        const V3 right = aside(head);
        if (sideL_ < 1e8f && sideR_ > 1e8f) v = v + right * (4.f * dt * clampf(1.2f - sideL_ / s.wing, 0.f, 1.f) * s.k);
        if (sideR_ < 1e8f && sideL_ > 1e8f) v = v - right * (4.f * dt * clampf(1.2f - sideR_ / s.wing, 0.f, 1.f) * s.k);
        yaw = wrap(yaw + clampf(wrap(head - yaw), -3.f * dt, 3.f * dt));
        alpha = near(alpha, clampf(0.115f * load / std::max(0.22f, q) * (q < 1 ? 1.2f : 1.f) + 0.16f * brake, -0.10f, 0.55f), 0.10f, dt);

        if (in.hold > 0.6f && speed < 1.12f * s.stall && stick < 0.3f) return to(Mode::Hover);
        const bool easy = in.go < 0.1f && climb < 0.1f && boost <= 0;
        if (t.settles && easy && height < 0.28f * s.L && speed < 1.45f * s.stall && (in.hold > 0.08f || dive > 0.1f)) to(Mode::Land);
    }
    void hover(const In& in, float dt) {
        if (in.hold < 0.15f) ltFree_ = true;
        const float up = in.go - (ltFree_ ? in.hold : 0.f);
        const V3 f = ahead(in.camYaw), r = aside(in.camYaw);
        V3 goal = (f * in.sy + r * in.sx) * (0.85f * s.stall);
        if (len(goal) > 0.85f * s.stall) goal = unit(goal) * (0.85f * s.stall);
        goal.z = up > 0 ? 6.5f * s.k * up : 5.5f * s.k * up;
        if (std::fabs(up) < 0.05f) {
            if (!holds_ && std::fabs(v.z) < 1.2f) holds_ = true, holdZ_ = p.z;
            if (holds_) goal.z = clampf((holdZ_ - p.z) * 0.9f, -2.f, 2.f);
        } else holds_ = false;
        const float lowest = floorZ + 0.05f * s.L - p.z;
        if (lowest > 0) goal.z = std::max(goal.z, std::min(4.f, lowest * 2.f));
        const float soft = 0.55f * s.k;
        V3 a = (goal - v) * (1.f / soft);
        const float cap = 0.95f * kG;
        if (len(a) > cap) a = unit(a) * cap;
        v = v + a * dt;
        const float mag = std::sqrt(in.sx * in.sx + in.sy * in.sy);
        const float face = mag > 0.2f ? wrap(in.camYaw + std::atan2(-in.sx, in.sy) * (in.sy < -0.2f ? 0.f : 1.f)) : in.fire ? in.camYaw : yaw;
        const float off = wrap(face - yaw);
        turning = near(turning, clampf(off * 2.4f, -1.25f / s.k, 1.25f / s.k), 0.12f, dt);
        yaw = wrap(yaw + turning * dt);
        bank = near(bank, clampf(-dot(a, aside(yaw)) * -0.05f, -0.35f, 0.35f), 0.18f, dt), bankV = 0;
        alpha = near(alpha, 0.42f - clampf(dot(v, ahead(yaw)) / s.stall, -0.3f, 1.f) * 0.34f, 0.25f, dt);
        load = 1, tuck = 0, brake = near(brake, 0, 0.2f, dt), stalled = false;
        flap = near(flap, clampf(0.72f + 0.35f * up, 0.45f, 1.f), 0.15f, dt);
        beat += (0.62f + 0.55f * flap) * std::pow(kMean / s.L, 0.4f) * dt;
        const bool out = in.sy > 0.75f && in.hold < 0.2f;
        push_ = out ? push_ + dt * (in.go > 0.4f ? 2.f : 1.f) : 0.f;
        if (push_ > 0.7f && dot(v, ahead(yaw)) > 0.45f * s.stall) { boost = 2.4f; v = ahead(yaw) * std::max(flat(v), 0.75f * s.stall) + V3{0, 0, std::max(v.z, 1.5f)}; to(Mode::Air); return; }
        if (known_ && height < 0.10f * s.L && up < -0.05f) to(Mode::Land);
    }
    void leap(const In& in, float dt) {
        const float mag = std::max(0.f, std::min(1.f, std::sqrt(in.sx * in.sx + in.sy * in.sy)));
        const bool away = mag > 0.3f || flat(v) > 0.8f * s.stall;
        const float need = 0.70f * s.L - height;
        const float up = need > 0 ? std::max(5.2f * s.k, std::min(9.f * s.k, need * 1.6f)) : 3.f * s.k;
        v.z = step(v.z, up, 13.f * dt);
        const float on = flat(v), go = away ? step(on, 1.35f * s.stall, 7.5f * dt) : step(on, 0.f, 3.f * dt);
        if (away && mag > 0.3f) {
            const float off = wrap(in.camYaw + std::atan2(-in.sx, std::max(-0.2f, in.sy)) - yaw);
            turning = near(turning, clampf(off, -0.7f, 0.7f), 0.2f, dt);
        } else turning = near(turning, 0, 0.2f, dt);
        yaw = wrap(yaw + turning * dt);
        const V3 f = ahead(yaw) * go;
        v.x = f.x, v.y = f.y;
        flap = near(flap, 1.f, 0.08f, dt), load = 1, stalled = false;
        beat += 1.45f * std::pow(kMean / s.L, 0.4f) * dt;
        alpha = near(alpha, away ? 0.12f : 0.40f, 0.2f, dt);
        bank = near(bank, -turning * 0.4f, 0.2f, dt), bankV = 0;
        if (since > 3.5f || (since > 0.5f && height > 0.68f * s.L)) {
            if (away) boost = 2.4f, to(Mode::Air);
            else to(Mode::Hover);
        }
    }
    // The closer the ground, the slower: height over sinking speed stays the same, as birds do it.
    void land(const In& in, float dt) {
        const float h = std::max(0.f, p.z - std::max(floorZ, std::min(floorAhead_, floorZ + 0.4f * s.L)));
        const float on = flat(v), calm = clampf(h / (1.1f * s.L), 0.f, 1.f);
        const float go = std::min(on, std::max(1.6f * s.k, (0.30f + 1.15f * ease(calm)) * s.stall));
        const float now = step(on, go, (0.55f + 0.35f * (1 - calm)) * kG * dt);
        const float down = -clampf(h / 1.15f, 0.7f * s.k, mix(3.2f * s.k, 13.f * s.k, ease(h / (4.f * s.L))));
        v.z = step(v.z, down, 1.25f * kG * dt);
        turning = near(turning, clampf(-in.sx * 0.75f / s.k, -0.8f, 0.8f), 0.2f, dt);
        yaw = wrap(yaw + turning * dt);
        const float head = on > 0.5f ? wrap(yawOf(v) + clampf(wrap(yaw - yawOf(v)), -1.6f * dt, 1.6f * dt)) : yaw;
        const V3 f = ahead(head) * now;
        v.x = f.x, v.y = f.y;
        bank = near(bank, clampf(-turning * on * 0.05f, -0.4f, 0.4f) * calm, 0.15f, dt), bankV = 0;
        const float rear = h < 1.2f * s.L ? 0.62f * ease((1.2f * s.L - h) / (0.7f * s.L)) * ease(h / (0.20f * s.L)) : 0.06f;
        alpha = near(alpha, rear, 0.10f, dt);
        brake = near(brake, h < 1.4f * s.L ? 1.f : 0.3f, 0.15f, dt), tuck = 0, load = 1, stalled = false;
        flap = near(flap, h < 1.5f * s.L ? 0.9f : on < 1.2f * s.stall ? 0.6f : 0.05f, 0.15f, dt);
        beat += (0.55f + 0.6f * flap) * std::pow(kMean / s.L, 0.4f) * (flap > 0.08f ? 1.f : 0.f) * dt;
        if (since > 40.f) to(Mode::Hover);
    }

    // ---- on its feet ----
    float walkTop() const { return 4.4f * s.k; }
    float runTop() const { return 13.5f * s.k * std::sqrt(clampf(t.speed, 0.4f, 2.5f)); }
    void walk(const In& in, float dt) {
        const float mag = std::min(1.f, std::sqrt(in.sx * in.sx + in.sy * in.sy));
        float on = dot(v, ahead(yaw));
        if (mode == Mode::Crouch) {
            on = step(on, std::min(on, walkTop()), 5.f * dt);
            turning = near(turning, 0, 0.08f, dt);
            v = ahead(yaw) * on;
            flap = near(flap, 1.f, 0.1f, dt);
            if (since >= 0.30f * s.k) {
                v = ahead(yaw) * (on + 2.5f * s.k) + V3{0, 0, 7.8f * s.k};
                tookOff = true;
                beat = std::floor(beat) + 0.25f;
                to(Mode::Leap);
            }
            return;
        }
        want = mag < 0.12f ? 0.f : mix(walkTop() * mag, runTop(), clampf(in.go * 1.1f, 0.f, 1.f) * mag) * (1.f - 0.65f * in.hold);
        const float face = mag > 0.12f ? wrap(in.camYaw + std::atan2(-in.sx, in.sy)) : yaw, off = wrap(face - yaw);
        const float quick = mix(1.75f, 0.75f, clampf(on / runTop(), 0.f, 1.f)) / s.k * t.turn;
        turning = near(turning, clampf(off * 3.f, -quick, quick), 0.10f * s.k, dt);
        yaw = wrap(yaw + turning * dt);
        const float along = want * clampf(std::cos(off) * 1.15f, 0.f, 1.f) * clampf(1.25f - 1.1f * std::max(0.f, lean), 0.25f, 1.f);
        on = step(on, along, (along > on ? 5.0f : 9.5f) * dt);
        v = ahead(yaw) * std::max(0.f, on);
        load = 1, tuck = brake = 0, stalled = false;
        flap = near(flap, 0.f, 0.2f, dt), bank = near(bank, 0, 0.15f, dt), bankV = 0, alpha = near(alpha, 0, 0.12f, dt);
        const float steps = std::fabs(on) / (on > 7.f * s.k ? 0.85f * s.L : 0.44f * s.L) + (on < 0.6f ? 0.16f * std::fabs(turning) : 0.f);
        stride += steps * dt;
    }
    void stand(V3 go, World& w, float dt) {
        faced_ -= dt;
        const V3 f = ahead(yaw), r = aside(yaw);
        const V3 c = p + V3{0, 0, s.high};
        Hit h;
        float d = flat(go);
        const float nose = s.reach;
        if (w.ray(c, c + f * (nose + d + 0.2f), &h) && h.normal.z < 0.75f) {
            faced_ = 0.3f;
            const float left = h.d - nose - 0.1f;
            if (left < d) {
                const V3 n = unit(V3{h.normal.x, h.normal.y, 0});
                const float into = -dot(go, n);
                if (len(v) > 3.f && into > 0.6f * d) jolt = std::max(jolt, len(v));
                go = f * std::max(0.f, left);
                if (left < 0) go = f * std::max(left, -3.f * dt) + unit(n - f * dot(n, f)) * (0.8f * dt);
                v = v * (into > 0.5f * d ? std::exp2(-dt / 0.05f) : 0.97f);
            }
        }
        p.x += go.x, p.y += go.y;

        const float up = 0.30f * s.L, lx = 0.09f * s.L, ly = 0.21f * s.L;
        for (int i = 0; i < 4; ++i) {
            if ((frame_ + uint32_t(i)) % 2 && len(v) > 0.1f) continue;
            const V3 at = p + f * (i < 2 ? ly : -ly) + r * (i & 1 ? lx : -lx);
            const float z = under(w, {at.x, at.y, p.z + up});
            foot_[i] = std::fabs(z - p.z) < 0.45f * s.L ? z : p.z - 0.12f * s.L;
        }
        const float mid = under(w, {p.x, p.y, p.z + up});
        const float front = 0.5f * (foot_[0] + foot_[1]), back = 0.5f * (foot_[2] + foot_[3]);
        const float left = 0.5f * (foot_[0] + foot_[2]), right = 0.5f * (foot_[1] + foot_[3]);
        lean = near(lean, clampf(std::atan2(front - back, 2 * ly), -0.65f, 0.65f), 0.09f, dt);
        tilt = near(tilt, clampf(std::atan2(left - right, 2 * lx), -0.35f, 0.35f), 0.11f, dt);
        const float ground = std::max(mid, std::min(0.5f * (front + back), mid + 0.10f * s.L));
        if (p.z - mid > 0.34f * s.L && ground < p.z - 0.2f * s.L) {
            v = ahead(yaw) * std::max(flat(v), 3.f) + V3{0, 0, 1.5f * s.k};
            tookOff = true, height = p.z - mid;
            to(Mode::Leap);
            return;
        }
        const float slow = 5.f + 1.2f * len(v);
        p.z = ground > p.z ? std::min(near(p.z, ground, 0.035f, dt), p.z + (6.f * s.k + 1.2f * len(v)) * dt) : std::max(ground, p.z - (slow + 4.f * (p.z - ground)) * dt);
        floorZ = ground, height = p.z - ground;
    }

    // ---- through the air without going through a wall ----
    void fly(V3 go, World& w, float dt) {
        const V3 c = middle();
        for (int turn = 0; turn < 3; ++turn) {
            const float d = len(go);
            if (d < 1e-5f) break;
            const V3 dir = go * (1.f / d);
            Hit h;
            if (!w.ray(c, c + dir * (d + s.body), &h)) { p = p + go; go = {}; break; }
            const float clear = std::max(0.f, h.d - s.body);
            const float into = -dot(v, h.normal);
            if (clear >= d) { p = p + go; go = {}; break; }
            if (turn == 2) break;
            go = dir * clear + (go - dir * clear) - h.normal * dot(go - dir * clear, h.normal);
            if (into > 0) {
                if (h.normal.z < 0.6f || into > 6.f) jolt = std::max(jolt, into);
                v = v + h.normal * (into * 1.04f);
                v = v * (h.normal.z > 0.6f ? 0.995f : std::exp2(-dt / 0.6f));
            }
            if (h.d < s.body) p = p + h.normal * std::min(s.body - h.d, 6.f * dt);
            slideT_ += dt;
            if (mode == Mode::Air && h.normal.z < 0.5f && into > 0.55f * len(v) + 3.f) { v = h.normal * (2.5f * s.k) + V3{0, 0, 1.f}; to(Mode::Hover); return; }
            if (mode == Mode::Air && len(v) < 0.7f * s.stall && boost <= 0) { to(Mode::Hover); return; }
        }
        const float z = under(w, {p.x, p.y, std::max(middle().z, p.z + 0.6f * s.high) + std::max(0.f, -v.z * dt)});
        floorZ = z, height = p.z - z;
        if (p.z > z + 0.02f) return;
        const float into = -v.z, sunk = z - p.z;
        p.z = sunk < std::max(0.f, into) * dt + 0.25f ? z : p.z + std::min(sunk, 14.f * s.k * dt);
        if (mode == Mode::Land || mode == Mode::Hover || (mode == Mode::Air && flat(v) < 1.5f * s.stall && boost <= 0)) {
            if (mode == Mode::Hover && since < 0.4f) { v.z = std::max(0.f, v.z); return; }
            if (into > 3.5f * s.k) jolt = std::max(jolt, into);
            landed = true;
            for (float& f : foot_) f = z;
            v = ahead(yaw) * std::max(0.f, dot(v, ahead(yaw)));
            lean = pitch * 0.5f, tilt = roll * 0.5f;
            to(Mode::Ground);
            return;
        }
        if (into > 5.f) jolt = std::max(jolt, into);
        v.z = std::max(v.z, 0.04f * flat(v));
    }
    void shape(float dt) {
        const float V = std::max(1.f, len(v)), path = flying() ? std::asin(clampf(v.z / V, -1.f, 1.f)) : 0.f;
        float wantPitch = 0, wantRoll = 0;
        switch (mode) {
            case Mode::Ground: wantPitch = lean, wantRoll = tilt; break;
            case Mode::Crouch: wantPitch = lean + 0.10f * ease(since / 0.3f), wantRoll = tilt; break;
            case Mode::Leap: wantPitch = clampf(alpha + 0.35f * path, -0.2f, 0.6f), wantRoll = bank; break;
            case Mode::Air: wantPitch = clampf(path + alpha, -1.35f, 1.2f), wantRoll = bank; break;
            case Mode::Hover: wantPitch = alpha, wantRoll = bank; break;
            case Mode::Land: wantPitch = alpha + clampf(path, -0.35f, 0.f) * clampf(height / s.L - 0.8f, 0.f, 1.f), wantRoll = bank; break;
        }
        const float half = mode == Mode::Air ? 0.06f : mode == Mode::Ground ? mix(0.17f, 0.05f, clampf(since / 0.8f, 0.f, 1.f)) : 0.12f;
        pitch = near(pitch, wantPitch, half, dt), roll = near(roll, wantRoll, half, dt);
    }

    // ---- never stuck: remember where there was room, and be carried back there ----
    void watch(V3 from, V3 go, const In& in, World&, float dt) {
        const float asked = std::max(len(go), (std::fabs(in.sx) + std::fabs(in.sy) > 0.5f ? 1.5f : 0.f) * dt), got = len(p - from);
        const bool turns = std::fabs(turning) > 0.12f;
        stuck_ = asked > 0.8f * dt && got < 0.2f * asked && !turns && mode != Mode::Crouch && !(mode == Mode::Ground && faced_ > 0) ? stuck_ + dt : std::max(0.f, stuck_ - 3.f * dt);
        if (wallAt_ > 2.f * s.body && sideL_ > 1e8f && sideR_ > 1e8f && stuck_ <= 0) free_ += dt; else free_ = 0;
        if (free_ > 0.5f && len(p - good_) > 0.4f * s.L) good_ = p, goodYaw_ = yaw, free_ = 0;
        if (stuck_ > (flying() ? 1.6f : 5.f) && len(p - good_) > 0.3f * s.L) help_ = 3.f, stuck_ = 0, rescued = true;
    }
    void pulled(World& w, float dt) {
        help_ -= dt;
        const V3 d = good_ - p;
        const float l = len(d), go = std::max(10.f, l * 2.f) * dt;
        v = {};
        if (l <= go || help_ <= 0) {
            p = good_, help_ = 0;
            const float z = under(w, p + V3{0, 0, 0.6f * s.high});
            to(p.z - z < 0.12f * s.L ? Mode::Ground : Mode::Hover);
            for (float& f : foot_) f = z;
            return;
        }
        p = p + d * (go / l);
        flap = 0.8f, beat += dt;
        shape(dt);
    }
};

// ---- the camera: behind, further back with speed, never past a wall --------------------------------------------------
struct Camera {
    float yaw = 0, pitch = -0.17f, dist = 0, shown = 0, fov = 58, roll = 0;
    V3 focus, at;
    float idle = 0, lifted = 0;
    void begin(const Flight& f) {
        *this = Camera{};
        yaw = f.yaw, focus = f.p + V3{0, 0, 0.32f * f.s.L};
        dist = shown = 1.f * f.s.L;
        lastYaw_ = f.yaw;
        at = focus - toward(yaw, pitch) * shown;
    }
    // cx, cy: how far to turn this frame, radians.
    void tick(const Flight& f, float cx, float cy, bool aims, World& w, float dt) {
        const bool air = f.mode == Mode::Air || f.mode == Mode::Land || f.mode == Mode::Leap;
        const float L = f.s.L, V = len(f.v), fast = clampf(V / (5.f * f.s.stall), 0.f, 1.f), turnedBy = wrap(f.yaw - lastYaw_);
        lastYaw_ = f.yaw;
        if (air) yaw = wrap(yaw + turnedBy * 0.75f);
        yaw = wrap(yaw - cx), pitch = clampf(pitch + cy, -1.25f, 0.75f);
        idle = std::fabs(cx) + std::fabs(cy) > 1e-4f ? 0.f : idle + dt;
        const float path = V > 2.f ? std::asin(clampf(f.v.z / V, -1.f, 1.f)) : 0.f;
        const float back = air ? 0.7f : V > 1.f ? 2.2f : 1e9f;
        if (idle > back && !(aims && !air)) {
            const float half = (air ? 0.30f : 0.9f) * (aims ? 2.5f : 1.f), in = clampf((idle - back) * 2.f, 0.05f, 1.f);
            yaw = wrap(f.yaw + wrap(yaw - f.yaw) * std::exp2(-dt * in / half));
            pitch = near(pitch, air ? clampf(-0.17f + 0.60f * path, -0.95f, 0.45f) : -0.17f, half * 1.6f / in, dt);
        }
        const V3 to = f.p + V3{0, 0, (0.32f + 0.05f * fast) * L};
        focus = V3{near(focus.x, to.x, 0.045f, dt), near(focus.y, to.y, 0.045f, dt), near(focus.z, to.z, 0.07f, dt)};
        const V3 lag = focus - to;
        if (len(lag) > 0.45f * L) focus = to + unit(lag) * (0.45f * L);
        if (len(lag) > 6.f * L) focus = to;
        const float far = (f.mode == Mode::Ground ? 1.02f : 1.12f + 0.55f * ease(fast)) * L * f.t.far;
        dist = near(dist, far, 0.35f, dt);
        ++frame_;
        lifted = near(lifted, lift_, 0.25f, dt);
        const V3 dir = toward(yaw, std::max(-1.35f, pitch - lifted)), right = aside(yaw), up = cross(right, dir);
        float clear = dist;
        Hit h;
        const V3 from = f.middle() + V3{0, 0, 0.02f * L};
        V3 base = focus;
        if (w.ray(from, focus, &h)) base = from + (focus - from) * clampf((h.d - 0.4f) / std::max(0.01f, len(focus - from)), 0.f, 1.f);
        constexpr float kSkin = 0.7f;
        const float least = 0.45f * dist;   // leaves push the camera no nearer than this: it may stand in a crown itself
        const auto feel = [&](V3 off) {
            const V3 to2 = base - dir * (dist + kSkin) + off;
            if (!w.leaf(base, to2, &h)) return;
            if (h.d - kSkin < least) h.d = w.ray(base, to2, &h) ? std::min(h.d, least + kSkin) : least + kSkin;
            clear = std::min(clear, std::max(0.f, h.d - kSkin));
        };
        feel({});
        feel(right * (frame_ & 1 ? 0.8f : -0.8f));
        if (frame_ % 3 == 0) feel(up * -0.8f);
        if (frame_ % 6 == 1) {
            const auto far2 = [&](float more) { const V3 d = toward(yaw, std::max(-1.35f, pitch - more)); return w.leaf(base, base - d * (dist + kSkin), &h) ? h.d : dist + kSkin; };
            if (far2(0) > 0.75f * dist) lift_ = 0;
            else if (const float a = far2(0.5f), b = far2(1.0f); std::max(a, b) > std::max(0.45f * dist, far2(0) * 1.2f)) lift_ = a > 0.75f * dist || a > b ? 0.5f : 1.0f;
        }
        shown = clear < shown ? std::min(clear, near(shown, clear, 0.03f, dt)) : near(shown, clear, 0.40f, dt);
        shown = std::min(shown, clear);
        at = base - dir * shown;
        float z = 0;
        if (w.floor(at + V3{0, 0, 1.2f}, &z) && at.z < z + 0.7f) at.z = z + 0.7f;
        if (w.water(at, &z) && at.z < z + 0.5f && at.z > z - 6.f) at.z = z + 0.5f;
        roll = near(roll, air ? clampf(-f.bank * 0.16f, -0.18f, 0.18f) : 0.f, 0.2f, dt);
        fov = near(fov, mix(56.f, 74.f, ease(fast)), 0.3f, dt);
    }

  private:
    float lastYaw_ = 0, lift_ = 0;
    uint32_t frame_ = 0;
};

// ---- where the head looks and the flame goes ------------------------------------------------------------------------
struct Aim {
    float yaw = 0, pitch = 0;       // against the body
    V3 dir{0, 1, 0};
    void tick(const Flight& f, V3 mouth, V3 target, bool wanted, float dt) {
        const Quat q = turned(f.yaw, f.pitch, f.roll), back{-q.x, -q.y, -q.z, q.w};
        const V3 d = rotate(back, unit(target - mouth));
        const float y = wanted ? clampf(yawOf(d), -1.9f, 1.9f) : clampf(-f.turning * -0.45f, -0.5f, 0.5f), p = wanted ? clampf(pitchOf(d), -1.25f, 0.85f) : 0.f;
        const float most = 3.6f / f.s.k * dt;
        yaw += clampf((y - yaw) * 0.25f, -most, most), pitch += clampf((p - pitch) * 0.25f, -most, most);
        dir = rotate(q, toward(yaw, pitch));
    }
};

// ---- the flame -------------------------------------------------------------------------------------------------------
struct Flame {
    float heat = 0, out = 0, reach = 25, blocked = 1e9f;   // how hot, how far its tip has come
    void tick(bool on, float far, float clear, float dt) {
        reach = far, blocked = clear;
        heat = near(heat, on ? 1.f : 0.f, on ? 0.10f : 0.12f, dt);
        if (!on && heat < 0.02f) heat = 0;
        out = on ? std::min(std::min(far, clear + 0.8f), out + (30.f + far) * dt) : heat > 0 ? out : 0.f;
    }
    static float wide(float along) { return 0.55f + 0.15f * along; }
    // 0 outside, up to 1 at the mouth.
    float at(V3 mouth, V3 dir, V3 p, float size) const {
        if (heat <= 0.05f) return 0;
        const V3 d = p - mouth;
        const float along = dot(d, dir);
        if (along < -size || along > out + size) return 0;
        const float off = len(d - dir * along) - size, r = wide(std::max(0.f, along));
        if (off > r) return 0;
        return heat * (1.f - 0.6f * clampf(along / std::max(1.f, reach), 0.f, 1.f)) * (off < 0.4f * r ? 1.f : 1.f - 0.6f * (off - 0.4f * r) / (0.6f * r));
    }
};
inline float flameReach(float metres, float percent) { return 25.f * std::pow(clampf(metres, kLeast, kMost) / kMean, 0.6f) * percent / 100.f; }

// ---- the gust: the nearer and the lighter, the further ---------------------------------------------------------------
struct Gust {
    V3 at, dir;
    float reach = 20, power = 1, cosine = -2, r = -1;   // cosine -2: a ring to all sides
    bool on = false;
    void begin(V3 from, V3 to, float far, float strong, float open) { at = from, dir = unit(to), reach = far, power = strong, cosine = open, r = 0, on = true; }
    bool advance(float dt, float* a, float* b) {
        if (!on) return false;
        *a = r, r += (24.f + 0.9f * reach) * dt, *b = std::min(r, reach);
        if (r >= reach) on = false;
        return true;
    }
    bool covers(V3 p) const { const V3 d = p - at; return cosine < -1.5f || len(d) < 2.f || dot(unit(d), dir) >= cosine; }
    V3 push(V3 p, float kg) const {
        V3 d = p - at;
        const float l = len(d);
        if (l >= reach || !covers(p)) return {};
        const float soft = std::pow(1.f - l / reach, 0.8f), light = clampf(std::pow(1400.f / std::max(20.f, kg), 0.42f), 0.25f, 1.55f);
        d.z = 0;
        const V3 out = l > 0.5f ? unit(d) : dir, way = cosine < -1.5f ? out : unit(out + V3{dir.x, dir.y, 0} * 0.8f);
        const float hit = 13.5f * power * soft * light;
        return way * hit + V3{0, 0, 0.38f * hit};
    }
};

// ---- which clip plays ------------------------------------------------------------------------------------------------
enum Clip : uint8_t { cIdle, cWalk, cRun, cTakeoff, cFlap, cGlide, cHover, cDive, cBankL, cBankR, cLand, cFire, cRoar, cGust, cRear, kClips };
inline const char* const kClipName[kClips] = {"idle", "walk", "run", "takeoff", "flap", "glide", "hover", "dive", "bank_l", "bank_r", "land", "fire", "roar", "gust", "rear"};
inline bool loops(int c) { return c == cIdle || c == cWalk || c == cRun || c == cFlap || c == cGlide || c == cHover || c == cDive; }
inline bool added(int c) { return c == cBankL || c == cBankR || c == cFire; }
inline uint32_t fnv(const char* s) {
    uint32_t h = 0x811C9DC5u;
    for (; *s; ++s) h = (h ^ uint8_t(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s)) * 0x01000193u;
    return h;
}
struct Clips {
    int index[kClips];
    float length[kClips];
    int count = 0;
    Clips() { for (int i = 0; i < kClips; ++i) index[i] = -1, length[i] = 1.f; }
    bool has(int c) const { return index[c] >= 0; }
    int stand(int c) const {   // what plays when one is missing
        static const uint8_t other[kClips][3] = {{cGlide, cHover, cIdle}, {cRun, cIdle, cWalk}, {cWalk, cIdle, cRun}, {cFlap, cHover, cIdle}, {cHover, cGlide, cIdle}, {cFlap, cHover, cIdle}, {cFlap, cGlide, cIdle}, {cGlide, cFlap, cIdle},
                                                {cBankL, cBankL, cBankL}, {cBankR, cBankR, cBankR}, {cHover, cFlap, cIdle}, {cFire, cFire, cFire}, {cRear, cRear, cRear}, {cGust, cGust, cGust}, {cRoar, cRoar, cRoar}};
        if (has(c)) return c;
        for (uint8_t o : other[c]) if (has(o)) return o;
        return -1;
    }
};
enum class Act : uint8_t { None, Roar, Gust };
struct Layer { int clip = -1; float time = 0, weight = 0; uint32_t flags = 0; };

struct Player {
    float w[kClips] = {};
    float clock = 0, actT = 0;
    Act act = Act::None;
    float landT = 1e9f, leapT = 1e9f;
    void start(Act a) { act = a, actT = 0; }
    static float hits(Act a) { return a == Act::Gust ? 0.42f : 0.35f; }
    float actLong(const Clips& c) const { return act == Act::Roar ? (c.has(cRoar) || c.has(cRear) ? clampf(c.length[c.stand(cRoar)], 1.f, 5.f) : 1.8f) : c.has(cGust) ? clampf(c.length[cGust], 0.7f, 3.f) : 1.1f; }
    // Returns how many of the six places are used.
    int tick(const Flight& f, float heat, const Clips& c, float dt, Layer out[6]) {
        clock += dt, actT += dt, landT += dt, leapT += dt;
        if (f.landed) landT = 0;
        if (f.mode == Mode::Crouch) leapT = f.since;
        float to[kClips] = {};
        const float on = flat(f.v), walk = 4.4f * f.s.k;
        switch (f.mode) {
            case Mode::Ground: {
                const float still = clampf(1.f - on / (0.22f * walk), 0.f, 1.f) * clampf(1.f - (std::fabs(f.turning) - 0.10f) * 5.f, 0.f, 1.f), run = clampf((on - 1.15f * walk) / (0.7f * walk), 0.f, 1.f);
                to[cIdle] = still, to[cRun] = (1 - still) * run, to[cWalk] = (1 - still) * (1 - run);
                if (landT < 0.8f && on < 1.5f * walk) { const float k = 1.f - ease(landT / 0.8f); for (float& x : to) x *= 1 - k; to[cLand] = k; }
                break;
            }
            case Mode::Crouch: to[cTakeoff] = 1; break;
            case Mode::Leap: to[c.has(cTakeoff) && leapT < c.length[cTakeoff] ? cTakeoff : cFlap] = 1; break;
            case Mode::Air: {
                const float fall = clampf(f.tuck * 1.1f, 0.f, 1.f), wing = clampf(f.flap * 1.8f, 0.f, 1.f) * (1 - fall);
                to[cDive] = fall, to[cFlap] = wing, to[cGlide] = (1 - fall) * (1 - wing);
                if (f.brake > 0.05f) { const float k = 0.7f * f.brake; for (float& x : to) x *= 1 - k; to[cHover] += k; }
                break;
            }
            case Mode::Hover: to[cHover] = 1; break;
            case Mode::Land: {
                const float near1 = clampf(1.f - f.height / (0.75f * f.s.L), 0.f, 1.f), slow = clampf(1.5f - f.height / (1.4f * f.s.L), 0.f, 1.f);
                to[cLand] = near1, to[cHover] = (1 - near1) * slow, to[cGlide] = (1 - near1) * (1 - slow);
                break;
            }
        }
        if (act != Act::None) {
            const float all = actLong(c), k = ease(actT / 0.18f) * ease((all - actT) / 0.30f);
            if (actT >= all) act = Act::None;
            else if (act == Act::Roar && (c.has(cRoar) || c.has(cRear))) { const float p = f.flying() ? 0.45f * k : k; for (float& x : to) x *= 1 - p; to[c.stand(cRoar)] += p; }
            else if (act == Act::Gust) {
                const int g = !f.flying() && c.has(cGust) ? cGust : f.flying() && c.has(cGust) && f.mode == Mode::Hover ? cGust : cHover;
                for (float& x : to) x *= 1 - k;
                to[g] += k;
            }
        }
        const float half = f.mode == Mode::Land || f.mode == Mode::Crouch ? 0.07f : 0.11f;
        float sum = 0;
        float shown[kClips] = {};
        for (int i = 0; i < kClips; ++i) {
            if (added(i)) continue;
            w[i] = near(w[i], to[i], half, dt);
            if (w[i] < 0.004f && to[i] <= 0) w[i] = 0;
            const int s = c.stand(i);
            if (w[i] > 0 && s >= 0 && !added(s)) shown[s] += w[i];
        }
        const float turn = clampf(std::fabs(f.bank) / 0.9f, 0.f, 1.f) * (f.mode == Mode::Air ? 1.f : 0.4f) * (f.flying() ? 1.f : 0.f);
        w[cBankL] = near(w[cBankL], f.bank < 0 ? turn : 0.f, 0.1f, dt), w[cBankR] = near(w[cBankR], f.bank > 0 ? turn : 0.f, 0.1f, dt);
        w[cFire] = near(w[cFire], std::max(heat, act == Act::Roar && f.flying() ? 0.8f * ease(actT / 0.2f) : 0.f), 0.05f, dt);
        const int extra = c.has(cFire) && w[cFire] > 0.01f ? 1 : 0, lean = f.bank < 0 ? cBankL : cBankR, bankOn = c.has(lean) && w[lean] > 0.01f ? 1 : 0;
        int n = 0;
        const int places = 6 - extra - bankOn;
        for (; n < places; ++n) {
            int best = -1;
            for (int i = 0; i < kClips; ++i) if (!added(i) && shown[i] > 0.01f && (best < 0 || shown[i] > shown[best])) best = i;
            if (best < 0) break;
            out[n] = {c.index[best], timeOf(best, f, c), shown[best], loops(best) ? 1u : 0u};
            sum += shown[best], shown[best] = 0;
        }
        for (int i = 0; i < n; ++i) out[i].weight = sum > 0 ? out[i].weight / sum : 0;
        if (bankOn) out[n++] = {c.index[lean], pose(lean, c, w[lean]), w[lean], 2u};
        if (extra) out[n++] = {c.index[cFire], pose(cFire, c, 1.f), clampf(w[cFire], 0, 1), 2u};
        for (int i = n; i < 6; ++i) out[i] = Layer{};
        return n;
    }

  private:
    float pose(int clip, const Clips& c, float) const {   // an added clip that is short is held, a long one runs round
        const float l = c.length[clip];
        return l <= 0.05f ? 0.f : clip == cFire ? std::fmod(clock, l) : std::min(0.5f * l, l);
    }
    float timeOf(int clip, const Flight& f, const Clips& c) const {
        const float l = std::max(0.02f, c.length[clip]);
        const auto turnsOf = [&](float t) { return (t - std::floor(t)) * l; };
        switch (clip) {
            case cWalk: case cRun: return turnsOf(f.stride);
            case cFlap: case cHover: return turnsOf(f.beat);
            case cTakeoff: return std::min(l, leapT);
            case cLand: return f.mode == Mode::Land ? clampf(1.f - f.height / (0.75f * f.s.L), 0.f, 1.f) * 0.55f * l : std::min(l, (0.55f + 0.45f * landT / 0.8f) * l);
            case cRoar: case cRear: case cGust: return std::min(l, actT);
            default: return std::fmod(clock, l);
        }
    }
};

// ---- the voice: roar, flame, wings, steps, made here ----------------------------------------------------------------
struct Voice {
    static constexpr int kRate = 22050;
    float volume = 0, flame = 0, wind = 0, deep = 1;      // wanted now; deep: 1 for 15 m, less for a bigger throat
    void roar(float strong) { roarT_ = 0, roarL_ = strong; }
    void wing(float strong) { wingT_ = 0, wingL_ = strong; }
    void thump(float strong) { if (thumpT_ > 0.12f) thumpT_ = 0, thumpL_ = strong, thumpP_ = 0; }
    bool quiet() const { return (have_ < 0.002f || (fire_ < 0.003f && air_ < 0.003f && wingT_ > 1 && thumpT_ > 1)) && roarT_ > kRoar; }
    void hush() { roarT_ = wingT_ = thumpT_ = 1e9f, flame = wind = 0; }
    void render(int16_t* out, int frames) {
        const float dt = 1.f / float(kRate);
        for (int i = 0; i < frames; ++i) {
            have_ += (volume - have_) * 0.002f, fire_ += (flame - fire_) * 0.0012f, air_ += (wind - air_) * 0.0005f;
            const float n = noise();
            low_ += (n - low_) * 0.045f, mid_ += (n - mid_) * 0.20f, rum_ += (low_ - rum_) * 0.05f;
            slow_ += 7.3f * dt, slow_ -= std::floor(slow_);
            float l = (low_ * 1.5f + (mid_ - low_) * 0.55f + rum_ * 2.5f) * fire_ * (0.85f + 0.15f * wave(slow_));
            l += (low_ - rum_) * air_ * 0.9f;
            if (wingT_ < 1.f) { const float u = wingT_ / 0.42f, e = u < 1 ? std::sin(u * kPi) : 0.f; l += (low_ * 2.6f + rum_ * 3.f) * e * e * wingL_, wingT_ += dt; }
            if (thumpT_ < 1.f) { thumpP_ += (34.f + 60.f * std::exp(-thumpT_ * 30.f)) * dt; l += wave(thumpP_ - std::floor(thumpP_)) * std::exp(-thumpT_ * 11.f) * thumpL_ * std::min(1.f, thumpT_ * 300.f), thumpT_ += dt; }
            if (roarT_ < kRoar) {
                const float u = roarT_ / kRoar, e = std::min(1.f, u * 9.f) * std::pow(1.f - u, 0.7f);
                const float f = deep * (62.f + 58.f * std::sin(std::min(1.f, u * 1.6f) * kPi)) * (1.f + 0.05f * low_);
                rattle_ += (23.f + 14.f * u) * dt, rattle_ -= std::floor(rattle_);
                float s = 0;
                for (int k = 0; k < 3; ++k) { ph_[k] += f * (k == 0 ? 1.f : k == 1 ? 1.503f : 2.02f) * dt, ph_[k] -= std::floor(ph_[k]); s += (ph_[k] * 2 - 1) * (k == 0 ? 0.6f : 0.35f); }
                form_ += (s - form_ - bp_ * 0.35f) * 0.12f, bp_ += form_ * 0.12f;
                l += (bp_ * 0.9f + s * 0.18f + (mid_ - rum_) * 1.1f) * e * roarL_ * (0.62f + 0.38f * wave(rattle_));
                roarT_ += dt;
            }
            l *= have_;
            const float r = l * 0.94f + old_ * 0.06f;
            old_ = l;
            *out++ = pack(l), *out++ = pack(r);
        }
    }

  private:
    static constexpr float kRoar = 2.6f;
    static float wave(float x) { const float y = x < 0.5f ? x * 4 - 1 : 3 - x * 4; return y * (1.5f - 0.5f * y * y); }
    static int16_t pack(float x) { x *= 1.5f; return int16_t(x / (1.f + std::fabs(x)) * 30000.f); }
    float noise() { seed_ ^= seed_ << 13, seed_ ^= seed_ >> 17, seed_ ^= seed_ << 5; return float(int32_t(seed_)) * (1.f / 2147483648.f); }
    float have_ = 0, fire_ = 0, air_ = 0, low_ = 0, mid_ = 0, rum_ = 0, slow_ = 0, wingT_ = 1e9f, wingL_ = 0, thumpT_ = 1e9f, thumpL_ = 0, thumpP_ = 0, roarT_ = 1e9f, roarL_ = 0, rattle_ = 0, ph_[3] = {}, form_ = 0, bp_ = 0, old_ = 0;
    uint32_t seed_ = 0x2F6E2B1u;
};

struct Neck {                       // the bones that turn the head, front to back shares
    int bone[7];
    float share[7];
    int n = 0;
    void read(const uint32_t* names, uint32_t count) {
        n = 0;
        int found[16], many = 0;
        char name[12];
        const auto find = [&](const char* s) { const uint32_t h = fnv(s); for (uint32_t i = 0; i < count && i < 256; ++i) if (names[i] == h) return int(i); return -1; };
        for (int i = 0; i < 16; ++i) {
            std::snprintf(name, sizeof name, "neck_%d", i);
            const int b = find(name);
            if (b >= 0) found[many++] = b;
        }
        const int head = find("head"), room = head >= 0 ? 6 : 7;
        const int take = std::min(many, room);
        for (int i = 0; i < take; ++i) bone[n] = found[many <= room ? i : i * (many - 1) / std::max(1, take - 1)], share[n++] = 1.f;
        if (head >= 0) bone[n] = head, share[n++] = 1.6f;
        float sum = 0;
        for (int i = 0; i < n; ++i) sum += share[i];
        for (int i = 0; i < n; ++i) share[i] /= std::max(0.01f, sum);
    }
};
}  // namespace core
}  // namespace dragon
