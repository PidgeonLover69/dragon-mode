// Loading late: the layer and the game have their devices before the mod starts, or another mod takes the call over
// afterwards. One case for each run: normal, late, taken, beside, foreign. On Windows' software renderer.
#include "../src/drawing.h"
#include "../src/log.h"
#include "../src/render/gameside.h"
#include "../src/render/host.h"
#include "../src/settings.h"

#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>

using Microsoft::WRL::ComPtr;
HMODULE g_module = nullptr;
void logf(const char* f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); puts(""); }
namespace settings { Values now; std::wstring folder() { return L"assets\\"; } }
static int g_bad = 0;
#define NEED(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); ++g_bad; } } while (0)

// The layer of the imitation: one device for the whole program, lists from it, views written into memory.
static void* g_deviceTable[160]; static void* g_listTable[160];
struct Object { void** table; int refs; };
static Object g_device{g_deviceTable, 0};
static int g_asked = 0, g_lists = 0, g_resets = 0;
static unsigned long addRef(Object* o) { return ++o->refs; }
static unsigned long releaseDevice(Object* o) { return --o->refs; }
static unsigned long releaseList(Object* o) { if (--o->refs) return o->refs; --g_lists; delete o; return 0; }
static long createAllocator(void*, uint32_t, const void*, void** out) { ++g_lists; *out = new Object{g_listTable, 1}; return 0; }
static long createList(void*, uint32_t, uint32_t, void*, void*, const void*, void** out) { ++g_lists; *out = new Object{g_listTable, 1}; return 0; }
static long closeList(void*) { return 0; }
static long resetList(void*, void*, void*) { ++g_resets; return 0; }
static void blend(void*, const float*) {}
static void view(void*, const uint64_t* d, uint64_t h) {
    const uint64_t bits = uint64_t(uint32_t(d[1])) << 47 | d[0]; const uint32_t w[3] = {0x45495676u, uint32_t(bits), 1u << 30 | uint32_t(bits >> 32)};
    memcpy(reinterpret_cast<void*>(h), w, 12);
}
static long createDevice(void*, const uint32_t* params, const void* iid, void** out) {
    if (*params != 0x20004 || memcmp(iid, &__uuidof(ID3D12Device), 16)) return E_NOINTERFACE;
    ++g_asked, ++g_device.refs, *out = &g_device;
    return 0;
}
using Create = long (*)(void*, const uint32_t*, const void*, void**);
static Create g_before = nullptr;
static long otherMod(void* a, const uint32_t* p, const void* i, void** o) { return createDevice(a, p, i, o); }   // knows only the layer, not us

int main(int, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    const std::string how = argv[1];
    printf("---- %s\n", how.c_str());
    const bool late = how == "late" || how == "beside";
    for (void*& p : g_deviceTable) p = nullptr;
    g_deviceTable[1] = (void*)&addRef, g_deviceTable[2] = (void*)&releaseDevice, g_deviceTable[9] = (void*)&createAllocator, g_deviceTable[12] = (void*)&createList, g_deviceTable[17] = (void*)&view;
    g_listTable[1] = (void*)&addRef, g_listTable[2] = (void*)&releaseList, g_listTable[9] = (void*)&closeList, g_listTable[10] = (void*)&resetList, g_listTable[23] = (void*)&blend;

    uint8_t* const image = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x6800000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    void** const slot = reinterpret_cast<void**>(image + 0x6793C18);
    *slot = how == "foreign" ? reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "Sleep")) : reinterpret_cast<void*>(&createDevice);
    ComPtr<ID3D12Device> pc; ComPtr<ID3D12Resource> memory;
    const auto layer = [&] {   // the layer's own device, with memory on it
        ComPtr<IDXGIFactory4> f; ComPtr<IDXGIAdapter> warp;
        NEED(SUCCEEDED(CreateDXGIFactory2(0, IID_PPV_ARGS(&f))) && SUCCEEDED(f->EnumWarpAdapter(IID_PPV_ARGS(&warp))) && SUCCEEDED(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&pc))));
        D3D12_HEAP_PROPERTIES h{D3D12_HEAP_TYPE_DEFAULT}; D3D12_RESOURCE_DESC r{D3D12_RESOURCE_DIMENSION_BUFFER, 0, 256u << 20, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
        NEED(SUCCEEDED(pc->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &r, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&memory))));
    };
    const auto game = [&](void** d) { const uint32_t p[64] = {0x20004}; NEED(reinterpret_cast<Create>(*slot)(nullptr, p, &__uuidof(ID3D12Device), d) == 0); };
    void *device = nullptr, *old = nullptr;
    if (late) layer(), game(&device), createList(nullptr, 0, 0, nullptr, nullptr, nullptr, &old);
    if (how == "beside") {   // another mod came first and holds the call
        const HMODULE m = LoadLibraryW(L"build\\tests\\late_other.dll");
        NEED(m); if (!m) return 1;
        reinterpret_cast<void (*)(void*)>(GetProcAddress(m, "next"))(reinterpret_cast<void*>(&createDevice)), *slot = reinterpret_cast<void*>(GetProcAddress(m, "call"));
    }
    drawing::start(image, 1794606036u);
    Sleep(300);
    if (how == "normal") layer(), game(&device);
    if (how == "taken") *slot = reinterpret_cast<void*>(&otherMod), layer(), game(&device);
    Sleep(300);
    const int asked = g_asked;
    drawing::want();   // the scripts run
    alignas(32) uint8_t memoryOfViews[32];
    for (int i = 0; i < 600 && !(drawing::why() == nullptr && host::ready()) && gameside::standing() != gameside::Standing::Late; ++i) {   // the game goes on
        const uint64_t d[2] = {0x100000ull + uint64_t(i) * 256, 256};
        if (device) reinterpret_cast<decltype(&view)>(g_deviceTable[17])(device, d, reinterpret_cast<uint64_t>(memoryOfViews));
        Sleep(10);
    }
    const char* const why = drawing::why();
    printf("says: %s; asked %d times more, references %d\n", why ? why : "ready", g_asked - asked, g_device.refs);
    if (how == "foreign") {
        NEED(gameside::standing() == gameside::Standing::Late); NEED(why && strstr(why, "too late"));
    } else {
        NEED(!why); NEED(host::ready()); NEED(g_device.refs == 1); NEED(host::seen());
        NEED(g_asked - asked == (how == "normal" ? 0 : 2));
        NEED(g_lists == (late ? 1 : 0));   // the look left nothing behind
        if (old) {   // a list made before the mod is met too
            gameside::set(true);
            const auto entry = g_listTable[10];
            NEED(entry != (void*)&resetList); reinterpret_cast<decltype(&resetList)>(entry)(old, nullptr, nullptr); NEED(g_resets == 1);
        }
    }
    printf("%s: %d failures\n", how.c_str(), g_bad);
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), UINT(g_bad));   // the mod's thread never ends
}
