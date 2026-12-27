#include "host.h"
#include "../log.h"
#include "slots.h"

#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_map>

#include "depth_vertex.h"
#include "lamp_pixel.h"
#include "lamp_vertex.h"
#include "surface_pixel.h"
#include "surface_vertex.h"

using Microsoft::WRL::ComPtr;

namespace host {
namespace {
constexpr float kMarkA = 48611.25f, kMarkB = -7043.5f;
constexpr uint32_t kSlots = 512, kFrameBytes = 512, kPlacesBytes = 48 * uint32_t(model::kBonesMost), kSlotBytes = kFrameBytes + 2 * kPlacesBytes;
constexpr uint32_t kViews = 16, kStencil = 0x40;
constexpr DXGI_FORMAT kVelocity = DXGI_FORMAT_R16G16_FLOAT;
static_assert(kRows * 16 <= kFrameBytes && kSlotBytes % 256 == 0, "a slot holds its rows");

// ---- slots of the PC tables ---------------------------------------------------------------------------------------
enum List : int { Reset = 10, ClearState = 11, DrawInstanced = 12, DrawIndexed = 13, Topology = 20, Viewports = 21, Blend = 23, Stencil = 24, Pipeline = 25, Bundle = 27, Heaps = 28,
                  RootC = 29, RootG = 30, TableC = 31, TableG = 32, ConstC = 33, ConstG = 34, ConstsC = 35, ConstsG = 36, CbvC = 37, CbvG = 38, SrvC = 39, SrvG = 40, UavC = 41, UavG = 42,
                  Indices = 43, Targets = 46, Indirect = 59, Pipeline1 = 75, Mesh = 79, ListSlots = 80 };
enum Device : int { CreateList = 12, CreateRtv = 20, CreateDsv = 21, CreateSignature = 41, CreateList1 = 51, DeviceSlots = 52 };
// Closed lists share one table. With a real driver an open list has a table of its own inside the list, with other functions;
// it stays the same until the list is closed. So the shared table is watched for resets, and at a reset the list's own table is
// taken, only while a dragon is there. The software renderer has the shared table alone. slots.h says how that goes together
// with other mods.
slots::Tables g_lists(ListSlots);
template <class F> slots::Next<F> wasOf(void* list, int slot) { return slots::next<F>(g_lists, list, slot); }
slots::Tables g_devices(DeviceSlots);
template <class F> F was(const slots::Tables& t, void* self, int slot) { return reinterpret_cast<F>(t.original(self, slot)); }

// ---- targets by handle ---------------------------------------------------------------------------------------------
struct Target { DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN; uint32_t width = 0, height = 0; };
SRWLOCK g_viewLock = SRWLOCK_INIT;
std::unordered_map<SIZE_T, Target> g_views;
std::unordered_map<void*, bool> g_compute;   // command signatures that end in a dispatch
void note(SIZE_T handle, const Target& t) {
    AcquireSRWLockExclusive(&g_viewLock);
    g_views[handle] = t;
    ReleaseSRWLockExclusive(&g_viewLock);
}
Target target(SIZE_T handle) {
    Target t;
    AcquireSRWLockShared(&g_viewLock);
    const auto it = g_views.find(handle);
    if (it != g_views.end()) t = it->second;
    ReleaseSRWLockShared(&g_viewLock);
    return t;
}

// ---- what a list has set --------------------------------------------------------------------------------------------
struct Argument { uint8_t kind = 0; uint8_t block = 0; uint64_t value = 0; };   // 1 table, 2 constants view, 3 shader view, 4 unordered view, 5 constants
struct Side {
    ID3D12RootSignature* root = nullptr;
    Argument args[64];
    uint32_t words[8][64];
    uint64_t have[8];
    uint8_t blocks = 0;
    uint8_t top = 0;
    void clear() {
        for (int i = 0; i < top; ++i) args[i] = Argument{};
        blocks = 0, top = 0;
    }
};
std::atomic<uint32_t> g_epoch{0};   // goes up whenever the following begins: a list from before may have been changed unseen
struct State {
    bool good = false, drew = false;
    Side side[2];   // 0 graphics, 1 compute
    ID3D12DescriptorHeap *heaps[2] = {}, *lastHeaps[2] = {};   // 0 views, 1 samplers; last: also the one that a later call left out
    uint32_t epoch = 0;
    ID3D12PipelineState* pipeline = nullptr;
    ID3D12StateObject* object = nullptr;
    D3D12_PRIMITIVE_TOPOLOGY topology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
    bool hasIndices = false;
    D3D12_INDEX_BUFFER_VIEW indices{};
    uint32_t stencil = 0;
    D3D12_VIEWPORT view{};
    uint32_t targets = 0;
    Target target[8], depth;
    // Other heaps leave every table undefined until it is set again; an old one put back under them can fell the driver.
    void take(ID3D12DescriptorHeap* views, ID3D12DescriptorHeap* samplers) {
        if (views == heaps[0] && samplers == heaps[1]) return;
        heaps[0] = views, heaps[1] = samplers;
        if (views) lastHeaps[0] = views;
        if (samplers) lastHeaps[1] = samplers;
        for (Side& d : side) for (int i = 0; i < d.top; ++i) if (d.args[i].kind == 1) d.args[i] = Argument{};
    }
    void begin(bool follow, ID3D12PipelineState* p) {
        epoch = g_epoch.load(std::memory_order_acquire), good = follow, drew = false;
        side[0].clear(), side[1].clear();
        side[0].root = side[1].root = nullptr;
        heaps[0] = heaps[1] = lastHeaps[0] = lastHeaps[1] = nullptr, pipeline = p, object = nullptr;
        topology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED, hasIndices = false, stencil = 0, view = {}, targets = 0, depth = Target{};
    }
};
std::atomic<bool> g_track{false}, g_scout{false}, g_wanted{false};
std::atomic<uint32_t> g_calls[4];   // for the log: lists that cannot be followed, targets, targets on a followed list, lists begun
SRWLOCK g_stateLock = SRWLOCK_INIT;
std::unordered_map<void*, State*> g_states;
struct Near { void* list = nullptr; State* state = nullptr; };
thread_local Near t_near[4];
thread_local unsigned t_next = 0;
State* find(void* list, bool make = false) {
    for (Near& n : t_near) if (n.list == list) return n.state;
    State* s = nullptr;
    AcquireSRWLockShared(&g_stateLock);
    const auto it = g_states.find(list);
    if (it != g_states.end()) s = it->second;
    ReleaseSRWLockShared(&g_stateLock);
    if (!s && make) {
        AcquireSRWLockExclusive(&g_stateLock);
        State*& slot = g_states[list];
        if (!slot) slot = new State;
        s = slot;
        ReleaseSRWLockExclusive(&g_stateLock);
    }
    if (s) t_near[t_next++ & 3] = {list, s};
    return s;
}
extern const slots::Hook kListHooks[];
extern const int kListHookCount;
State* follow(void* list) {
    if (!g_track.load(std::memory_order_relaxed)) return nullptr;
    State* s = find(list);
    return s && s->good && s->epoch == g_epoch.load(std::memory_order_acquire) ? s : nullptr;
}
void following(bool on) {
    if (on && !g_track.load(std::memory_order_acquire)) g_epoch.fetch_add(1, std::memory_order_acq_rel);
    g_track.store(on, std::memory_order_release);
}
void begun(void* list, ID3D12PipelineState* p, bool made = false) {
    const bool on = g_track.load(std::memory_order_relaxed);
    if (on) ++g_calls[3];
    State* s = find(list, on);
    if (!s) return;
    const bool follows = on && g_lists.take(list, kListHooks, kListHookCount, made);
    if (on && !follows) ++g_calls[0];
    s->begin(follows, p);
}

// ---- the card -------------------------------------------------------------------------------------------------------
struct Key {
    Kind kind; DXGI_FORMAT targets[6]; DXGI_FORMAT depth;
    bool operator==(const Key& o) const { return kind == o.kind && depth == o.depth && !memcmp(targets, o.targets, sizeof targets); }
};
struct Program { Key key; std::atomic<int> state{0}; ComPtr<ID3D12PipelineState> made; };   // 0 asked, 1 made, -1 refused
struct Order { std::atomic<uint32_t> number{0}; std::atomic<bool> taken{false}; Kind kind = Kind::Surface; uint32_t lod = 0; };
ComPtr<ID3D12Device> g_device;
std::atomic<bool> g_seen{false}, g_ready{false}, g_foundLate{false};
struct Card {
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12DescriptorHeap> views;
    ComPtr<ID3D12Resource> vertices, indices, ring;
    std::vector<ComPtr<ID3D12Resource>> pictures;
    std::vector<model::Draw> draws;
    uint32_t indexBytes = 0;
    uint8_t* mapped = nullptr;
    ComPtr<ID3D12QueryHeap> clocks;
    ComPtr<ID3D12Resource> times;
    uint64_t* ticks = nullptr;
    double tick = 0;
} g_card;
Order g_orders[kSlots];
std::atomic<uint32_t> g_number{0};
constexpr int kPrograms = 24;
Program g_programs[kPrograms];
std::atomic<int> g_programCount{0};
std::mutex g_programLock;
std::atomic<uint32_t> g_drawn[3], g_noProgram{0}, g_noState{0}, g_why[6], g_markers{0}, g_noTargets{0}, g_late{0};
std::atomic<bool> g_timing{false};
std::atomic<uint32_t> g_clock{0};
std::atomic<uint8_t> g_clockKind[64];

Program* program(const Key& key) {
    const auto look = [&](int n) -> Program* { for (int i = 0; i < n; ++i) if (g_programs[i].key == key) return &g_programs[i]; return nullptr; };
    if (Program* p = look(g_programCount.load(std::memory_order_acquire))) return p;
    std::lock_guard<std::mutex> hold(g_programLock);
    const int n = g_programCount.load(std::memory_order_relaxed);
    if (Program* p = look(n)) return p;
    if (n >= kPrograms) return nullptr;
    g_programs[n].key = key;
    g_programCount.store(n + 1, std::memory_order_release);
    return &g_programs[n];
}

bool keyOf(const State& s, Kind kind, Key* key, bool early = false) {
    *key = Key{};
    key->kind = kind, key->depth = s.depth.format;
    if (kind == Kind::Surface) {
        if (s.targets != 6 || s.depth.format != DXGI_FORMAT_D32_FLOAT_S8X24_UINT || s.target[4].format != kVelocity) return false;
        for (int i = 0; i < 6; ++i) {
            if (s.target[i].format == DXGI_FORMAT_UNKNOWN || (i < 4 && s.target[i].width != s.target[0].width)) return false;
            key->targets[i] = s.target[i].format;
        }
        return early || (s.view.Width >= 64 && s.view.Height >= 64);
    }
    if (kind == Kind::Lamp) return s.targets == 0 && s.depth.width == s.depth.height && s.depth.width >= 128 && s.depth.width <= 1024 && (key->depth == DXGI_FORMAT_D16_UNORM || key->depth == DXGI_FORMAT_D32_FLOAT);
    return s.targets == 0 && s.depth.width >= 1024 && s.depth.height == 4 * s.depth.width && (key->depth == DXGI_FORMAT_D16_UNORM || key->depth == DXGI_FORMAT_D32_FLOAT);
}

void setBack(ID3D12GraphicsCommandList* l, const Side& s, bool compute) {
    using Table = void(STDMETHODCALLTYPE*)(void*, UINT, D3D12_GPU_DESCRIPTOR_HANDLE);
    using View = void(STDMETHODCALLTYPE*)(void*, UINT, D3D12_GPU_VIRTUAL_ADDRESS);
    using Words = void(STDMETHODCALLTYPE*)(void*, UINT, UINT, const void*, UINT);
    using Root = void(STDMETHODCALLTYPE*)(void*, ID3D12RootSignature*);
    if (!s.root) return;
    wasOf<Root>(l, compute ? RootC : RootG)(l, s.root);
    for (UINT i = 0; i < s.top; ++i) {
        const Argument& a = s.args[i];
        switch (a.kind) {
            case 1: wasOf<Table>(l, compute ? TableC : TableG)(l, i, D3D12_GPU_DESCRIPTOR_HANDLE{a.value}); break;
            case 2: wasOf<View>(l, compute ? CbvC : CbvG)(l, i, a.value); break;
            case 3: wasOf<View>(l, compute ? SrvC : SrvG)(l, i, a.value); break;
            case 4: wasOf<View>(l, compute ? UavC : UavG)(l, i, a.value); break;
            case 5: {
                const uint64_t have = s.have[a.block];
                for (UINT from = 0; from < 64;) {
                    if (!(have >> from & 1)) { ++from; continue; }
                    UINT to = from;
                    while (to < 64 && (have >> to & 1)) ++to;
                    wasOf<Words>(l, compute ? ConstsC : ConstsG)(l, i, to - from, s.words[a.block] + from, from);
                    from = to;
                }
                break;
            }
            default: break;
        }
    }
}

void paint(ID3D12GraphicsCommandList* l, State& s, Order& o, uint32_t slot, ID3D12PipelineState* pso) {
    using HeapsF = void(STDMETHODCALLTYPE*)(void*, UINT, ID3D12DescriptorHeap* const*);
    using RootF = void(STDMETHODCALLTYPE*)(void*, ID3D12RootSignature*);
    using PipelineF = void(STDMETHODCALLTYPE*)(void*, ID3D12PipelineState*);
    using ObjectF = void(STDMETHODCALLTYPE*)(void*, ID3D12StateObject*);
    using ViewF = void(STDMETHODCALLTYPE*)(void*, UINT, D3D12_GPU_VIRTUAL_ADDRESS);
    using TableF = void(STDMETHODCALLTYPE*)(void*, UINT, D3D12_GPU_DESCRIPTOR_HANDLE);
    using WordF = void(STDMETHODCALLTYPE*)(void*, UINT, UINT, UINT);
    using TopologyF = void(STDMETHODCALLTYPE*)(void*, D3D12_PRIMITIVE_TOPOLOGY);
    using IndicesF = void(STDMETHODCALLTYPE*)(void*, const D3D12_INDEX_BUFFER_VIEW*);
    using StencilF = void(STDMETHODCALLTYPE*)(void*, UINT);
    using DrawF = void(STDMETHODCALLTYPE*)(void*, UINT, UINT, UINT, INT, UINT);
    const Card& c = g_card;
    const bool surface = o.kind == Kind::Surface;
    const uint64_t at = c.ring->GetGPUVirtualAddress() + uint64_t(slot) * kSlotBytes;
    if (surface) {
        const float size[2] = {s.view.Width, s.view.Height};
        memcpy(c.mapped + size_t(slot) * kSlotBytes + 8 * 16, size, sizeof size);
    }
    int clock = -1;
    if (g_timing.load(std::memory_order_relaxed) && c.clocks) clock = int(g_clock.fetch_add(1) % 64) * 2, g_clockKind[clock / 2] = uint8_t(o.kind), l->EndQuery(c.clocks.Get(), D3D12_QUERY_TYPE_TIMESTAMP, UINT(clock));
    if (surface) {
        ID3D12DescriptorHeap* own = c.views.Get();
        wasOf<HeapsF>(l, Heaps)(l, 1, &own);
    }
    wasOf<RootF>(l, RootG)(l, c.root.Get());
    wasOf<PipelineF>(l, Pipeline)(l, pso);
    wasOf<ViewF>(l, CbvG)(l, 0, at);
    wasOf<ViewF>(l, SrvG)(l, 1, c.vertices->GetGPUVirtualAddress());
    wasOf<ViewF>(l, SrvG)(l, 2, at + kFrameBytes);
    if (surface) wasOf<TableF>(l, TableG)(l, 3, c.views->GetGPUDescriptorHandleForHeapStart());
    wasOf<TopologyF>(l, Topology)(l, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    if (surface) wasOf<StencilF>(l, Stencil)(l, kStencil);
    const D3D12_INDEX_BUFFER_VIEW view{c.indices->GetGPUVirtualAddress(), c.indexBytes, DXGI_FORMAT_R32_UINT};
    wasOf<IndicesF>(l, Indices)(l, &view);
    for (const model::Draw& d : c.draws) {
        if (d.lod != o.lod) continue;
        wasOf<WordF>(l, ConstG)(l, 4, d.material, 0);
        wasOf<DrawF>(l, DrawIndexed)(l, d.count, 1, d.first, 0, 0);
    }
    if (clock >= 0) {
        l->EndQuery(c.clocks.Get(), D3D12_QUERY_TYPE_TIMESTAMP, UINT(clock) + 1);
        l->ResolveQueryData(c.clocks.Get(), D3D12_QUERY_TYPE_TIMESTAMP, UINT(clock), 2, c.times.Get(), uint64_t(clock) * 8);
    }
    // everything back as it was
    if (surface) {   // a root signature that reads its heaps directly may not be set without them, so a kind the list had before is set too
        ID3D12DescriptorHeap* heaps[2];
        UINT many = 0;
        for (ID3D12DescriptorHeap* one : s.lastHeaps) if (one) heaps[many++] = one;
        if (many) wasOf<HeapsF>(l, Heaps)(l, many, heaps);
    }
    setBack(l, s.side[0], false);
    if (surface) setBack(l, s.side[1], true);
    if (s.object) {
        ComPtr<ID3D12GraphicsCommandList4> l4;
        if (SUCCEEDED(l->QueryInterface(IID_PPV_ARGS(&l4)))) wasOf<ObjectF>(l4.Get(), Pipeline1)(l4.Get(), s.object);
    } else if (s.pipeline) {
        wasOf<PipelineF>(l, Pipeline)(l, s.pipeline);
    }
    wasOf<TopologyF>(l, Topology)(l, s.topology);
    wasOf<IndicesF>(l, Indices)(l, s.hasIndices ? &s.indices : nullptr);
    if (surface) wasOf<StencilF>(l, Stencil)(l, s.stencil);
    g_drawn[int(o.kind)].fetch_add(1, std::memory_order_relaxed);
}

struct Other { std::atomic<uint32_t> what{0}, size{0}, n{0}; } g_other[2][6];
void other(const State& s, Kind kind) {   // for the log: what the markers met instead of their maps
    if (kind == Kind::Surface) return;
    const uint32_t what = 1u << 31 | s.targets << 16 | uint32_t(s.depth.format), size = s.depth.width << 16 | (s.depth.height & 0xFFFF);
    for (Other& o : g_other[kind == Kind::Lamp]) {
        uint32_t none = 0;
        if (o.what.compare_exchange_strong(none, what)) o.size = size;
        if (o.what == what && o.size == size) { ++o.n; return; }
    }
}
bool marked(ID3D12GraphicsCommandList* l, const float* f) {
    if (!f || f[0] != kMarkA || f[2] != kMarkB || f[3] != f[1] + 0.5f) return false;
    const uint32_t number = uint32_t(f[1]);
    g_markers.fetch_add(1, std::memory_order_relaxed);
    Order& o = g_orders[number % kSlots];
    if (o.number.load(std::memory_order_acquire) != number) return g_late.fetch_add(1), true;
    if (o.taken.load(std::memory_order_relaxed) || !g_ready.load(std::memory_order_acquire)) return true;
    State* s = follow(l);
    if (!s || !s->drew || !s->side[0].root) {
        const State* any = find(l);
        ++g_why[!any || !g_lists.knows(l) ? 0 : !any ? 1 : !any->good ? 2 : !any->drew ? 3 : 4];
        return g_noState.fetch_add(1), true;
    }
    Key key;
    if (!keyOf(*s, o.kind, &key)) return other(*s, o.kind), g_noTargets.fetch_add(1), true;
    Program* p = program(key);
    if (!p || p->state.load(std::memory_order_acquire) != 1) return g_noProgram.fetch_add(1), true;
    ComPtr<ID3D12Device> d;
    if (FAILED(l->GetDevice(IID_PPV_ARGS(&d))) || d.Get() != g_device.Get()) return ++g_why[5], g_noState.fetch_add(1), true;
    if (o.taken.exchange(true)) return true;
    paint(l, *s, o, number % kSlots, p->made.Get());
    return true;
}

// ---- the methods watched on a list ---------------------------------------------------------------------------------
HRESULT STDMETHODCALLTYPE onReset(ID3D12GraphicsCommandList* l, ID3D12CommandAllocator* a, ID3D12PipelineState* p) {
    const HRESULT hr = wasOf<HRESULT(STDMETHODCALLTYPE*)(void*, ID3D12CommandAllocator*, ID3D12PipelineState*)>(l, Reset)(l, a, p);
    if (SUCCEEDED(hr)) begun(l, p);
    return hr;
}
void STDMETHODCALLTYPE onClearState(ID3D12GraphicsCommandList* l, ID3D12PipelineState* p) {
    wasOf<void(STDMETHODCALLTYPE*)(void*, ID3D12PipelineState*)>(l, ClearState)(l, p);
    if (State* s = follow(l)) s->begin(true, p);
}
void STDMETHODCALLTYPE onDraw(void* l, UINT a, UINT b, UINT c, UINT d) {
    wasOf<decltype(&onDraw)>(l, DrawInstanced)(l, a, b, c, d);
    if (State* s = follow(l)) s->drew = true;
}
void STDMETHODCALLTYPE onDrawIndexed(void* l, UINT a, UINT b, UINT c, INT d, UINT e) {
    wasOf<decltype(&onDrawIndexed)>(l, DrawIndexed)(l, a, b, c, d, e);
    if (State* s = follow(l)) s->drew = true;
}
void STDMETHODCALLTYPE onMesh(void* l, UINT x, UINT y, UINT z) {
    wasOf<decltype(&onMesh)>(l, Mesh)(l, x, y, z);
    if (State* s = follow(l)) s->drew = true;
}
void STDMETHODCALLTYPE onIndirect(void* l, void* sig, UINT n, void* args, UINT64 at, void* count, UINT64 countAt) {
    wasOf<decltype(&onIndirect)>(l, Indirect)(l, sig, n, args, at, count, countAt);
    State* s = follow(l);
    if (!s || s->drew) return;
    AcquireSRWLockShared(&g_viewLock);
    const auto it = g_compute.find(sig);
    const bool draws = it != g_compute.end() ? !it->second : g_foundLate.load(std::memory_order_relaxed);   // made before anyone looked: taken for a draw
    ReleaseSRWLockShared(&g_viewLock);
    if (draws) s->drew = true;
}
void STDMETHODCALLTYPE onTopology(void* l, D3D12_PRIMITIVE_TOPOLOGY t) {
    wasOf<decltype(&onTopology)>(l, Topology)(l, t);
    if (State* s = follow(l)) s->topology = t;
}
void STDMETHODCALLTYPE onViewports(void* l, UINT n, const D3D12_VIEWPORT* v) {
    wasOf<decltype(&onViewports)>(l, Viewports)(l, n, v);
    if (State* s = follow(l)) s->view = n && v ? v[0] : D3D12_VIEWPORT{};
}
void STDMETHODCALLTYPE onBlend(ID3D12GraphicsCommandList* l, const FLOAT* f) {
    if (g_track.load(std::memory_order_relaxed) && marked(l, f)) return;
    wasOf<void(STDMETHODCALLTYPE*)(void*, const FLOAT*)>(l, Blend)(l, f);
}
void STDMETHODCALLTYPE onStencil(void* l, UINT v) {
    wasOf<decltype(&onStencil)>(l, Stencil)(l, v);
    if (State* s = follow(l)) s->stencil = v;
}
void STDMETHODCALLTYPE onPipeline(void* l, ID3D12PipelineState* p) {
    wasOf<decltype(&onPipeline)>(l, Pipeline)(l, p);
    if (State* s = follow(l)) s->pipeline = p, s->object = nullptr;
}
void STDMETHODCALLTYPE onPipeline1(void* l, ID3D12StateObject* p) {
    wasOf<decltype(&onPipeline1)>(l, Pipeline1)(l, p);
    if (State* s = follow(l)) s->object = p;
}
void STDMETHODCALLTYPE onBundle(void* l, void* b) {
    wasOf<decltype(&onBundle)>(l, Bundle)(l, b);
    if (State* s = follow(l)) s->good = false;   // a bundle may change what this list has set
}
void STDMETHODCALLTYPE onHeaps(void* l, UINT n, ID3D12DescriptorHeap* const* h) {
    wasOf<decltype(&onHeaps)>(l, Heaps)(l, n, h);
    State* s = follow(l);
    if (!s) return;
    if (n > 2 || (n && !h)) { s->good = false; return; }
    ID3D12DescriptorHeap* now[2] = {};
    for (UINT i = 0; i < n; ++i) if (h[i]) now[h[i]->GetDesc().Type == D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER] = h[i];
    s->take(now[0], now[1]);
}
template <int Compute> void STDMETHODCALLTYPE onRoot(void* l, ID3D12RootSignature* r) {
    wasOf<decltype(&onRoot<Compute>)>(l, Compute ? RootC : RootG)(l, r);
    State* s = follow(l);
    if (!s || s->side[Compute].root == r) return;   // the same one again keeps its arguments
    s->side[Compute].clear();
    s->side[Compute].root = r;
}
Argument* argument(void* l, int compute, UINT i, State** out = nullptr) {
    State* s = follow(l);
    if (!s) return nullptr;
    if (i >= 64) { s->good = false; return nullptr; }
    Side& d = s->side[compute];
    d.top = std::max<uint8_t>(d.top, uint8_t(i + 1));
    if (out) *out = s;
    return &d.args[i];
}
template <int Compute> void STDMETHODCALLTYPE onTable(void* l, UINT i, D3D12_GPU_DESCRIPTOR_HANDLE h) {
    wasOf<decltype(&onTable<Compute>)>(l, Compute ? TableC : TableG)(l, i, h);
    if (Argument* a = argument(l, Compute, i)) a->kind = 1, a->value = h.ptr;
}
template <int Slot, int Compute, int What> void STDMETHODCALLTYPE onView(void* l, UINT i, D3D12_GPU_VIRTUAL_ADDRESS at) {
    wasOf<decltype(&onView<Slot, Compute, What>)>(l, Slot)(l, i, at);
    if (Argument* a = argument(l, Compute, i)) a->kind = What, a->value = at;
}
void constants(void* l, int compute, UINT i, UINT n, const void* from, UINT at) {
    State* s = nullptr;
    Argument* a = argument(l, compute, i, &s);
    if (!a) return;
    Side& d = s->side[compute];
    if (at + n > 64 || (a->kind != 5 && d.blocks >= 8)) { s->good = false; return; }
    if (a->kind != 5) a->kind = 5, a->block = d.blocks, d.have[d.blocks++] = 0;
    memcpy(d.words[a->block] + at, from, n * size_t(4));
    d.have[a->block] |= (n >= 64 ? ~0ull : (1ull << n) - 1) << at;
}
template <int Compute> void STDMETHODCALLTYPE onConst(void* l, UINT i, UINT v, UINT at) {
    wasOf<decltype(&onConst<Compute>)>(l, Compute ? ConstC : ConstG)(l, i, v, at);
    constants(l, Compute, i, 1, &v, at);
}
template <int Compute> void STDMETHODCALLTYPE onConsts(void* l, UINT i, UINT n, const void* v, UINT at) {
    wasOf<decltype(&onConsts<Compute>)>(l, Compute ? ConstsC : ConstsG)(l, i, n, v, at);
    if (n && v) constants(l, Compute, i, n, v, at);
}
void STDMETHODCALLTYPE onIndices(void* l, const D3D12_INDEX_BUFFER_VIEW* v) {
    wasOf<decltype(&onIndices)>(l, Indices)(l, v);
    if (State* s = follow(l)) s->hasIndices = v != nullptr, s->indices = v ? *v : D3D12_INDEX_BUFFER_VIEW{};
}
void STDMETHODCALLTYPE onTargets(void* l, UINT n, const D3D12_CPU_DESCRIPTOR_HANDLE* rtv, BOOL oneRange, const D3D12_CPU_DESCRIPTOR_HANDLE* dsv) {
    wasOf<decltype(&onTargets)>(l, Targets)(l, n, rtv, oneRange, dsv);
    if (g_track.load(std::memory_order_relaxed)) ++g_calls[1];
    State* s = follow(l);
    if (!s) return;
    ++g_calls[2];
    static const UINT step = g_device ? g_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV) : 32;
    s->drew = false, s->targets = std::min(n, 8u);
    for (UINT i = 0; i < s->targets; ++i) s->target[i] = target(oneRange ? rtv[0].ptr + SIZE_T(i) * step : rtv[i].ptr);
    s->depth = dsv ? target(dsv->ptr) : Target{};
    if (g_scout.load(std::memory_order_relaxed)) {
        Key key;
        for (Kind kind : {Kind::Surface, Kind::Sun, Kind::Lamp}) if (keyOf(*s, kind, &key, true)) program(key);
    }
}

// Right after its beginning a list has these set already.
void noBlend(void* f, void* l) { reinterpret_cast<void(STDMETHODCALLTYPE*)(void*, const FLOAT*)>(f)(l, nullptr); }
void noStencil(void* f, void* l) { reinterpret_cast<void(STDMETHODCALLTYPE*)(void*, UINT)>(f)(l, 0); }
void noViews(void* f, void* l) { reinterpret_cast<void(STDMETHODCALLTYPE*)(void*, UINT, const D3D12_VIEWPORT*)>(f)(l, 0, nullptr); }
void noTargets(void* f, void* l) { reinterpret_cast<void(STDMETHODCALLTYPE*)(void*, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, BOOL, const D3D12_CPU_DESCRIPTOR_HANDLE*)>(f)(l, 0, nullptr, FALSE, nullptr); }
extern const slots::Hook kListHooks[] = {
    {Reset, (void*)&slots::Once<g_lists, &onReset>::call<Reset>}, {ClearState, (void*)&slots::Once<g_lists, &onClearState>::call<ClearState>}, {DrawInstanced, (void*)&slots::Once<g_lists, &onDraw>::call<DrawInstanced>}, {DrawIndexed, (void*)&slots::Once<g_lists, &onDrawIndexed>::call<DrawIndexed>}, {Topology, (void*)&slots::Once<g_lists, &onTopology>::call<Topology>},
    {Viewports, (void*)&slots::Once<g_lists, &onViewports>::call<Viewports>, &noViews}, {Blend, (void*)&slots::Once<g_lists, &onBlend>::call<Blend>, &noBlend}, {Stencil, (void*)&slots::Once<g_lists, &onStencil>::call<Stencil>, &noStencil}, {Pipeline, (void*)&slots::Once<g_lists, &onPipeline>::call<Pipeline>}, {Bundle, (void*)&slots::Once<g_lists, &onBundle>::call<Bundle>}, {Heaps, (void*)&slots::Once<g_lists, &onHeaps>::call<Heaps>},
    {RootC, (void*)&slots::Once<g_lists, &onRoot<1>>::call<RootC>}, {RootG, (void*)&slots::Once<g_lists, &onRoot<0>>::call<RootG>}, {TableC, (void*)&slots::Once<g_lists, &onTable<1>>::call<TableC>}, {TableG, (void*)&slots::Once<g_lists, &onTable<0>>::call<TableG>}, {ConstC, (void*)&slots::Once<g_lists, &onConst<1>>::call<ConstC>}, {ConstG, (void*)&slots::Once<g_lists, &onConst<0>>::call<ConstG>},
    {ConstsC, (void*)&slots::Once<g_lists, &onConsts<1>>::call<ConstsC>}, {ConstsG, (void*)&slots::Once<g_lists, &onConsts<0>>::call<ConstsG>}, {CbvC, (void*)&slots::Once<g_lists, &onView<CbvC, 1, 2>>::call<CbvC>}, {CbvG, (void*)&slots::Once<g_lists, &onView<CbvG, 0, 2>>::call<CbvG>}, {SrvC, (void*)&slots::Once<g_lists, &onView<SrvC, 1, 3>>::call<SrvC>},
    {SrvG, (void*)&slots::Once<g_lists, &onView<SrvG, 0, 3>>::call<SrvG>}, {UavC, (void*)&slots::Once<g_lists, &onView<UavC, 1, 4>>::call<UavC>}, {UavG, (void*)&slots::Once<g_lists, &onView<UavG, 0, 4>>::call<UavG>}, {Indices, (void*)&slots::Once<g_lists, &onIndices>::call<Indices>}, {Targets, (void*)&slots::Once<g_lists, &onTargets>::call<Targets>, &noTargets},
    {Indirect, (void*)&slots::Once<g_lists, &onIndirect>::call<Indirect>}, {Pipeline1, (void*)&slots::Once<g_lists, &onPipeline1>::call<Pipeline1>}, {Mesh, (void*)&slots::Once<g_lists, &onMesh>::call<Mesh>}};
extern const int kListHookCount = int(std::size(kListHooks));
void listMade(IUnknown* made, bool open, ID3D12PipelineState* p) {
    ComPtr<ID3D12GraphicsCommandList6> l6;
    if (FAILED(made->QueryInterface(IID_PPV_ARGS(&l6))) || l6->GetType() != D3D12_COMMAND_LIST_TYPE_DIRECT) return;
    if (State* s = find(l6.Get())) s->good = false;   // of an older list in the same place
    if (open) begun(l6.Get(), p, true);
    else if (g_track.load(std::memory_order_relaxed)) g_lists.take(l6.Get(), kListHooks, kListHookCount, true, true);   // its first reset does not go through the shared table
}
HRESULT STDMETHODCALLTYPE onCreateList(void* d, UINT node, D3D12_COMMAND_LIST_TYPE type, void* a, ID3D12PipelineState* p, REFIID iid, void** out) {
    const HRESULT hr = was<decltype(&onCreateList)>(g_devices, d, CreateList)(d, node, type, a, p, iid, out);
    if (SUCCEEDED(hr) && out && *out && type == D3D12_COMMAND_LIST_TYPE_DIRECT) listMade(static_cast<IUnknown*>(*out), true, p);
    return hr;
}
HRESULT STDMETHODCALLTYPE onCreateList1(void* d, UINT node, D3D12_COMMAND_LIST_TYPE type, UINT flags, REFIID iid, void** out) {
    const HRESULT hr = was<decltype(&onCreateList1)>(g_devices, d, CreateList1)(d, node, type, flags, iid, out);
    if (SUCCEEDED(hr) && out && *out && type == D3D12_COMMAND_LIST_TYPE_DIRECT) listMade(static_cast<IUnknown*>(*out), false, nullptr);
    return hr;
}
void sizeOf(ID3D12Resource* r, uint32_t mip, Target* t) {
    if (!r) return;
    const D3D12_RESOURCE_DESC d = r->GetDesc();
    t->width = std::max(1u, uint32_t(d.Width) >> mip), t->height = std::max(1u, d.Height >> mip);
    if (t->format == DXGI_FORMAT_UNKNOWN) t->format = d.Format;
}
void STDMETHODCALLTYPE onCreateRtv(void* d, ID3D12Resource* r, const D3D12_RENDER_TARGET_VIEW_DESC* v, D3D12_CPU_DESCRIPTOR_HANDLE at) {
    was<decltype(&onCreateRtv)>(g_devices, d, CreateRtv)(d, r, v, at);
    Target t;
    if (v) t.format = v->Format;
    sizeOf(r, v && v->ViewDimension == D3D12_RTV_DIMENSION_TEXTURE2D ? v->Texture2D.MipSlice : 0, &t);
    note(at.ptr, t);
}
void STDMETHODCALLTYPE onCreateDsv(void* d, ID3D12Resource* r, const D3D12_DEPTH_STENCIL_VIEW_DESC* v, D3D12_CPU_DESCRIPTOR_HANDLE at) {
    was<decltype(&onCreateDsv)>(g_devices, d, CreateDsv)(d, r, v, at);
    Target t;
    if (v) t.format = v->Format;
    sizeOf(r, v && v->ViewDimension == D3D12_DSV_DIMENSION_TEXTURE2D ? v->Texture2D.MipSlice : 0, &t);
    if (v && (v->Flags & D3D12_DSV_FLAG_READ_ONLY_DEPTH)) t = Target{};   // nothing can be drawn into it
    note(at.ptr, t);
}
HRESULT STDMETHODCALLTYPE onCreateSignature(void* d, const D3D12_COMMAND_SIGNATURE_DESC* v, ID3D12RootSignature* r, REFIID iid, void** out) {
    const HRESULT hr = was<decltype(&onCreateSignature)>(g_devices, d, CreateSignature)(d, v, r, iid, out);
    if (SUCCEEDED(hr) && v && v->NumArgumentDescs && out && *out) {
        const D3D12_INDIRECT_ARGUMENT_TYPE last = v->pArgumentDescs[v->NumArgumentDescs - 1].Type;
        const bool draws = last == D3D12_INDIRECT_ARGUMENT_TYPE_DRAW || last == D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED || last == D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_MESH;
        AcquireSRWLockExclusive(&g_viewLock);
        g_compute[*out] = !draws;
        ReleaseSRWLockExclusive(&g_viewLock);
    }
    return hr;
}
const slots::Hook kDeviceHooks[] = {{CreateList, (void*)&onCreateList}, {CreateList1, (void*)&onCreateList1}, {CreateRtv, (void*)&onCreateRtv}, {CreateDsv, (void*)&onCreateDsv}, {CreateSignature, (void*)&onCreateSignature}};

using CreateDeviceF = HRESULT(WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);
std::atomic<CreateDeviceF> g_before{nullptr};   // who held the device call before this mod: another mod, an overlay, d3d12.dll
HRESULT WINAPI onCreateDevice(IUnknown* adapter, D3D_FEATURE_LEVEL level, REFIID iid, void** out) {
    // Nobody yet: the program loads d3d12.dll at its first call, and this is it. The same search as the program's own.
    static const CreateDeviceF found = [] { const HMODULE m = LoadLibraryW(L"d3d12.dll"); return m ? reinterpret_cast<CreateDeviceF>(GetProcAddress(m, "D3D12CreateDevice")) : nullptr; }();
    static thread_local bool inside = false;   // two mods that hold each other would call in a circle
    const CreateDeviceF before = inside ? nullptr : g_before.load(), create = before ? before : found;
    if (!create) return E_FAIL;
    const bool outer = !inside;
    inside = true;
    const HRESULT hr = create(adapter, level, iid, out);
    if (outer) inside = false;
    if (SUCCEEDED(hr) && out && *out) adopt(*out);
    return hr;
}

// ---- loading ---------------------------------------------------------------------------------------------------------
D3D12_RESOURCE_DESC bufferOf(uint64_t bytes) {
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, d.Width = bytes, d.Height = 1, d.DepthOrArraySize = 1, d.MipLevels = 1, d.SampleDesc.Count = 1, d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    return d;
}
HRESULT make(D3D12_HEAP_TYPE type, const D3D12_RESOURCE_DESC& d, D3D12_RESOURCE_STATES state, ComPtr<ID3D12Resource>* out) {
    D3D12_HEAP_PROPERTIES h{};
    h.Type = type;
    return g_device->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, IID_PPV_ARGS(&*out));
}
struct Loader {
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    uint64_t sent = 0;
    // Made past every mod it shows the driver's functions for open lists. Once it is closed it leads to the shared table.
    bool firstList() {
        const auto create = reinterpret_cast<decltype(&onCreateList)>(g_devices.drivers(g_device.Get(), CreateList));
        if (FAILED(create(g_device.Get(), 0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list)))) return false;
        g_lists.learn(list.Get(), kListHooks, kListHookCount);
        return SUCCEEDED(list->Close()) && g_lists.take(list.Get(), kListHooks, kListHookCount);
    }
    bool begin() {
        D3D12_COMMAND_QUEUE_DESC q{};
        q.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        return SUCCEEDED(g_device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue))) && SUCCEEDED(g_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))) &&
               firstList() &&
               SUCCEEDED(g_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    }
    template <class F> bool run(F record) {
        if (FAILED(allocator->Reset()) || FAILED(list->Reset(allocator.Get(), nullptr))) return false;
        record(list.Get());
        if (FAILED(list->Close())) return false;
        ID3D12CommandList* l = list.Get();
        queue->ExecuteCommandLists(1, &l);
        return SUCCEEDED(queue->Signal(fence.Get(), ++sent)) && SUCCEEDED(fence->SetEventOnCompletion(sent, nullptr)) && fence->GetCompletedValue() == sent;
    }
    bool staged(size_t bytes, ComPtr<ID3D12Resource>* r, uint8_t** at) {
        const D3D12_RANGE none{};
        return SUCCEEDED(make(D3D12_HEAP_TYPE_UPLOAD, bufferOf(bytes), D3D12_RESOURCE_STATE_GENERIC_READ, r)) && SUCCEEDED((*r)->Map(0, &none, reinterpret_cast<void**>(at)));
    }
    bool buffer(const uint8_t* from, size_t bytes, ComPtr<ID3D12Resource>* out) {
        ComPtr<ID3D12Resource> up;
        uint8_t* at = nullptr;
        if (!staged(bytes, &up, &at)) return false;
        memcpy(at, from, bytes);
        if (FAILED(make(D3D12_HEAP_TYPE_DEFAULT, bufferOf(bytes), D3D12_RESOURCE_STATE_COMMON, out))) return false;
        return run([&](ID3D12GraphicsCommandList* l) { l->CopyBufferRegion(out->Get(), 0, up.Get(), 0, bytes); });
    }
    bool picture(const model::Texture& t, const uint8_t* from, ComPtr<ID3D12Resource>* out) {
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT print[16] = {};
        size_t total = 0;
        for (uint32_t l = 0; l < t.levels; ++l) {
            total = (total + 511) & ~size_t(511);
            const uint32_t across = model::blocks(t.width, l), down = model::blocks(t.height, l);
            print[l].Offset = total;
            print[l].Footprint = {DXGI_FORMAT(t.format), across * 4, down * 4, 1, (across * 16 + 255) & ~255u};
            total += size_t(print[l].Footprint.RowPitch) * down;
        }
        ComPtr<ID3D12Resource> up;
        uint8_t* at = nullptr;
        if (!staged(total, &up, &at)) return false;
        for (uint32_t l = 0; l < t.levels; ++l) {
            const size_t row = size_t(model::blocks(t.width, l)) * 16;
            for (uint32_t y = 0; y < model::blocks(t.height, l); ++y, from += row) memcpy(at + print[l].Offset + size_t(y) * print[l].Footprint.RowPitch, from, row);
        }
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, d.Width = t.width, d.Height = t.height, d.DepthOrArraySize = 1, d.MipLevels = UINT16(t.levels), d.Format = DXGI_FORMAT(t.format), d.SampleDesc.Count = 1;
        if (FAILED(make(D3D12_HEAP_TYPE_DEFAULT, d, D3D12_RESOURCE_STATE_COPY_DEST, out))) return false;
        return run([&](ID3D12GraphicsCommandList* l) {
            for (uint32_t i = 0; i < t.levels; ++i) {
                D3D12_TEXTURE_COPY_LOCATION to{}, src{};
                to.pResource = out->Get(), to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, to.SubresourceIndex = i;
                src.pResource = up.Get(), src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, src.PlacedFootprint = print[i];
                l->CopyTextureRegion(&to, 0, 0, 0, &src, nullptr);
            }
            D3D12_RESOURCE_BARRIER b{};
            b.Transition = {out->Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON};
            l->ResourceBarrier(1, &b);
        });
    }
};

