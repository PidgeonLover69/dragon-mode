#include "gameside.h"
#include "../guarded.h"
#include "../log.h"
#include "host.h"
#include "slots.h"

#include <windows.h>
#include <d3d12.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace gameside {
namespace {
// ---- what is known of the game's side ------------------------------------------------------------------------------
// Slots of the console's list and device tables; the later list slots moved by two in this game's version of them.
constexpr uint32_t kBuild = 1794606036u;
constexpr uint32_t kDeviceImport = 0x6793C18u;
enum List : int { Reset = 10, Blend = 23, Table = 36, Targets = 50, Indirect = 61, MeshX = 100, Mesh = 129, ResetX = 139, ListSlots = 160 };
enum Device : int { CreateList = 12, CreateConstants = 17, CreateListX = 73, DeviceSlots = 160 };
// A view as the layers write it into the game's descriptor memory: a tag, then 62 bits and a kind.
constexpr uint32_t kViewTag = 0x45495676u, kConstant = 1, kPlaced = 2;
constexpr uint32_t kViewBytes = 32, kLooked = 16, kBlockBytes = 480;
constexpr size_t kCameraAt = 192, kViewAt = 352, kBeforeAt = 416;
constexpr uint32_t kLampBytes = 656;   // a lamp's own block: its place, how far it reaches, its view
constexpr size_t kLampAt = 400, kLampHowAt = 412, kLampViewAt = 464;

slots::Tables g_lists(ListSlots), g_devices(DeviceSlots);
template <class F> F was(slots::Tables& t, void* self, int slot) { return reinterpret_cast<F>(t.original(self, slot)); }
std::atomic<Standing> g_standing{Standing::Waiting};
std::atomic<const model::Body*> g_body{nullptr};
std::atomic<bool> g_on{false};
std::atomic<int> g_agree{0}, g_differ{0};
std::atomic<uint32_t> g_blocks{0}, g_frames{0}, g_unseen{0}, g_lamps{0}, g_asked{0}, g_again{0};

// ---- reading memory that may go away -------------------------------------------------------------------------------
bool copied(uint64_t from, void* to, size_t n) {
    if (from < 0x10000 || from >= 0x800000000000ull) return false;
    __try {
        memcpy(to, reinterpret_cast<const void*>(from), n);
        return true;
    } __except (guarded::fault(GetExceptionInformation())) {
        return false;
    }
}
struct View { uint32_t kind = 0; uint64_t address = 0; uint32_t size = 0; };
bool viewAt(uint64_t handle, View* v) {
    uint32_t w[3];
    if (!copied(handle, w, sizeof w) || w[0] != kViewTag) return false;
    const uint64_t bits = uint64_t(w[2] & 0x3FFFFFFFu) << 32 | w[1];
    v->kind = w[2] >> 30;
    if (v->kind == kConstant) {
        const uint32_t code = uint32_t(bits >> 47);
        v->address = bits & ((1ull << 47) - 1), v->size = code >> 14 ? (code & 0x3FFF) << 8 : code;
    } else if (v->kind == kPlaced) {
        v->address = bits & ((1ull << 40) - 1);
    }
    return true;
}

// ---- the camera's block ----------------------------------------------------------------------------------------------
struct Block { float camera[3], view[4][4], before[4][4]; };
struct Lamp { Block from; float how[4]; };
bool blockAt(uint64_t at, Block* b) {
    uint8_t raw[kBlockBytes];
    if (!copied(at, raw, sizeof raw)) return false;
    memcpy(b->camera, raw + kCameraAt, sizeof b->camera), memcpy(b->view, raw + kViewAt, sizeof b->view), memcpy(b->before, raw + kBeforeAt, sizeof b->before);
    for (float v : b->camera) if (!std::isfinite(v) || std::fabs(v) >= 100000.f) return false;
    for (int r = 0; r < 4; ++r) {
        bool any = false;
        for (int c = 0; c < 4; ++c) {
            if (!std::isfinite(b->view[r][c]) || !std::isfinite(b->before[r][c])) return false;
            any = any || b->view[r][c] != 0;
        }
        if (r < 3 && !any) return false;
    }
    return true;
}
bool lampAt(uint64_t at, Lamp* l) {
    uint8_t raw[kLampBytes];
    if (!copied(at, raw, sizeof raw)) return false;
    memcpy(l->from.camera, raw + kLampAt, 12), memcpy(l->how, raw + kLampHowAt, 16), memcpy(l->from.view, raw + kLampViewAt, 64);
    for (float& v : l->from.camera) { if (!std::isfinite(v)) return false; v = -v; }
    for (float v : l->how) if (!std::isfinite(v)) return false;
    for (int r = 0; r < 4; ++r) {
        bool any = false;
        for (float v : l->from.view[r]) { if (!std::isfinite(v)) return false; any = any || v != 0; }
        if (r < 3 && !any) return false;
    }
    memcpy(l->from.before, l->from.view, sizeof l->from.view);
    return l->how[0] >= 0.001f && l->how[0] < 10.f;
}
bool inView(const float m[4][4], const float p[3], float radius) {
    float c[4], len[4];
    for (int k = 0; k < 4; ++k) c[k] = m[0][k] * p[0] + m[1][k] * p[1] + m[2][k] * p[2] + m[3][k], len[k] = std::sqrt(m[0][k] * m[0][k] + m[1][k] * m[1][k] + m[2][k] * m[2][k]);
    const float w = c[3] + radius * len[3];
    return std::fabs(c[0]) <= w + radius * len[0] && std::fabs(c[1]) <= w + radius * len[1];
}

// ---- the dragon of a frame -------------------------------------------------------------------------------------------
struct Posed { pose::Wish wish; std::vector<pose::Place> skins; };
struct Stage {
    SRWLOCK lock = SRWLOCK_INIT;
    struct Asked { double when = -1; uint32_t number = 0; Block block{}; } asked[4];   // the newest pictures
    unsigned next = 0;
    bool still = false;
    bool has = false, hasLast = false;
    Posed now, last;
    std::vector<pose::Place> places, a, b;
    uint32_t turn = 0;
    ULONGLONG since = 0;
} g_stage;

double clockMs() {
    static const double each = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1000.0 / double(f.QuadPart); }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return double(t.QuadPart) * each;
}
// Was this picture asked for already, by another list of the same frame? The camera's numbers differ from frame to frame, by the
// small shift of the picture at least; it takes eight frames or more until one comes back, and only the newest four are kept.
// Should they ever stay the same, the time tells one frame from the next.
Stage::Asked* askedIn(Stage& s, const Block& b, double now) {
    const Stage::Asked& newest = s.asked[(s.next - 1) & 3];
    for (Stage::Asked& a : s.asked)
        if (a.when >= 0 && !memcmp(&a.block, &b, sizeof b)) {
            if (now - a.when < (s.still && &a == &newest ? 6.0 : 150.0)) return &a;
        }
    s.still = newest.when >= 0 && !memcmp(&newest.block, &b, sizeof b);
    return nullptr;
}
bool posed(Stage& s, const model::Body& body) {
    const uint32_t turn = g_theCell.turn;
    const ULONGLONG now = GetTickCount64();
    if (turn != s.turn) s.turn = turn, s.since = now;
    if (!g_theCell.on || now - s.since > 5000) return s.has = s.hasLast = false;
    if (s.has && s.now.wish.turn == turn) return true;
    pose::Wish w;
    if (!pose::take(g_theCell, &w)) return s.has;
    s.now.wish = w;
    pose::stand(body, w, &s.places);
    pose::skins(body, s.places, &s.now.skins);
    if (body.mouth >= 0) {   // told back: where the fire comes from
        const pose::Place m = pose::joined(pose::place(w.facing, w.at, w.scale), s.places[size_t(body.mouth)]);
        g_theCell.backTurn = g_theCell.backTurn | 1u;
        std::atomic_thread_fence(std::memory_order_seq_cst);
        for (int i = 0; i < 3; ++i) g_theCell.mouth[i] = m.m[i][3];
        g_theCell.mouthOk = 1;
        std::atomic_thread_fence(std::memory_order_seq_cst);
        g_theCell.backTurn = g_theCell.backTurn + 1u;
    }
    return s.has = true;
}
void carried(const pose::Wish& w, const float camera[3], const std::vector<pose::Place>& skins, std::vector<pose::Place>* out) {
    const float at[3] = {w.at[0] + camera[0], w.at[1] + camera[1], w.at[2] + camera[2]};
    const pose::Place whole = pose::place(w.facing, at, w.scale);
    out->resize(skins.size());
    for (size_t i = 0; i < skins.size(); ++i) (*out)[i] = pose::joined(whole, skins[i]);
}
void rowsOf(const model::Body& body, const pose::Wish& w, const Block& b, float phase, float out[host::kRows][4]) {
    memcpy(out[0], b.view, sizeof b.view), memcpy(out[4], b.before, sizeof b.before);
    out[8][0] = out[8][1] = 1, out[8][2] = phase, out[8][3] = 0;
    out[9][0] = 0, out[9][1] = w.shown, out[9][2] = out[9][3] = 0;
    for (size_t i = 0; i < model::kMaterials; ++i) {
        const model::Material& m = body.materials[i];
        float(*r)[4] = out + 10 + 4 * i;
        memcpy(r[0], m.colour, 16), memcpy(r[1], m.glow, 12);
        r[1][3] = i == 2 ? w.eyes : w.fire;
        r[2][0] = m.normal, r[2][1] = m.rough, r[2][2] = m.metal, r[2][3] = m.twoSided ? 1.f : 0.f;
        for (int k = 0; k < 4; ++k) r[3][k] = m.maps[k] >= 0 ? 1.f : 0.f;
    }
}

