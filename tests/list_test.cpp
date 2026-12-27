// The drawing against a small imitation of the game and its layer, on Windows' software renderer, with the debug layer and
// its checks on the card: no message is allowed, and what the "game" draws behind the dragon must come out unchanged.
#include "../src/log.h"
#include "../src/render/gameside.h"
#include "../src/render/host.h"

#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>

using Microsoft::WRL::ComPtr;
Cell g_theCell{};
void logf(const char* f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); puts(""); }
static int g_bad = 0;
#define NEED(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); ++g_bad; } } while (0)
#define OK(x) do { const HRESULT h_ = (x); if (FAILED(h_)) { printf("FAILED line %d: %s 0x%08lX\n", __LINE__, #x, h_); exit(2); } } while (0)

static const char* kShader = R"(
cbuffer A : register(b0) { float4 tint; };
cbuffer B : register(b1) { uint a; uint b; uint c; float z; };
Texture2D<float4> pic : register(t0);
SamplerState smp : register(s0);
struct V { float4 p : SV_Position; };
V vs(uint i : SV_VertexID) { V v; float2 q = float2((i << 1) & 2, i & 2); v.p = float4(q * float2(2, -2) + float2(-1, 1), z, 1); return v; }
struct O { float4 t0:SV_Target0; float4 t1:SV_Target1; float4 t2:SV_Target2; float4 t3:SV_Target3; float2 t4:SV_Target4; float4 t5:SV_Target5; };
O ps(V v) { O o; float4 k = tint * pic.SampleLevel(smp, 0.5, 0) + float4(a, b, c, 0) / 255.0; o.t0 = k; o.t1 = k; o.t2 = k; o.t3 = k; o.t4 = -10000; o.t5 = k; return o; }
)";
static const char* kCompute = R"(RWByteAddressBuffer o : register(u0); cbuffer C : register(b0) { uint v; }; [numthreads(1,1,1)] void cs() { o.Store(0, v); })";

struct Gpu {
    ComPtr<ID3D12Device> d; ComPtr<ID3D12CommandQueue> q; ComPtr<ID3D12Fence> f; ComPtr<ID3D12InfoQueue> info; uint64_t n = 0;
    void go(ID3D12GraphicsCommandList* l) { OK(l->Close()); ID3D12CommandList* c = l; q->ExecuteCommandLists(1, &c); OK(q->Signal(f.Get(), ++n)); OK(f->SetEventOnCompletion(n, nullptr)); }
    ComPtr<ID3D12Resource> buffer(D3D12_HEAP_TYPE t, uint64_t bytes, D3D12_RESOURCE_STATES s, D3D12_RESOURCE_FLAGS fl = D3D12_RESOURCE_FLAG_NONE) {
        D3D12_HEAP_PROPERTIES h{t}; D3D12_RESOURCE_DESC r{D3D12_RESOURCE_DIMENSION_BUFFER, 0, bytes, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, fl};
        ComPtr<ID3D12Resource> o; OK(d->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &r, s, nullptr, IID_PPV_ARGS(&o))); return o;
    }
    ComPtr<ID3D12Resource> texture(DXGI_FORMAT fm, uint32_t w, uint32_t hh, D3D12_RESOURCE_FLAGS fl, D3D12_RESOURCE_STATES s, const D3D12_CLEAR_VALUE* cv = nullptr) {
        D3D12_HEAP_PROPERTIES h{D3D12_HEAP_TYPE_DEFAULT}; D3D12_RESOURCE_DESC r{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, w, hh, 1, 1, fm, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, fl};
        ComPtr<ID3D12Resource> o; OK(d->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &r, s, cv, IID_PPV_ARGS(&o))); return o;
    }
} g;

// ---- the imitated game side: tables with the console's slots, which pass on what they are told -----------------------
struct GameList { void** table; ID3D12GraphicsCommandList6* l; ID3D12PipelineState* pso; };
struct GameDevice { void** table; };
static void* g_listTable[160]; static void* g_deviceTable[160];
static GameDevice g_gameDevice{g_deviceTable};
static D3D12_CPU_DESCRIPTOR_HANDLE g_rtv[6], g_dsv, g_sun, g_lampMap;
static ID3D12GraphicsCommandList6* g_nextList; 
static long gReset(GameList*, void*, void*) { return 0; }
static void gBlend(GameList* g_, const float* f) { g_->l->OMSetBlendFactor(f); }
static void gTable(GameList*, uint32_t, uint64_t) {}
static void gTargets(GameList* g_, uint32_t n, const uint64_t*, int, const uint64_t* dsv) { if (n) g_->l->OMSetRenderTargets(6, g_rtv, FALSE, &g_dsv); else g_->l->OMSetRenderTargets(0, nullptr, FALSE, dsv && *dsv == 10 ? &g_lampMap : dsv && *dsv ? &g_sun : nullptr); }
// What a draw needs is set right before it, and other heaps may come between the draw and our marker.
static std::function<void()> g_before, g_after;
static void gMesh(GameList* g_, uint32_t, uint32_t, uint32_t) { if (g_before) g_before(); g_->l->DrawInstanced(3, 1, 0, 0); if (g_after) g_after(); }
static long gCreateList(void*, uint32_t, uint32_t, void*, void*, const void*, void** out) { auto* n = new GameList{g_listTable, g_nextList, nullptr}; *out = n; return 0; }
static void gCbv(void*, const uint64_t* d, uint64_t h) {
    const uint64_t bits = uint64_t(uint32_t(d[1])) << 47 | d[0]; uint32_t w[3] = {0x45495676u, uint32_t(bits), 1u << 30 | uint32_t(bits >> 32)}; memcpy(reinterpret_cast<void*>(h), w, 12);
}
template <class F> void call(void* obj, int slot, F f) { f(reinterpret_cast<void*>((*static_cast<void***>(obj))[slot])); }