bool rootMade() {
    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, kViews, 0, 1, 0};
    D3D12_ROOT_PARAMETER p[5] = {};
    p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    p[1].ParameterType = p[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    p[2].Descriptor.ShaderRegister = 1;
    p[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, p[3].DescriptorTable = {1, &range}, p[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    p[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, p[4].Constants = {1, 0, 1};
    D3D12_STATIC_SAMPLER_DESC s{};
    s.Filter = D3D12_FILTER_ANISOTROPIC, s.AddressU = s.AddressV = s.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP, s.MipLODBias = -0.7f, s.MaxAnisotropy = 8;
    s.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS, s.MaxLOD = D3D12_FLOAT32_MAX, s.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    const D3D12_ROOT_SIGNATURE_DESC d{5, p, 1, &s, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    using Serialize = HRESULT(WINAPI*)(const D3D12_ROOT_SIGNATURE_DESC*, D3D_ROOT_SIGNATURE_VERSION, ID3DBlob**, ID3DBlob**);
    const HMODULE dll = GetModuleHandleW(L"d3d12.dll");
    const auto serialize = dll ? reinterpret_cast<Serialize>(GetProcAddress(dll, "D3D12SerializeRootSignature")) : nullptr;
    ComPtr<ID3DBlob> blob, said;
    return serialize && SUCCEEDED(serialize(&d, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &said)) &&
           SUCCEEDED(g_device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&g_card.root)));
}
HRESULT build(const Key& k, ComPtr<ID3D12PipelineState>* out) {
    const bool surface = k.kind == Kind::Surface, sun = k.kind == Kind::Sun;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature = g_card.root.Get();
    if (surface) d.VS = {kSurfaceVertex, sizeof kSurfaceVertex}, d.PS = {kSurfacePixel, sizeof kSurfacePixel};
    else if (sun) d.VS = {kDepthVertex, sizeof kDepthVertex};
    else d.VS = {kLampVertex, sizeof kLampVertex}, d.PS = {kLampPixel, sizeof kLampPixel};
    d.SampleMask = UINT_MAX, d.SampleDesc.Count = 1, d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID, d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE, d.RasterizerState.FrontCounterClockwise = TRUE;
    d.RasterizerState.DepthClipEnable = !sun;
    if (sun) d.RasterizerState.DepthBias = 24, d.RasterizerState.SlopeScaledDepthBias = 2.f;
    d.DepthStencilState.DepthEnable = TRUE, d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    d.DepthStencilState.DepthFunc = surface ? D3D12_COMPARISON_FUNC_GREATER_EQUAL : D3D12_COMPARISON_FUNC_LESS;
    d.DepthStencilState.StencilEnable = surface, d.DepthStencilState.StencilReadMask = d.DepthStencilState.StencilWriteMask = 0xFF;
    d.DepthStencilState.FrontFace = d.DepthStencilState.BackFace = {D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_REPLACE, D3D12_COMPARISON_FUNC_ALWAYS};
    d.DSVFormat = k.depth;
    if (surface) {
        d.NumRenderTargets = 6;
        for (int i = 0; i < 6; ++i) d.RTVFormats[i] = k.targets[i], d.BlendState.RenderTarget[i].RenderTargetWriteMask = 0xF;
    }
    return g_device->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&*out));
}
}  // namespace