uint32_t made(const model::Body& body, const Block& block, host::Kind kind, const float* how = nullptr) {
    const bool surface = kind == host::Kind::Surface;
    Stage& s = g_stage;
    AcquireSRWLockExclusive(&s.lock);
    uint32_t number = 0;
    // One order for the picture of a frame. A later list with the same view gets the same one: it counts once, wherever it is drawn first.
    const double now = surface ? clockMs() : 0;
    if (Stage::Asked* const earlier = surface ? askedIn(s, block, now) : nullptr) {
        number = earlier->number;
        g_again.fetch_add(1, std::memory_order_relaxed);
    } else if (posed(s, body)) {
        const pose::Wish& w = s.now.wish;
        host::Shot shot;
        shot.kind = kind;
        const float at[3] = {w.at[0] + block.camera[0], w.at[1] + block.camera[1], w.at[2] + block.camera[2]};
        const pose::Place whole = pose::place(w.facing, at, w.scale);
        float middle[3];
        for (int r = 0; r < 3; ++r) middle[r] = whole.m[r][0] * body.middle[0] + whole.m[r][1] * body.middle[1] + whole.m[r][2] * body.middle[2] + whole.m[r][3];
        const float radius = body.radius * w.scale, away = std::sqrt(middle[0] * middle[0] + middle[1] * middle[1] + middle[2] * middle[2]);
        shot.lod = std::min(body.lods, away < 6 * radius ? 0u : away < 16 * radius ? 1u : away < 45 * radius ? 2u : 3u);
        if (!surface) shot.lod = std::min(body.lods, std::max(1u, shot.lod));
        const bool seen = inView(block.view, middle, radius * 1.6f) && (!how || (away - radius) * how[0] < 1.f);
        if (seen && (surface || w.shown > 0.5f)) {
            carried(w, block.camera, s.now.skins, &s.a);
            if (surface) {
                const Posed& then = s.hasLast && !w.cut ? s.last : s.now;
                carried(then.wish, block.camera, then.skins, &s.b);
                shot.then = &s.b;
            }
            shot.now = &s.a;
            rowsOf(body, w, block, float(s.next & 63), shot.rows);
            if (how) memcpy(shot.rows[8], how, 16);
            number = host::offer(shot);
        } else if (surface) {
            g_unseen.fetch_add(1, std::memory_order_relaxed);
        }
        if (surface) {
            s.last = s.now, s.hasLast = true;
            Stage::Asked& a = s.asked[s.next++ & 3];
            a.when = now, a.number = number, a.block = block;
            g_asked.fetch_add(1, std::memory_order_relaxed);
        }
    }
    ReleaseSRWLockExclusive(&s.lock);
    return number;
}