static void perspective(float out[4][4], const float cam[3], const float look[3], float aspect, float fov) {   // row vectors, near = 1, far = 0; relative to the camera
    float f[3] = {look[0], look[1], look[2]}; const float l = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]); for (float& v : f) v /= l;
    float r[3] = {f[1], -f[0], 0}; const float rl = std::sqrt(r[0] * r[0] + r[1] * r[1]); for (float& v : r) v /= rl;
    const float u[3] = {r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
    const float sy = 1 / std::tan(fov / 2), sx = sy / aspect; (void)cam;
    for (int i = 0; i < 3; ++i) out[i][0] = r[i] * sx, out[i][1] = u[i] * sy, out[i][2] = 0, out[i][3] = f[i];
    out[3][0] = out[3][1] = out[3][3] = 0, out[3][2] = 0.15f;
}
static void writeBmp(const std::string& path, uint32_t w, uint32_t h, const uint8_t* rgba, uint32_t pitch) {
    std::ofstream o(path, std::ios::binary); BITMAPFILEHEADER fh{0x4D42, 54 + w * h * 4, 0, 0, 54}; BITMAPINFOHEADER ih{40, LONG(w), -LONG(h), 1, 32, 0, w * h * 4, 0, 0, 0, 0};
    o.write((char*)&fh, 14).write((char*)&ih, 40); std::vector<uint8_t> row(w * 4);
    for (uint32_t y = 0; y < h; ++y) { for (uint32_t x = 0; x < w; ++x) { const uint8_t* p = rgba + y * pitch + x * 4; row[x * 4] = p[2], row[x * 4 + 1] = p[1], row[x * 4 + 2] = p[0], row[x * 4 + 3] = 255; } o.write((char*)row.data(), row.size()); }
}

