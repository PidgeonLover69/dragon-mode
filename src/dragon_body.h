// Dragon: what is told to the drawing part and taken from it (included by dragon.cpp alone).
#pragma once

bool g_known = false, g_mouthIs = false;
float g_long = kMean;
V3 g_mouthIn;
Neck g_neck;

bool cellMouth() { return g_mouthIs; }
void cellRead(double) {
    const Cell& c = g_theCell;
    g_mouthIs = false;
    if (c.state.load(std::memory_order_acquire) != 2) return;
    if (!g_known) {
        g_known = true;
        g_clips = Clips{};
        g_clips.count = int(std::min(32u, c.clipCount));
        for (int i = 0; i < g_clips.count; ++i)
            for (int k = 0; k < kClips; ++k)
                if (c.names[i].hash == fnv(kClipName[k])) g_clips.index[k] = i, g_clips.length[k] = std::max(0.02f, c.names[i].length);
        g_neck.read(c.boneNames, std::min(256u, c.bones));
        g_long = c.length > 1.f && c.length < 200.f ? c.length : kMean;
    }
    const uint32_t t = c.backTurn;
    std::atomic_thread_fence(std::memory_order_acquire);
    const V3 m{c.mouth[0], c.mouth[1], c.mouth[2]};
    const uint32_t ok = c.mouthOk;
    std::atomic_thread_fence(std::memory_order_acquire);
    if ((t & 1) || c.backTurn != t) return;
    g_mouthIs = ok == 1 && finite(m) && len(m - g_f.p) < 1.5f * g_f.s.L;
    if (g_mouthIs) g_mouthIn = m;
}
void mouthNow(float dt) {
    if (g_mouthIs) { g_mouth = g_mouthIn + g_f.v * dt; return; }
    const float L = g_f.s.L;
    g_mouth = g_f.p + rotate(turned(g_f.yaw, g_f.pitch, g_f.roll), V3{0, 0.20f * L, 0.25f * L} + rotate(turned(g_aim.yaw, g_aim.pitch, 0), {0, 0.22f * L, 0.07f * L}));
}
void cellTurn(bool open) {
    if (open) g_theCell.turn = g_theCell.turn | 1u;
    std::atomic_thread_fence(std::memory_order_seq_cst);
    if (!open) g_theCell.turn = g_theCell.turn + 1u;
}
void cellOff() {
    cellTurn(true);
    g_theCell.on = 0, g_theCell.mouthOk = 0;
    cellTurn(false);
    drawing::set(false);
}
void cellWrite(double, float dt) {
    Layer layers[6];
    g_play.tick(g_f, g_flame.heat, g_clips, dt, layers);
    if (!finite(g_f.p)) return;
    Cell& c = g_theCell;
    const Quat q = turned(g_f.yaw, g_f.pitch, g_f.roll);
    cellTurn(true);
    c.position[0] = g_f.p.x, c.position[1] = g_f.p.y, c.position[2] = g_f.p.z;
    c.scale = clampf(g_f.s.L / g_long, 0.05f, 20.f);
    c.rotation[0] = q.x, c.rotation[1] = q.y, c.rotation[2] = q.z, c.rotation[3] = q.w;
    c.flags = g_cut ? 4u : 0u;
    c.shown = g_shown, c.fire = std::max(0.15f, clampf(g_flame.heat, 0.f, 1.f)), c.eyes = 0.45f + 0.55f * clampf(g_flame.heat, 0.f, 1.f);
    for (int i = 0; i < 6; ++i) c.clips[i] = layers[i].clip < 0 ? CellClip{} : CellClip{uint32_t(layers[i].clip), layers[i].time, layers[i].weight, layers[i].flags};
    for (int i = 0; i < 8; ++i) {
        CellTurn t{};
        if (i < g_neck.n) {
            const Quat n = turned(g_aim.yaw * g_neck.share[i], g_aim.pitch * g_neck.share[i], 0);
            t.bone = uint32_t(g_neck.bone[i]), t.mode = 2, t.weight = 1.f, t.q[0] = n.x, t.q[1] = n.y, t.q[2] = n.z, t.q[3] = n.w;
        }
        c.turns[i] = t;
    }
    c.on = 1;
    cellTurn(false);
    drawing::set(true);
    g_cut = false;
}
std::string bodyState() { return drawing::said(); }