// ---- a list of the game ----------------------------------------------------------------------------------------------
std::atomic<uint32_t> g_era{1};
struct State {
    uint32_t era = 0;           // which dragon saw this list begin: without that its state is not known
    uint32_t targets = 0;
    bool depth = false;
    uint64_t tables[32] = {};
    uint64_t done[8] = {};      // blocks already answered under these targets
    int doneCount = 0, tries = 0;
    uint64_t lamps[8] = {};     // lamps already answered
    int lampCount = 0, lampTries = 0, lampRepeats = 0;
    uint32_t lampNumber = 0;
    uint64_t lamp = 0;
    uint32_t number = 0;        // the marker still repeated
    uint64_t block = 0;         // and the view it belongs to
    int repeats = 0;
    float blend[4] = {1, 1, 1, 1};
    void begin() { *this = State{}, era = g_era.load(std::memory_order_relaxed); }
    void newTargets() { doneCount = tries = repeats = lampCount = lampTries = lampRepeats = 0, number = lampNumber = 0; }
};
SRWLOCK g_stateLock = SRWLOCK_INIT;
std::unordered_map<void*, State*> g_states;
struct Near { void* list = nullptr; State* state = nullptr; };
thread_local Near t_near[4];
thread_local unsigned t_next = 0;
State* stateOf(void* list) {
    for (Near& n : t_near) if (n.list == list) return n.state;
    AcquireSRWLockExclusive(&g_stateLock);
    State*& slot = g_states[list];
    if (!slot) slot = new State;
    State* const s = slot;
    ReleaseSRWLockExclusive(&g_stateLock);
    t_near[t_next++ & 3] = {list, s};
    return s;
}
bool active() { return g_on.load(std::memory_order_relaxed); }