void adopt(void* made) {
    ComPtr<ID3D12Device> d;
    ComPtr<ID3D12Device4> d4;
    if (FAILED(static_cast<IUnknown*>(made)->QueryInterface(IID_PPV_ARGS(&d))) || FAILED(d.As(&d4))) return;
    if (!g_devices.take(d.Get(), kDeviceHooks, int(std::size(kDeviceHooks)))) return;
    if (static_cast<void*>(d4.Get()) != static_cast<void*>(d.Get()) && !g_devices.take(d4.Get(), kDeviceHooks, int(std::size(kDeviceHooks)))) return;
    if (!g_seen) g_device = d;
    else if (g_device.Get() != d.Get() && !g_ready) g_device = d;   // the last one made before the model is loaded is the one in use
    g_seen = true;
}
bool seen() { return g_seen.load(std::memory_order_acquire); }

void watchDevices() {
    void** slot = slots::import(GetModuleHandleW(nullptr), "d3d12.dll", "D3D12CreateDevice");
    if (!slot) { logf("drawing: the layer's device call is not in its import table"); return; }
    HMODULE in = nullptr;   // the program's own stub for late loading is passed over: it would put itself back into the slot
    if (*slot && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(*slot), &in) && in != GetModuleHandleW(nullptr)) g_before = reinterpret_cast<CreateDeviceF>(*slot);
    slots::write(slot, reinterpret_cast<void*>(&onCreateDevice));
}