#ifdef AGILITY   // the Direct3D core beside the program, as the PC builds have it
extern "C" { __declspec(dllexport) extern const UINT D3D12SDKVersion = AGILITY; __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\"; }
#endif
int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    const char* file = argc > 1 ? argv[1] : "dragon.drg";
    const bool wantDirect = argc > 2 && !strcmp(argv[2], "direct");   // the game's root signatures read their heaps directly
    const std::string pictures = argc > 2 && !wantDirect ? argv[2] : "";
    const uint32_t W = 960, H = 540;
    ComPtr<ID3D12Debug1> dbg; OK(D3D12GetDebugInterface(IID_PPV_ARGS(&dbg))); dbg->EnableDebugLayer(); dbg->SetEnableGPUBasedValidation(TRUE); dbg->SetEnableSynchronizedCommandQueueValidation(TRUE);
    host::watchDevices();
    ComPtr<IDXGIFactory4> fac; OK(CreateDXGIFactory2(0, IID_PPV_ARGS(&fac))); ComPtr<IDXGIAdapter> warp; OK(fac->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    OK(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&g.d)));
    NEED(host::seen());
    OK(g.d.As(&g.info));
    { D3D12_MESSAGE_ID quiet[] = {D3D12_MESSAGE_ID_CLEARRENDERTARGETVIEW_MISMATCHINGCLEARVALUE, D3D12_MESSAGE_ID_CLEARDEPTHSTENCILVIEW_MISMATCHINGCLEARVALUE}; D3D12_INFO_QUEUE_FILTER no{}; no.DenyList.NumIDs = 2, no.DenyList.pIDList = quiet; OK(g.info->PushStorageFilter(&no)); }   // the test's own clears
    D3D12_COMMAND_QUEUE_DESC qd{}; OK(g.d->CreateCommandQueue(&qd, IID_PPV_ARGS(&g.q))); OK(g.d->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g.f)));

    std::ifstream in(file, std::ios::binary); std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), {}); std::string why;
    static model::Body body; NEED(model::read(std::move(bytes), &body, &why)); if (!why.empty()) { puts(why.c_str()); return 2; }
    NEED(host::load(body, &why)); if (!why.empty()) puts(why.c_str());
    host::timing(true);

    // the game's own things
    const DXGI_FORMAT fm[6] = {DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R8G8B8A8_UNORM};
    ComPtr<ID3D12DescriptorHeap> rh, dh, vh, vh2; D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 6}; OK(g.d->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rh)));
    hd = {D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 3}; OK(g.d->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&dh)));
    hd = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 4, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE}; OK(g.d->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&vh))); OK(g.d->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&vh2)));
    ComPtr<ID3D12DescriptorHeap> sh, sh2; hd = {D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE}; OK(g.d->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&sh))); OK(g.d->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&sh2)));
    { D3D12_SAMPLER_DESC sd{D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP}; sd.MaxLOD = 9; for (auto& h : {sh, sh2}) g.d->CreateSampler(&sd, h->GetCPUDescriptorHandleForHeapStart()); }
    ComPtr<ID3D12Resource> rt[6]; const UINT rs = g.d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV), vs = g.d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    for (int i = 0; i < 6; ++i) { rt[i] = g.texture(fm[i], W, H, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_RENDER_TARGET); g_rtv[i] = {rh->GetCPUDescriptorHandleForHeapStart().ptr + SIZE_T(i) * rs}; g.d->CreateRenderTargetView(rt[i].Get(), nullptr, g_rtv[i]); }
    auto depth = g.texture(DXGI_FORMAT_R32G8X24_TYPELESS, W, H, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    auto sun = g.texture(DXGI_FORMAT_R16_TYPELESS, 1024, 4096, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    g_dsv = dh->GetCPUDescriptorHandleForHeapStart(); g_sun = {g_dsv.ptr + g.d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV)};
    D3D12_DEPTH_STENCIL_VIEW_DESC dv{DXGI_FORMAT_D32_FLOAT_S8X24_UINT, D3D12_DSV_DIMENSION_TEXTURE2D}; g.d->CreateDepthStencilView(depth.Get(), &dv, g_dsv); dv.Format = DXGI_FORMAT_D16_UNORM; g.d->CreateDepthStencilView(sun.Get(), &dv, g_sun);
    auto lampMap = g.texture(DXGI_FORMAT_R16_TYPELESS, 512, 512, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, D3D12_RESOURCE_STATE_DEPTH_WRITE); g_lampMap = {g_sun.ptr + (g_sun.ptr - g_dsv.ptr)}; g.d->CreateDepthStencilView(lampMap.Get(), &dv, g_lampMap);
    auto pic = g.texture(DXGI_FORMAT_R8G8B8A8_UNORM, 1, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_RENDER_TARGET);
    g.d->CreateShaderResourceView(pic.Get(), nullptr, {vh->GetCPUDescriptorHandleForHeapStart().ptr + 2 * vs});
    auto cb = g.buffer(D3D12_HEAP_TYPE_UPLOAD, 512, D3D12_RESOURCE_STATE_GENERIC_READ); float* cbp; cb->Map(0, nullptr, (void**)&cbp); cbp[0] = 0.25f, cbp[1] = 0.5f, cbp[2] = 0.75f, cbp[3] = 1;
    auto store = g.buffer(D3D12_HEAP_TYPE_DEFAULT, 256, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    D3D12_UNORDERED_ACCESS_VIEW_DESC ud{DXGI_FORMAT_R32_TYPELESS, D3D12_UAV_DIMENSION_BUFFER}; ud.Buffer.NumElements = 64, ud.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW; g.d->CreateUnorderedAccessView(store.Get(), nullptr, &ud, {vh->GetCPUDescriptorHandleForHeapStart().ptr + 3 * vs});

    const auto shader = [](const char* src, const char* e, const char* t) { ComPtr<ID3DBlob> b, s; if (FAILED(D3DCompile(src, strlen(src), nullptr, nullptr, nullptr, e, t, 0, 0, &b, &s))) { puts((char*)s->GetBufferPointer()); exit(2); } return b; };
    D3D12_FEATURE_DATA_SHADER_MODEL sm{D3D_SHADER_MODEL_6_6};
    const bool direct = wantDirect && SUCCEEDED(g.d->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &sm, sizeof sm)) && sm.HighestShaderModel >= D3D_SHADER_MODEL_6_6;
    printf("root signatures that read heaps directly: %s\n", direct ? "yes" : wantDirect ? "not on this renderer" : "no");
    const auto rootOf = [&](std::vector<D3D12_ROOT_PARAMETER> p) { D3D12_ROOT_SIGNATURE_DESC r{UINT(p.size()), p.data()}; if (direct) r.Flags = D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED | D3D12_ROOT_SIGNATURE_FLAG_SAMPLER_HEAP_DIRECTLY_INDEXED; ComPtr<ID3DBlob> b, s; OK(D3D12SerializeRootSignature(&r, D3D_ROOT_SIGNATURE_VERSION_1, &b, &s)); ComPtr<ID3D12RootSignature> o; OK(g.d->CreateRootSignature(0, b->GetBufferPointer(), b->GetBufferSize(), IID_PPV_ARGS(&o))); return o; };
    D3D12_DESCRIPTOR_RANGE sr{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1}, ur{D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1}, mr{D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 1};
    std::vector<D3D12_ROOT_PARAMETER> gp(4), cp(2);
    gp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; gp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, gp[1].Constants = {1, 0, 4}; gp[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, gp[2].DescriptorTable = {1, &sr}; gp[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, gp[3].DescriptorTable = {1, &mr};
    cp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, cp[0].DescriptorTable = {1, &ur}; cp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, cp[1].Constants = {0, 0, 1};
    auto groot = rootOf(gp), croot = rootOf(cp);
    auto v = shader(kShader, "vs", "vs_5_0"), p = shader(kShader, "ps", "ps_5_0"), c = shader(kCompute, "cs", "cs_5_0");
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{}; pd.pRootSignature = groot.Get(), pd.VS = {v->GetBufferPointer(), v->GetBufferSize()}, pd.PS = {p->GetBufferPointer(), p->GetBufferSize()}, pd.SampleMask = ~0u, pd.SampleDesc.Count = 1, pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.RasterizerState = {D3D12_FILL_MODE_SOLID, D3D12_CULL_MODE_NONE}; pd.DepthStencilState = {TRUE, D3D12_DEPTH_WRITE_MASK_ALL, D3D12_COMPARISON_FUNC_GREATER_EQUAL, TRUE, 255, 255, {D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_REPLACE, D3D12_COMPARISON_FUNC_ALWAYS}, {D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_REPLACE, D3D12_COMPARISON_FUNC_ALWAYS}};
    pd.NumRenderTargets = 6; for (int i = 0; i < 6; ++i) pd.RTVFormats[i] = fm[i], pd.BlendState.RenderTarget[i].RenderTargetWriteMask = 15; pd.DSVFormat = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    ComPtr<ID3D12PipelineState> gps, sps, cps; OK(g.d->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&gps)));
    pd.PS = {}, pd.NumRenderTargets = 0, pd.DSVFormat = DXGI_FORMAT_D16_UNORM, pd.DepthStencilState.StencilEnable = FALSE, pd.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS; for (auto& x : pd.RTVFormats) x = DXGI_FORMAT_UNKNOWN; for (auto& x : pd.BlendState.RenderTarget) x.RenderTargetWriteMask = 0;
    OK(g.d->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&sps)));
    D3D12_COMPUTE_PIPELINE_STATE_DESC cd{croot.Get(), {c->GetBufferPointer(), c->GetBufferSize()}}; OK(g.d->CreateComputePipelineState(&cd, IID_PPV_ARGS(&cps)));

    // the game's memory
    alignas(256) static uint8_t block[5][512]; alignas(256) static uint8_t lampBlock[768]; static uint8_t tables[8][64 * 32]; uint32_t* const frameTable = static_cast<uint32_t*>(VirtualAlloc(reinterpret_cast<void*>(0x2000000000ull), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)); NEED(frameTable);
    const auto cell = [&](float x, float y, float z, float shown, float yaw, uint32_t clip, float t) {
        ++g_theCell.turn; g_theCell.on = 1; g_theCell.position[0] = x, g_theCell.position[1] = y, g_theCell.position[2] = z; g_theCell.scale = 1; g_theCell.rotation[0] = g_theCell.rotation[1] = 0, g_theCell.rotation[2] = std::sin(yaw / 2), g_theCell.rotation[3] = std::cos(yaw / 2);
        g_theCell.shown = shown, g_theCell.fire = 1, g_theCell.eyes = 1; g_theCell.clips[0] = {clip, t, 1, 1}; ++g_theCell.turn;
    };
    for (void*& s : g_listTable) s = nullptr;
    g_listTable[10] = (void*)&gReset, g_listTable[23] = (void*)&gBlend, g_listTable[36] = (void*)&gTable, g_listTable[50] = (void*)&gTargets, g_listTable[129] = (void*)&gMesh; g_deviceTable[12] = (void*)&gCreateList, g_deviceTable[17] = (void*)&gCbv;
    gameside::adopt(&g_gameDevice); gameside::show(&body); gameside::set(true); host::track(true);

    ComPtr<ID3D12CommandAllocator> al; OK(g.d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&al))); ComPtr<ID3D12GraphicsCommandList6> l; OK(g.d->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, al.Get(), nullptr, IID_PPV_ARGS(&l)));
    { const float white[4] = {1, 1, 1, 1}; ComPtr<ID3D12DescriptorHeap> one; hd = {D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1}; OK(g.d->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&one))); g.d->CreateRenderTargetView(pic.Get(), nullptr, one->GetCPUDescriptorHandleForHeapStart());
      l->ClearRenderTargetView(one->GetCPUDescriptorHandleForHeapStart(), white, 0, nullptr); D3D12_RESOURCE_BARRIER b{}; b.Transition = {pic.Get(), 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE}; l->ResourceBarrier(1, &b); g.go(l.Get()); }
    g_nextList = l.Get(); GameList* gl = nullptr; call(&g_gameDevice, 12, [&](void* f) { ((decltype(&gCreateList))f)(&g_gameDevice, 0, 0, nullptr, nullptr, nullptr, (void**)&gl); });

    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp[6]; UINT64 sizes[6]; ComPtr<ID3D12Resource> back[6], sback, lback, word = g.buffer(D3D12_HEAP_TYPE_READBACK, 256, D3D12_RESOURCE_STATE_COPY_DEST);
    for (int i = 0; i < 6; ++i) { const auto r = rt[i]->GetDesc(); g.d->GetCopyableFootprints(&r, 0, 1, 0, &fp[i], nullptr, nullptr, &sizes[i]); back[i] = g.buffer(D3D12_HEAP_TYPE_READBACK, sizes[i], D3D12_RESOURCE_STATE_COPY_DEST); }
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT sfp; UINT64 ss; { const auto r = sun->GetDesc(); g.d->GetCopyableFootprints(&r, 0, 1, 0, &sfp, nullptr, nullptr, &ss); sback = g.buffer(D3D12_HEAP_TYPE_READBACK, ss, D3D12_RESOURCE_STATE_COPY_DEST); }

    D3D12_PLACED_SUBRESOURCE_FOOTPRINT lfp; UINT64 ls; { const auto r = lampMap->GetDesc(); g.d->GetCopyableFootprints(&r, 0, 1, 0, &lfp, nullptr, nullptr, &ls); lback = g.buffer(D3D12_HEAP_TYPE_READBACK, ls, D3D12_RESOURCE_STATE_COPY_DEST); }

    enum Between { Nothing, OtherPair, ViewsAlone, SamplersAlone, NoHeaps, SameAgain, Unheard };   // what comes between a draw and our marker; Unheard: changes while nobody listens
    const auto frame = [&](uint32_t number, float side, float ahead, float clipT, bool dragon, Between between = Nothing) {
        g_before = nullptr, g_after = nullptr;
        const float cam[3] = {100, 200, 12}, look[3] = {0, 1, -0.12f}; float view[4][4]; perspective(view, cam, look, float(W) / H, 0.9f);
        cell(cam[0] + side, cam[1] + ahead, cam[2] - 4.5f, 1, 2.2f, 0, clipT); if (!dragon) g_theCell.on = 0;
        memset(block, 0, sizeof block); const float to[3] = {-cam[0], -cam[1], -cam[2]};
        memcpy(block[0] + 192, to, 12), memcpy(block[0] + 352, view, 64), memcpy(block[0] + 416, view, 64);
        for (int i = 1; i < 5; ++i) { const float half = 12.f * i; float o[4][4] = {{1 / half, 0, 0, 0}, {0, 1 / half, 0, 0}, {0, 0, -1 / 200.f, 0}, {0, 0, 0.5f, 1}}; o[3][1] = -ahead / half; memcpy(block[i] + 192, to, 12), memcpy(block[i] + 352, o, 64), memcpy(block[i] + 416, o, 64); }
        { memset(lampBlock, 0, sizeof lampBlock); const float at[3] = {cam[0] + side, cam[1] + ahead - 9, cam[2] + 9}, down[3] = {0, 0.75f, -1}, how[4] = {1 / 40.f, 0.02f, 0.5f, 0}; float o[4][4]; perspective(o, at, down, 1, 1.6f);
          memcpy(lampBlock + 400, at, 12), memcpy(lampBlock + 412, how, 16), memcpy(lampBlock + 464, o, 64); const uint64_t d[2] = {(uint64_t)lampBlock, 656}; call(&g_gameDevice, 17, [&](void* f) { ((decltype(&gCbv))f)(&g_gameDevice, d, (uint64_t)(tables[5] + 32 * 2)); }); }
        frameTable[1520 / 4] = number;
        for (int i = 0; i < 5; ++i) { const uint64_t d[2] = {(uint64_t)block[i], 480}; for (int k = 0; k < 4; ++k) call(&g_gameDevice, 17, [&](void* f) { ((decltype(&gCbv))f)(&g_gameDevice, d, (uint64_t)(tables[i] + 32 * 3)); }); }
        { const uint64_t at = (uint64_t)frameTable; uint32_t w[3] = {0x45495676u, uint32_t(at), 2u << 30 | uint32_t(at >> 32 & 0xFF)}; memcpy(tables[0] + 32 * 55, w, 12); }
        OK(al->Reset()); OK(l->Reset(al.Get(), nullptr)); call(gl, 10, [&](void* f) { ((decltype(&gReset))f)(gl, nullptr, nullptr); });
        ID3D12DescriptorHeap* hp[2] = {vh.Get(), sh.Get()}; const D3D12_GPU_DESCRIPTOR_HANDLE h2{vh->GetGPUDescriptorHandleForHeapStart().ptr + 2 * vs}, h3{h2.ptr + vs};
        const float zero[4] = {}, none[4] = {-10000, -10000, 0, 0}; for (int i = 0; i < 6; ++i) l->ClearRenderTargetView(g_rtv[i], i == 4 ? none : zero, 0, nullptr); l->ClearDepthStencilView(g_dsv, D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 0, 0, 0, nullptr); l->ClearDepthStencilView(g_sun, D3D12_CLEAR_FLAG_DEPTH, 1, 0, 0, nullptr); l->ClearDepthStencilView(g_lampMap, D3D12_CLEAR_FLAG_DEPTH, 1, 0, 0, nullptr);
        // shadow squares
        const auto targets = [&](uint32_t n, uint64_t ds) { call(gl, 50, [&](void* f) { uint64_t h[6] = {1, 2, 3, 4, 5, 6}; ((decltype(&gTargets))f)(gl, n, h, 0, &ds); }); };
        const auto table = [&](int i) { call(gl, 36, [&](void* f) { ((decltype(&gTable))f)(gl, 1, (uint64_t)tables[i]); }); };
        const auto mesh = [&] { call(gl, 129, [&](void* f) { ((decltype(&gMesh))f)(gl, 1, 1, 1); }); };
        struct K { uint32_t a, b, c; float z; };
        K k{10, 20, 30, 0.99f};
        const auto roots = [&] {
            l->SetComputeRootSignature(croot.Get()); l->SetComputeRoot32BitConstant(1, 77 + number, 0);
            l->SetGraphicsRootSignature(groot.Get()); l->SetGraphicsRootConstantBufferView(0, cb->GetGPUVirtualAddress()); l->SetGraphicsRoot32BitConstants(1, 4, &k, 0);
        };
        const auto places = [&] { l->SetComputeRootDescriptorTable(0, h3); l->SetGraphicsRootDescriptorTable(2, h2); l->SetGraphicsRootDescriptorTable(3, sh->GetGPUDescriptorHandleForHeapStart()); };
        const auto mine = [&] { l->SetDescriptorHeaps(2, hp); if (direct) roots(); places(); };
        l->SetDescriptorHeaps(2, hp); roots(); places(); l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        l->SetPipelineState(sps.Get()); targets(0, 9);
        for (int i = 1; i < 5; ++i) { D3D12_VIEWPORT vp{0, 1024.f * float(i - 1), 1024, 1024, 0, 1}; D3D12_RECT sc{0, 1024 * (i - 1), 1024, 1024 * i}; l->RSSetViewports(1, &vp); l->RSSetScissorRects(1, &sc); table(i); mesh(); mesh(); }
        { const D3D12_VIEWPORT vp{0, 0, 512, 512, 0, 1}; const D3D12_RECT sc{0, 0, 512, 512}; l->RSSetViewports(1, &vp); l->RSSetScissorRects(1, &sc); targets(0, 10); table(5); mesh(); mesh(); }
        // surfaces: a far wall, the dragon behind its first draws, then more of the game's draws that use what was set before
        const D3D12_VIEWPORT vp{0, 0, float(W), float(H), 0, 1}; const D3D12_RECT all{0, 0, LONG(W), LONG(H)}, left{0, 0, LONG(W / 2), LONG(H)};
        l->RSSetViewports(1, &vp); l->RSSetScissorRects(1, &all); l->SetPipelineState(gps.Get()); l->OMSetStencilRef(7); k.z = 0.00001f; l->SetGraphicsRoot32BitConstants(1, 4, &k, 0); table(0); targets(6, 8);
        ID3D12DescriptorHeap *others[2] = {sh2.Get(), vh2.Get()}, *none1[1] = {};
        if (between == Unheard) { host::track(false); l->SetDescriptorHeaps(2, others); mine(); k.b = 60; l->SetGraphicsRoot32BitConstant(1, k.b, 1); host::track(true); }
        else if (between == SameAgain) g_after = [&] { l->SetDescriptorHeaps(2, hp); };   // the tables stay as they are, and nothing sets them again
        else if (between) g_before = mine, g_after = [&] { between == OtherPair ? l->SetDescriptorHeaps(2, others) : between == ViewsAlone ? l->SetDescriptorHeaps(1, &hp[0]) : between == SamplersAlone ? l->SetDescriptorHeaps(1, &hp[1]) : l->SetDescriptorHeaps(0, none1); };
        mesh(); mesh();
        l->RSSetScissorRects(1, &left); mesh(); if (g_before) mine(); l->DrawInstanced(3, 1, 0, 0);
        l->SetGraphicsRoot32BitConstant(1, 99, 1); l->DrawInstanced(3, 1, 0, 0);
        l->SetPipelineState(cps.Get()); l->Dispatch(1, 1, 1);
        D3D12_RESOURCE_BARRIER b[8]{}; b[7].Transition = {lampMap.Get(), 0, D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_COPY_SOURCE}; for (int i = 0; i < 6; ++i) b[i].Transition = {rt[i].Get(), 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE}; b[6].Transition = {sun.Get(), 0, D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_COPY_SOURCE}; l->ResourceBarrier(8, b);
        for (int i = 0; i < 6; ++i) { D3D12_TEXTURE_COPY_LOCATION a{back[i].Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT}, s{rt[i].Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX}; a.PlacedFootprint = fp[i]; l->CopyTextureRegion(&a, 0, 0, 0, &s, nullptr); }
        { D3D12_TEXTURE_COPY_LOCATION a{sback.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT}, s{sun.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX}; a.PlacedFootprint = sfp; l->CopyTextureRegion(&a, 0, 0, 0, &s, nullptr); }
        { D3D12_TEXTURE_COPY_LOCATION a{lback.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT}, s{lampMap.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX}; a.PlacedFootprint = lfp; l->CopyTextureRegion(&a, 0, 0, 0, &s, nullptr); }
        for (auto& x : b) std::swap(x.Transition.StateBefore, x.Transition.StateAfter);
        l->ResourceBarrier(8, b);
        D3D12_RESOURCE_BARRIER u{}; u.Transition = {store.Get(), 0, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE}; l->ResourceBarrier(1, &u); l->CopyBufferRegion(word.Get(), 0, store.Get(), 0, 4);
        g.go(l.Get()); host::work();
        std::vector<std::vector<uint8_t>> out;
        for (int i = 0; i < 8; ++i) { ID3D12Resource* r = i < 6 ? back[i].Get() : i == 6 ? sback.Get() : lback.Get(); const size_t n = size_t(i < 6 ? sizes[i] : i == 6 ? ss : ls); uint8_t* q; OK(r->Map(0, nullptr, (void**)&q)); out.emplace_back(q, q + n); r->Unmap(0, nullptr); }
        uint32_t* q; OK(word->Map(0, nullptr, (void**)&q)); NEED(*q == 77 + number); word->Unmap(0, nullptr);
        return out;
    };
    const auto covered = [&](const std::vector<std::vector<uint8_t>>& a, const std::vector<std::vector<uint8_t>>& b, int* wrong) {   // pixels the dragon has (by the first target's alpha or motion); all others must be equal
        int n = 0; *wrong = 0;
        for (uint32_t y = 0; y < H; ++y) for (uint32_t x = 0; x < W; ++x) {
            const float* m = (const float*)nullptr; (void)m;
            uint32_t mv; memcpy(&mv, a[4].data() + y * fp[4].Footprint.RowPitch + x * 4, 4); uint32_t mw; memcpy(&mw, b[4].data() + y * fp[4].Footprint.RowPitch + x * 4, 4);
            if (mv != mw) { ++n; continue; }
            for (int t = 0; t < 6; ++t) if (memcmp(a[t].data() + y * fp[t].Footprint.RowPitch + x * 4, b[t].data() + y * fp[t].Footprint.RowPitch + x * 4, 4)) { ++*wrong; break; }
        }
        return n;
    };
    const auto plain = frame(1, 0, 30, 0, false);
    auto shot = frame(2, 0, 30, 0, true);          // asks for its programs, so nothing yet
    int wrong = 0; printf("first frame: %d pixels, %d wrong\n", covered(shot, plain, &wrong), wrong); NEED(!wrong);
    struct Case { const char* name; float side, ahead, t; bool seen; } cases[] = {{"near", 0, 22, 0.2f, true}, {"middle", 3, 45, 0.6f, true}, {"far", -10, 160, 1.0f, true}, {"very_far", 5, 420, 1.0f, true}, {"behind", 0, -60, 0.1f, false}, {"half_out", 14, 26, 0.4f, true}, {"through", 0, 5, 0.4f, true}};
    uint32_t number = 3; const uint32_t before = host::drawn(host::Kind::Surface), sunBefore = host::drawn(host::Kind::Sun);
    for (const Case& c : cases) {
        shot = frame(number++, c.side, c.ahead, c.t, true); const int n = covered(shot, plain, &wrong);
        int dark = 0; for (size_t i = 0; i + 1 < shot[6].size(); i += 2) if (memcmp(&shot[6][i], &plain[6][i], 2)) ++dark;
        int lit = 0; for (size_t i = 0; i + 1 < shot[7].size(); i += 2) if (memcmp(&shot[7][i], &plain[7][i], 2)) ++lit;
        printf("%-9s %7d pixels, %d wrong, %d in the sun's map, %d in the lamp's\n", c.name, n, wrong, dark, lit); if (c.seen) NEED(lit > 100); NEED(!wrong); NEED((n > 20) == c.seen); if (c.seen) NEED(dark > 100);
        if (!pictures.empty()) { writeBmp(pictures + "/" + c.name + "_colour.bmp", W, H, shot[0].data(), fp[0].Footprint.RowPitch); writeBmp(pictures + "/" + c.name + "_normal.bmp", W, H, shot[1].data(), fp[1].Footprint.RowPitch); writeBmp(pictures + "/" + c.name + "_glow.bmp", W, H, shot[5].data(), fp[5].Footprint.RowPitch);
            std::vector<uint8_t> sm(256 * 1024 * 4); for (uint32_t y = 0; y < 1024; ++y) for (uint32_t x = 0; x < 256; ++x) { uint16_t d; memcpy(&d, shot[6].data() + y * 4 * sfp.Footprint.RowPitch + x * 8, 2); uint8_t* o = &sm[(y * 256 + x) * 4]; o[0] = o[1] = o[2] = uint8_t(d >> 8); } writeBmp(pictures + "/" + c.name + "_sun.bmp", 256, 1024, sm.data(), 1024);
            std::vector<uint8_t> lm(512 * 512 * 4); for (uint32_t y = 0; y < 512; ++y) for (uint32_t x = 0; x < 512; ++x) { uint16_t d; memcpy(&d, shot[7].data() + y * lfp.Footprint.RowPitch + x * 2, 2); uint8_t* o = &lm[(y * 512 + x) * 4]; o[0] = o[1] = o[2] = uint8_t(d >> 8); } writeBmp(pictures + "/" + c.name + "_lamp.bmp", 512, 512, lm.data(), 2048); }
    }
    printf("surfaces %u, shadow squares %u, lamp maps %u\n", host::drawn(host::Kind::Surface) - before, host::drawn(host::Kind::Sun) - sunBefore, host::drawn(host::Kind::Lamp));
    const uint32_t once = host::drawn(host::Kind::Surface); frame(number - 1, 0, 30, 0, true); NEED(host::drawn(host::Kind::Surface) == once + 1);   // a later frame with a still camera and the same number: drawn as well
    for (int i = 0; i < 60; ++i) { shot = frame(number++, std::sin(i * 0.1f) * 6, 30 + 10 * std::cos(i * 0.07f), i / 30.f, i % 37 != 0); }
    covered(shot, plain, &wrong); NEED(!wrong);
    for (Between between : {OtherPair, ViewsAlone, SamplersAlone, NoHeaps, SameAgain, OtherPair, SamplersAlone}) {
        const uint32_t till = host::drawn(host::Kind::Surface); shot = frame(number++, 0, 22, 0.2f, true, between);
        const int n = covered(shot, plain, &wrong); printf("other heaps %d: %d pixels, %d wrong\n", between, n, wrong); NEED(n > 20); NEED(!wrong); NEED(host::drawn(host::Kind::Surface) == till + 1);
    }
    { const auto unheard = frame(number++, 0, 22, 0.2f, false, Unheard); const uint32_t till = host::drawn(host::Kind::Surface); shot = frame(number++, 0, 22, 0.2f, true, Unheard);
      const int n = covered(shot, unheard, &wrong); printf("changed unheard: %d pixels, %d wrong\n", n, wrong); NEED(n == 0); NEED(!wrong); NEED(host::drawn(host::Kind::Surface) == till); }
    host::track(false), gameside::set(false); shot = frame(number++, 0, 30, 0, true); NEED(covered(shot, plain, &wrong) == 0); NEED(!wrong);
    puts(host::report().c_str()); puts(gameside::report().c_str()); NEED(gameside::understood());
    const UINT64 said = g.info->GetNumStoredMessages(); int errors = 0;
    for (UINT64 i = 0; i < said; ++i) { SIZE_T n = 0; g.info->GetMessage(i, nullptr, &n); std::vector<char> m(n); auto* x = (D3D12_MESSAGE*)m.data(); g.info->GetMessage(i, x, &n); if (x->Severity <= D3D12_MESSAGE_SEVERITY_WARNING) { if (++errors < 20) printf("debug layer: %s\n", x->pDescription); } }
    printf("%d messages of the debug layer, %d failures\n", errors, g_bad);
    return g_bad || errors ? 1 : 0;
}