using BlendF = void (*)(void*, const float*);
void send(void* list, const State& s, uint32_t number) {
    float mark[4];
    if (!host::marker(number, mark)) return;
    const BlendF set = was<BlendF>(g_lists, list, Blend);
    set(list, mark);
    set(list, s.blend);
}
uint64_t constantsOf(const State& s, uint32_t bytes) {
    for (int i = 31; i >= 0; --i) {
        if (!s.tables[i]) continue;
        View v;
        for (uint32_t k = 0; k < kLooked; ++k)
            if (viewAt(s.tables[i] + uint64_t(kViewBytes) * k, &v) && v.kind == kConstant && v.size == bytes) return v.address;
    }
    return 0;
}
// The camera of a draw, or the sun's view of a shadow map: the first block of its size in table 1. Table 2 has it too, but not for every draw, and behind the end of
// a table lie leftovers of earlier frames and of other cameras, which look just the same.
uint64_t cameraOf(const State& s) {
    View v;
    for (uint32_t k = 0; s.tables[1] && k < kLooked; ++k)
        if (viewAt(s.tables[1] + uint64_t(kViewBytes) * k, &v) && v.kind == kConstant && v.size == kBlockBytes) return v.address;
    return 0;
}
void afterLamp(void* list, State& s, const model::Body& body) {
    if (!s.lampRepeats && (s.lampTries >= 24 || s.lampCount >= 8)) return;
    const uint64_t at = constantsOf(s, kLampBytes);
    if (!at) { ++s.lampTries; return; }
    if (s.lampRepeats > 0) {
        if (at == s.lamp) { --s.lampRepeats, send(list, s, s.lampNumber); return; }
        s.lampRepeats = 0;
    }
    for (int i = 0; i < s.lampCount; ++i) if (s.lamps[i] == at) return;
    Lamp l;
    if (!lampAt(at, &l)) { ++s.lampTries; return; }
    if (s.lampCount >= 8) return;
    s.lamps[s.lampCount++] = at, s.lamp = at;
    g_lamps.fetch_add(1, std::memory_order_relaxed);
    if (const uint32_t number = made(body, l.from, host::Kind::Lamp, l.how)) s.lampNumber = number, s.lampRepeats = 3, send(list, s, number);
}
void afterDraw(void* list) {
    if (!active()) return;
    const model::Body* body = g_body.load(std::memory_order_acquire);
    if (!body) return;
    State& s = *stateOf(list);
    if (s.era != g_era.load(std::memory_order_relaxed)) return;
    const bool surface = s.targets == 6 && s.depth, shadow = s.targets == 0 && s.depth;
    if (!surface && !shadow) return;
    if (shadow) afterLamp(list, s, *body);
    if (!s.repeats && (s.tries >= 24 || s.doneCount >= 8 || (surface && s.doneCount))) return;
    const uint64_t at = cameraOf(s);
    if (!at) { ++s.tries; return; }
    if (s.repeats > 0) {   // the first draws may have drawn nothing on the card: the marker comes again, behind the same view only
        if (at == s.block) { --s.repeats, send(list, s, s.number); return; }
        s.repeats = 0;
    }
    if (surface && s.doneCount) return;
    for (int i = 0; i < s.doneCount; ++i) if (s.done[i] == at) return;
    Block b;
    if (!blockAt(at, &b)) { ++s.tries; return; }
    if (s.doneCount < 8) s.done[s.doneCount++] = at;
    else return;
    s.block = at;
    g_blocks.fetch_add(1, std::memory_order_relaxed);
    if (surface) g_frames.fetch_add(1, std::memory_order_relaxed);
    const uint32_t number = made(*body, b, surface ? host::Kind::Surface : host::Kind::Sun);
    if (!number) return;
    s.number = number, s.repeats = 3;
    send(list, s, number);
}