// Other mods may be loaded first and take their time, while the layer already makes its device. Windows keeps one device per
// card and program and gives it to whoever asks again, so it can still be had: on the card where this program has its memory.
void lookForDevice() {
    const HMODULE d3d = GetModuleHandleW(L"d3d12.dll"), dxgi = GetModuleHandleW(L"dxgi.dll");
    const auto create = d3d ? reinterpret_cast<CreateDeviceF>(GetProcAddress(d3d, "D3D12CreateDevice")) : nullptr;
    const auto open = dxgi ? reinterpret_cast<HRESULT(WINAPI*)(REFIID, void**)>(GetProcAddress(dxgi, "CreateDXGIFactory1")) : nullptr;
    ComPtr<IDXGIFactory1> factory;
    if (!create || !open || FAILED(open(IID_PPV_ARGS(&factory)))) return logf("drawing: the device was made before this mod was loaded and cannot be looked for");
    ComPtr<IDXGIAdapter1> card, busiest;
    uint64_t most = 16ull << 20;
    for (UINT i = 0; factory->EnumAdapters1(i, card.ReleaseAndGetAddressOf()) == S_OK; ++i) {
        ComPtr<IDXGIAdapter3> asks;
        DXGI_QUERY_VIDEO_MEMORY_INFO m{};
        if (SUCCEEDED(card.As(&asks)) && SUCCEEDED(asks->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &m)) && m.CurrentUsage > most) most = m.CurrentUsage, busiest = card;
    }
    ComPtr<ID3D12Device> d;
    if (!busiest || FAILED(create(busiest.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&d)))) return logf("drawing: the device was made before this mod was loaded and was not found");
    d->AddRef();
    const ULONG holders = d->Release();
    const bool theirs = holders > 1;   // held by this look alone: a new one, not the layer's
    logf("drawing: the device was made before this mod was loaded, found again: %s (%lu)", theirs ? "yes" : "no", holders);
    if (!theirs) return;
    g_foundLate = true;
    adopt(d.Get());
}

