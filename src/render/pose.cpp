#include "pose.h"

#include <algorithm>
#include <cmath>

namespace pose {
namespace {
Quat mul(Quat a, Quat b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
Quat back(Quat q) { return {-q.x, -q.y, -q.z, q.w}; }
Quat unit(Quat q) {
    const float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return l > 1e-6f ? Quat{q.x / l, q.y / l, q.z / l, q.w / l} : Quat{};
}
float dot(Quat a, Quat b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
Quat toward(Quat a, Quat b, float t) {
    const float s = dot(a, b) >= 0 ? 1.f : -1.f;
    return unit({a.x + (s * b.x - a.x) * t, a.y + (s * b.y - a.y) * t, a.z + (s * b.z - a.z) * t, a.w + (s * b.w - a.w) * t});
}
Quat quat(const model::Part& p) { return {p.q[0], p.q[1], p.q[2], p.q[3]}; }
void put(model::Part* p, Quat q) { p->q[0] = q.x, p->q[1] = q.y, p->q[2] = q.z, p->q[3] = q.w; }
float share(float v) { return std::isfinite(v) ? std::min(1.f, std::max(0.f, v)) : 0.f; }
bool good(const float* q, Quat* out) {
    const Quat v{q[0], q[1], q[2], q[3]};
    const float l = std::sqrt(dot(v, v));
    if (!std::isfinite(l) || l < 0.5f || l > 2.f) return false;
    *out = unit(v);
    return true;
}

struct Playing { const model::Clip* clip; const CellClip* how; bool adds; uint32_t a, b; float t; };
model::Part sampled(const model::Body& body, const Playing& p, size_t bone) {
    const size_t n = body.bones.size();
    const model::Part& a = body.poses[p.clip->first + p.a * n + bone];
    const model::Part& b = body.poses[p.clip->first + p.b * n + bone];
    model::Part r;
    put(&r, toward(quat(a), quat(b), p.t));
    for (int i = 0; i < 3; ++i) r.at[i] = a.at[i] + (b.at[i] - a.at[i]) * p.t;
    r.scale = a.scale + (b.scale - a.scale) * p.t;
    return r;
}
}  // namespace

bool take(const Cell& c, Wish* out) {
    for (int tries = 0; tries < 64; ++tries) {
        const uint32_t before = c.turn;
        std::atomic_thread_fence(std::memory_order_acquire);
        if (before & 1) continue;
        Wish w;
        const uint32_t on = c.on;
        w.turn = before;
        memcpy(w.at, c.position, sizeof w.at), w.scale = c.scale;
        float q[4];
        memcpy(q, c.rotation, sizeof q);
        w.cut = (c.flags & 4) != 0, w.shown = c.shown, w.fire = c.fire, w.eyes = c.eyes;
        memcpy(w.clips, c.clips, sizeof w.clips), memcpy(w.turns, c.turns, sizeof w.turns);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (c.turn != before) continue;
        if (!on) return false;
        for (float v : w.at) if (!std::isfinite(v) || std::fabs(v) > 100000.f) return false;
        if (!(w.scale >= 0.05f && w.scale <= 20.f) || !good(q, &w.facing)) return false;
        w.shown = share(w.shown), w.fire = share(w.fire), w.eyes = share(w.eyes);
        *out = w;
        return true;
    }
    return false;
}

Place place(Quat q, const float at[3], float s) {
    const float x = q.x, y = q.y, z = q.z, w = q.w;
    return {{{s * (1 - 2 * (y * y + z * z)), s * 2 * (x * y - z * w), s * 2 * (x * z + y * w), at[0]},
             {s * 2 * (x * y + z * w), s * (1 - 2 * (x * x + z * z)), s * 2 * (y * z - x * w), at[1]},
             {s * 2 * (x * z - y * w), s * 2 * (y * z + x * w), s * (1 - 2 * (x * x + y * y)), at[2]}}};
}
Place joined(const Place& a, const Place& b) {
    Place o;
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c) o.m[r][c] = a.m[r][0] * b.m[0][c] + a.m[r][1] * b.m[1][c] + a.m[r][2] * b.m[2][c] + (c == 3 ? a.m[r][3] : 0.f);
    return o;
}

void stand(const model::Body& body, const Wish& wish, std::vector<Place>* places) {
    Playing play[6];
    int n = 0;
    for (const CellClip& c : wish.clips) {
        if (!(share(c.weight) > 0) || c.index >= body.clips.size()) continue;
        const model::Clip& k = body.clips[c.index];
        const float last = float(k.frames - 1);
        float at = std::isfinite(c.time) ? c.time * 30.f : 0.f;
        if (k.loops || (c.flags & 1)) { const float m = std::max(1.f, last); at = std::fmod(at, m); if (at < 0) at += m; }
        at = std::min(last, std::max(0.f, at));
        const uint32_t a = std::min(uint32_t(at), k.frames - 1);
        play[n++] = {&k, &c, k.adds || (c.flags & 2), a, std::min(a + 1, k.frames - 1), at - float(a)};
    }
    const size_t bones = body.bones.size();
    places->resize(bones);
    Quat turns[model::kBonesMost];
    for (size_t i = 0; i < bones; ++i) {
        const model::Bone& bone = body.bones[i];
        Quat q{0, 0, 0, 0};
        float at[3] = {}, scale = 0, weight = 0;
        for (int k = 0; k < n; ++k) {
            if (play[k].adds) continue;
            const model::Part p = sampled(body, play[k], i);
            const float w = share(play[k].how->weight), s = dot(quat(p), q) >= 0 ? w : -w;
            q = {q.x + s * p.q[0], q.y + s * p.q[1], q.z + s * p.q[2], q.w + s * p.q[3]};
            for (int c = 0; c < 3; ++c) at[c] += w * p.at[c];
            scale += w * p.scale, weight += w;
        }
        if (weight <= 1e-4f) {
            q = quat(bone.rest), scale = bone.rest.scale;
            memcpy(at, bone.rest.at, sizeof at);
        } else {
            q = unit(q), scale /= weight;
            for (float& v : at) v /= weight;
        }
        for (int k = 0; k < n; ++k) {
            if (!play[k].adds) continue;
            const model::Part p = sampled(body, play[k], i);
            const float w = share(play[k].how->weight);
            q = unit(mul(q, toward(Quat{}, quat(p), w)));
            for (int c = 0; c < 3; ++c) at[c] += w * p.at[c];
            scale *= 1.f + (p.scale - 1.f) * w;
        }
        const Quat parent = bone.parent < 0 ? Quat{} : turns[bone.parent];
        for (const CellTurn& t : wish.turns) {
            Quat by;
            const float w = share(t.weight);
            if (t.bone != i || !(w > 0) || !t.mode || t.mode > 3 || !good(t.q, &by)) continue;
            if (t.mode == 1) q = unit(mul(q, toward(Quat{}, by, w)));
            else if (t.mode == 2) q = unit(mul(mul(back(parent), mul(toward(Quat{}, by, w), parent)), q));
            else q = toward(q, by, w);
        }
        const Place own = place(q, at, scale);
        (*places)[i] = bone.parent < 0 ? own : joined((*places)[size_t(bone.parent)], own);
        turns[i] = mul(parent, q);
    }
}

void skins(const model::Body& body, const std::vector<Place>& places, std::vector<Place>* out) {
    out->resize(places.size());
    for (size_t i = 0; i < places.size(); ++i) {
        Place b;
        memcpy(b.m, body.bones[i].bind, sizeof b.m);
        (*out)[i] = joined(places[i], b);
    }
}
}  // namespace pose