// ---- the methods watched -----------------------------------------------------------------------------------------------
long onReset(void* l, void* a, void* p) {
    const long hr = was<decltype(&onReset)>(g_lists, l, Reset)(l, a, p);
    if (active()) stateOf(l)->begin();
    return hr;
}
long onResetX(void* l, void* a, void* p, uint32_t f) {
    const long hr = was<decltype(&onResetX)>(g_lists, l, ResetX)(l, a, p, f);
    if (active()) stateOf(l)->begin();
    return hr;
}
void onBlend(void* l, const float* f) {
    was<BlendF>(g_lists, l, Blend)(l, f);
    if (!active()) return;
    State& s = *stateOf(l);
    for (int i = 0; i < 4; ++i) s.blend[i] = f ? f[i] : 1.f;
}
void onTable(void* l, uint32_t i, uint64_t handle) {
    was<decltype(&onTable)>(g_lists, l, Table)(l, i, handle);
    if (active() && i < 32) stateOf(l)->tables[i] = handle;
}
void onTargets(void* l, uint32_t n, const uint64_t* rtv, int range, const uint64_t* dsv) {
    was<decltype(&onTargets)>(g_lists, l, Targets)(l, n, rtv, range, dsv);
    if (!active()) return;
    State& s = *stateOf(l);
    s.targets = n, s.depth = dsv && *dsv;
    s.newTargets();
}
void onMesh(void* l, uint32_t x, uint32_t y, uint32_t z) {
    was<decltype(&onMesh)>(g_lists, l, Mesh)(l, x, y, z);
    if (x) afterDraw(l);
}
void onMeshX(void* l, uint32_t x, uint64_t f, uint64_t i, uint64_t p) {
    was<decltype(&onMeshX)>(g_lists, l, MeshX)(l, x, f, i, p);
    if (x) afterDraw(l);
}
void onIndirect(void* l, void* sig, uint32_t n, void* args, uint64_t at, void* count, uint64_t countAt) {
    was<decltype(&onIndirect)>(g_lists, l, Indirect)(l, sig, n, args, at, count, countAt);
    afterDraw(l);
}
const slots::Hook kListHooks[] = {{Reset, (void*)&onReset}, {ResetX, (void*)&onResetX}, {Blend, (void*)&onBlend}, {Table, (void*)&onTable}, {Targets, (void*)&onTargets},
                                  {Mesh, (void*)&onMesh}, {MeshX, (void*)&onMeshX}, {Indirect, (void*)&onIndirect}};