std::string card() {
    const HMODULE dxgi = GetModuleHandleW(L"dxgi.dll");
    const auto open = dxgi ? reinterpret_cast<HRESULT(WINAPI*)(REFIID, void**)>(GetProcAddress(dxgi, "CreateDXGIFactory1")) : nullptr;
    ComPtr<IDXGIFactory1> factory;
    ComPtr<IDXGIAdapter1> a;
    if (!seen() || !g_device) return "no graphics device of the layer was seen";
    const LUID id = g_device->GetAdapterLuid();
    if (open && SUCCEEDED(open(IID_PPV_ARGS(&factory))))
        for (UINT i = 0; factory->EnumAdapters1(i, a.ReleaseAndGetAddressOf()) == S_OK; ++i) {
            DXGI_ADAPTER_DESC1 d{};
            LARGE_INTEGER v{};
            if (FAILED(a->GetDesc1(&d)) || d.AdapterLuid.LowPart != id.LowPart || d.AdapterLuid.HighPart != id.HighPart) continue;
            a->CheckInterfaceSupport(__uuidof(IDXGIDevice), &v);
            char name[256] = {}, text[400];
            WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, name, sizeof name - 1, nullptr, nullptr);
            snprintf(text, sizeof text, "graphics card %s, driver %u.%u.%u.%u", name, HIWORD(v.HighPart), LOWORD(v.HighPart), HIWORD(v.LowPart), LOWORD(v.LowPart));
            return text;
        }
    return "graphics card not known";
}