long onCreateList(void* d, uint32_t node, uint32_t type, void* a, void* p, const void* iid, void** out) {
    const long hr = was<decltype(&onCreateList)>(g_devices, d, CreateList)(d, node, type, a, p, iid, out);
    if (hr >= 0 && out && *out && type == 0) { g_lists.take(*out, kListHooks, int(std::size(kListHooks))); if (active()) stateOf(*out)->begin(); }
    return hr;
}
void onCreateConstants(void* d, const uint64_t* desc, uint64_t handle) {
    was<decltype(&onCreateConstants)>(g_devices, d, CreateConstants)(d, desc, handle);
    if (g_agree.load(std::memory_order_relaxed) >= 64 || !desc || !handle) return;   // the record is read back, to know it is written as expected
    uint64_t words[2];
    if (!copied(reinterpret_cast<uint64_t>(desc), words, sizeof words)) return;
    const uint32_t size = uint32_t(words[1]);
    if (!words[0] || words[0] >> 47 || !size || size >= 1u << 14) return;
    View v;
    const bool same = viewAt(handle, &v) && v.kind == kConstant && v.address == words[0] && v.size == size;
    (same ? g_agree : g_differ).fetch_add(1, std::memory_order_relaxed);
}
long onCreateListX(void* d, const uint32_t* desc, void* a, void* p, const void* iid, void** out) {
    const long hr = was<decltype(&onCreateListX)>(g_devices, d, CreateListX)(d, desc, a, p, iid, out);
    if (hr >= 0 && out && *out && desc && *desc == 0) { g_lists.take(*out, kListHooks, int(std::size(kListHooks))); if (active()) stateOf(*out)->begin(); }
    return hr;
}
const slots::Hook kDeviceHooks[] = {{CreateList, (void*)&onCreateList}, {CreateListX, (void*)&onCreateListX}, {CreateConstants, (void*)&onCreateConstants}};

using CreateDeviceF = long (*)(void*, void*, const void*, void**);
CreateDeviceF g_createDevice = nullptr;
void** g_slot = nullptr;
long onCreateDevice(void* adapter, void* params, const void* iid, void** out) {
    const long hr = g_createDevice(adapter, params, iid, out);
    if (hr >= 0 && out && *out) adopt(*out);
    return hr;
}
}  // namespace

void adopt(void* device) {
    if (g_devices.take(device, kDeviceHooks, int(std::size(kDeviceHooks)))) g_standing = Standing::Watching;
}
void watch(uint8_t* image, uint32_t build) {
    if (g_createDevice || g_standing != Standing::Waiting) return;
    if (!image || build != kBuild) { g_standing = Standing::Unknown; return; }
    void** const slot = reinterpret_cast<void**>(image + kDeviceImport);
    uint64_t to = 0;
    if (!copied(reinterpret_cast<uint64_t>(slot), &to, 8)) { g_standing = Standing::Unknown; return; }
    HMODULE in = nullptr;   // filled by the layer, whose code is in the program itself
    if (!to || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(to), &in)) return;
    if (reinterpret_cast<uint8_t*>(in) == image) { g_standing = Standing::Unknown; return; }
    g_createDevice = reinterpret_cast<CreateDeviceF>(to), g_slot = slot;
    slots::write(slot, reinterpret_cast<void*>(&onCreateDevice));
    logf("drawing: waiting for the game's graphics device");
}
// The game made its device before this mod was loaded, or another mod took the call over later. The console has one device
// per program and so does the layer: asking again gives the same one and makes nothing. Only for a layer in the program itself.
void lookForDevice() {
    if (g_standing != Standing::Waiting) return;
    HMODULE in = nullptr;
    void *device = nullptr, *again = nullptr, *allocator = nullptr, *list = nullptr;
    const bool known = g_createDevice && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(g_createDevice), &in) &&
                       (in == GetModuleHandleW(nullptr) || GetProcAddress(in, "TableOwn"));   // the layer's own, or that of a mod with the same rule, which leads on to it
    if (known) {
        alignas(16) uint32_t params[64] = {0x00020004};   // the version of the interface; the layer reads no more
        const auto release = [](void* o) { if (o) (*reinterpret_cast<unsigned long (***)(void*)>(o))[2](o); };
        const bool one = g_createDevice(nullptr, params, &__uuidof(ID3D12Device), &device) >= 0 && device && g_createDevice(nullptr, params, &__uuidof(ID3D12Device), &again) >= 0 && again == device;
        if (one) {
            adopt(device);
            // The game's lists are older too. They share one table, and an empty list leads to it.
            void** const table = *static_cast<void***>(device);
            const auto makeAllocator = reinterpret_cast<long (*)(void*, uint32_t, const void*, void**)>(table[9]);
            const auto makeList = reinterpret_cast<decltype(&onCreateList)>(table[CreateList]);
            if (makeAllocator(device, 0, &__uuidof(ID3D12CommandAllocator), &allocator) >= 0 && allocator && makeList(device, 0, 0, allocator, nullptr, &__uuidof(ID3D12GraphicsCommandList), &list) >= 0 && list)
                (*reinterpret_cast<long (***)(void*)>(list))[9](list);   // closed
        }
        release(list), release(allocator), release(again), release(device);
    }
    void* const now = g_slot ? *reinterpret_cast<void**>(g_slot) : nullptr;
    logf("drawing: the game's device was made before this mod could see it (%s). Asked for again: %s", !g_createDevice ? "its call was never found" : now == reinterpret_cast<void*>(&onCreateDevice) ? "loaded late" : "the call was taken over by another mod or the layer",
         !known ? "not possible here" : g_standing != Standing::Watching ? "not found" : list ? "found, with its lists" : "found, without its lists");
    if (g_standing != Standing::Watching || !list) g_standing = Standing::Late;
}
Standing standing() { return g_standing; }
bool understood() { return g_agree >= 16 && g_differ == 0; }
void show(const model::Body* body) { g_body.store(body, std::memory_order_release); }
void set(bool on) {
    if (on && !g_on.load(std::memory_order_relaxed)) ++g_era;
    g_on.store(on, std::memory_order_release);
}
std::string report() {
    char text[300];
    snprintf(text, sizeof text, "pictures asked %u, again %u, views as expected %d, other %d, camera blocks %u, lamps %u, lists %u, out of the picture %u", g_asked.load(), g_again.load(), g_agree.load(), g_differ.load(), g_blocks.load(), g_lamps.load(), g_frames.load(), g_unseen.load());
    return text;
}
}  // namespace gameside