bool load(const model::Body& b, std::string* why) {
    if (!seen()) return *why = "no graphics device was seen", false;
    Loader l;
    if (!l.begin()) return *why = "no queue of its own", false;
    const uint8_t* f = b.file.data();
    if (!rootMade()) return *why = "its root signature was refused", false;
    if (!l.buffer(f + b.vertexAt, b.vertexBytes, &g_card.vertices) || !l.buffer(f + b.indexAt, b.indexBytes, &g_card.indices)) return *why = "no memory for its mesh", false;
    for (const model::Texture& t : b.textures) {
        ComPtr<ID3D12Resource> made;
        if (!l.picture(t, f + t.at, &made)) return *why = "no memory for its pictures", false;
        g_card.pictures.push_back(made);
    }
    D3D12_DESCRIPTOR_HEAP_DESC h{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kViews, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    if (FAILED(g_device->CreateDescriptorHeap(&h, IID_PPV_ARGS(&g_card.views)))) return *why = "no descriptor heap", false;
    const UINT step = g_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    for (uint32_t i = 0; i < kViews; ++i) {
        const int t = b.materials[i / 4].maps[i % 4];
        D3D12_SHADER_RESOURCE_VIEW_DESC v{};
        v.Format = t < 0 ? DXGI_FORMAT_BC7_UNORM : DXGI_FORMAT(b.textures[size_t(t)].format), v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D, v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        v.Texture2D.MipLevels = t < 0 ? 1 : b.textures[size_t(t)].levels;
        g_device->CreateShaderResourceView(t < 0 ? nullptr : g_card.pictures[size_t(t)].Get(), &v, {g_card.views->GetCPUDescriptorHandleForHeapStart().ptr + SIZE_T(i) * step});
    }
    const D3D12_RANGE none{};
    if (FAILED(make(D3D12_HEAP_TYPE_UPLOAD, bufferOf(uint64_t(kSlots) * kSlotBytes), D3D12_RESOURCE_STATE_GENERIC_READ, &g_card.ring)) || FAILED(g_card.ring->Map(0, &none, reinterpret_cast<void**>(&g_card.mapped)))) return *why = "no memory for its poses", false;
    g_card.draws = b.draws, g_card.indexBytes = uint32_t(b.indexBytes);
    D3D12_QUERY_HEAP_DESC q{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 128, 0};
    uint64_t rate = 0;
    if (SUCCEEDED(g_device->CreateQueryHeap(&q, IID_PPV_ARGS(&g_card.clocks))) && SUCCEEDED(make(D3D12_HEAP_TYPE_READBACK, bufferOf(1024), D3D12_RESOURCE_STATE_COPY_DEST, &g_card.times)) &&
        SUCCEEDED(g_card.times->Map(0, nullptr, reinterpret_cast<void**>(&g_card.ticks))) && SUCCEEDED(l.queue->GetTimestampFrequency(&rate)) && rate)
        g_card.tick = 1000.0 / double(rate);
    else g_card.clocks.Reset();
    if (FAILED(g_device->GetDeviceRemovedReason())) return *why = "the graphics device was lost", false;
    g_ready.store(true, std::memory_order_release);
    return true;
}
bool ready() { return g_ready; }

void work() {
    const int n = g_programCount.load(std::memory_order_acquire);
    for (int i = 0; i < n; ++i) {
        Program& p = g_programs[i];
        if (p.state.load(std::memory_order_relaxed)) continue;
        const HRESULT hr = build(p.key, &p.made);
        logf("drawing: %s program for depth format %d %s (0x%08lX)", p.key.kind == Kind::Surface ? "surface" : p.key.kind == Kind::Sun ? "sun shadow" : "lamp shadow", int(p.key.depth), SUCCEEDED(hr) ? "made" : "refused", static_cast<unsigned long>(hr));
        p.state.store(SUCCEEDED(hr) ? 1 : -1, std::memory_order_release);
    }
}
void track(bool on) { g_wanted = on, following(on || g_scout); }
void scout(bool on) { g_scout = on, following(on || g_wanted); }
bool making() {
    const int n = g_programCount.load(std::memory_order_acquire);
    for (int i = 0; i < n; ++i) if (!g_programs[i].state) return true;
    return false;
}
bool prepared() {
    const int n = g_programCount.load(std::memory_order_acquire);
    bool surface = false, sun = false;
    for (int i = 0; i < n; ++i) if (g_programs[i].state) (g_programs[i].key.kind == Kind::Surface ? surface : g_programs[i].key.kind == Kind::Sun ? sun : surface) |= g_programs[i].key.kind != Kind::Lamp;
    return surface && sun;
}

uint32_t offer(const Shot& s) {
    if (!g_ready.load(std::memory_order_acquire) || !s.now) return 0;
    uint32_t number = g_number.fetch_add(1) + 1;
    if (number > 8000000u) g_number = 0, number = 1;   // a float counts exactly up to there
    const uint32_t slot = number % kSlots;
    Order& o = g_orders[slot];
    o.number.store(0, std::memory_order_release);
    uint8_t* at = g_card.mapped + size_t(slot) * kSlotBytes;
    memcpy(at, s.rows, sizeof s.rows);
    memcpy(at + kFrameBytes, s.now->data(), std::min(s.now->size(), model::kBonesMost) * 48);
    if (s.then) memcpy(at + kFrameBytes + kPlacesBytes, s.then->data(), std::min(s.then->size(), model::kBonesMost) * 48);
    o.kind = s.kind, o.lod = s.lod, o.taken = false;
    o.number.store(number, std::memory_order_release);
    return number;
}
bool marker(uint32_t number, float out[4]) {
    if (!number) return false;
    out[0] = kMarkA, out[1] = float(number), out[2] = kMarkB, out[3] = float(number) + 0.5f;
    return true;
}
uint32_t drawn(Kind kind) { return g_drawn[int(kind)].load(std::memory_order_relaxed); }
void timing(bool on) { g_timing = on; }
std::string report() {
    double sum[3] = {}, most = 0;
    int n[3] = {};
    if (g_card.ticks && g_timing)
        for (int i = 0; i < 64; ++i) {
            const uint64_t a = g_card.ticks[2 * i], b = g_card.ticks[2 * i + 1];
            const double ms = b > a ? double(b - a) * g_card.tick : 0;
            if (ms > 0 && ms < 50) sum[g_clockKind[i] % 3] += ms, most = std::max(most, ms), ++n[g_clockKind[i] % 3];
        }
    char text[512];
    snprintf(text, sizeof text, "drawn %u, sun shadows %u, lamp shadows %u, waiting for a program %u, list not known %u (table %u, new %u, begun before %u, nothing drawn %u, no root %u, device %u) of %u markers for %u orders, other targets %u, late %u, card ms: picture %.3f, sun shadow %.3f, lamp shadow %.3f, most %.3f", g_drawn[0].load(), g_drawn[1].load(), g_drawn[2].load(), g_noProgram.load(), g_noState.load(), g_why[0].load(), g_why[1].load(), g_why[2].load(), g_why[3].load(), g_why[4].load(), g_why[5].load(), g_markers.load(), g_number.load(), g_noTargets.load(),
             g_late.load(), n[0] ? sum[0] / n[0] : 0.0, n[1] ? sum[1] / n[1] : 0.0, n[2] ? sum[2] / n[2] : 0.0, most);
    char more[200];
    snprintf(more, sizeof more, "; PC lists: refused %u, targets %u, followed %u, begun %u, %s", g_calls[0].load(), g_calls[1].load(), g_calls[2].load(), g_calls[3].load(), g_lists.state().c_str());
    std::string met;
    for (int k = 0; k < 2; ++k) for (const Other& o : g_other[k]) if (o.what) met += std::string(met.empty() ? "; met instead:" : ",") + (k ? " lamp" : " sun") + " targets " + std::to_string(o.what >> 16 & 0x7FFF) + " depth " + std::to_string(o.what & 0xFFFF) + " " + std::to_string(o.size >> 16) + "x" + std::to_string(o.size & 0xFFFF) + " x" + std::to_string(o.n);
    return std::string(text) + more + met;
}
}  // namespace host
