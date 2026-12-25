#include "game.h"

#include "buttons.h"
#include "guarded.h"
#include "menu.h"
#include "settings.h"

#include <xinput.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace {
// Two functions of the game that are not among the loader's: which person a reference names, and what thinks for it.
constexpr uint32_t kPedOf = 0x526E340, kMindOf = 0x4DA10F0, kMind = 0x9C, kBuild = 1794606036u;
bool askMind(const uint8_t* base, uint64_t* ref, bool* missing) {
    __try {
        const uint64_t ped = reinterpret_cast<uint64_t (*)(uint64_t*)>(base + kPedOf)(ref);
        *missing = ped && !reinterpret_cast<uint64_t (*)(uint32_t)>(base + kMindOf)(*reinterpret_cast<const uint32_t*>(ped + kMind));
        return true;
    } __except (guarded::fault(GetExceptionInformation())) {
        *missing = true;
        return false;
    }
}
// Is this really the version it says it is? The places that are called or relied on are compared by a sum (FNV-1a, 64 bits) of
// their first bytes; nothing of the game stands here. One that differs, and neither the calls nor the autosave byte are used.
uint8_t* knownBase() {
    static uint8_t* const base = [] {
        struct Place { uint32_t at; size_t n; uint64_t sum; };
        static const Place places[] = {{0x028BBB70, 7, 0x3E3841BCD19AA7F3ull}, {0x028BBB80, 7, 0xFD1304A5E00ECE2Dull}, {0x044817F0, 13, 0x9F51B6CBA943938Bull}, {kPedOf, 32, 0x2C4E162883DEA8ADull}, {kMindOf, 32, 0xD2E07C8E644EF0FEull}};
        uint8_t* const b = getGameVersion() == kBuild ? static_cast<uint8_t*>(getGameBase()) : nullptr;
        bool same = b != nullptr;
        for (const Place& p : places) {
            uint64_t h = 0xCBF29CE484222325ull;
            if (same && guarded::readable(uint64_t(b + p.at), p.n)) for (size_t i = 0; i < p.n; ++i) h = (h ^ b[p.at + i]) * 0x100000001B3ull;
            same = same && h == p.sum;
        }
        logf("game: %s", same ? "the known version, place by place" : "not the known version in every place: the autosave is left alone, and so are all people");
        return same ? b : nullptr;
    }();
    return base;
}
template <class Fill, class Take> bool listed(Fill fill, Take take) {
    alignas(16) uint64_t buf[8] = {};
    fill(reinterpret_cast<Any>(buf));
    if (!guarded::readable(buf[0], 0x30)) return false;
    const uint64_t* q = reinterpret_cast<const uint64_t*>(buf[0]);
    const uint64_t n = q[2];
    if (n > 512 || (n && !guarded::readable(buf[0] + 0x28, size_t(n) * 16))) return false;
    for (uint64_t i = 0; i < n; ++i) {
        Entity e;
        e.a = q[5 + i * 2], e.b = q[6 + i * 2];
        if (e.valid()) take(e);
    }
    return true;
}
float apart(Vector3 a, Vector3 b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z)); }
template <class Fill, class Kind> std::vector<Entity> around(float radius, int most, Entity but, Fill fill, Kind kind) {
    std::vector<std::pair<float, Entity>> found;
    const Vector3 c = game::coords(game::me());
    listed(fill, [&](const Entity& e) {
        if (e == but || !game::exists(e) || !kind(e)) return;
        const float d = apart(game::coords(e), c);
        if (d <= radius) found.push_back({d, e});
    });
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<Entity> out;
    for (const auto& f : found) if (int(out.size()) < most) out.push_back(f.second);
    return out;
}
}  // namespace

namespace game {
Ped me() { return PLAYER::PLAYER_PED_ID(); }
Vehicle vehicle() { return PED::GET_VEHICLE_PED_IS_USING(me(), FALSE); }
bool exists(const Entity& e) { return e.valid() && ENTITY::DOES_ENTITY_EXIST(e); }
Vector3 vec(float x, float y, float z) { return Vector3{x, y, z, 0.f}; }
Vector3 coords(const Entity& e) { return ENTITY::GET_ENTITY_COORDS(e, FALSE); }
float heading(const Entity& e) { return ENTITY::GET_ENTITY_HEADING(e); }
void teleport(const Entity& e, Vector3 p) { ENTITY::SET_ENTITY_COORDS(e, p, FALSE, FALSE, FALSE, FALSE, -1.0f); }
bool missionRuns() { return vh::invoke<BOOL>(0xDDDB538E4C474272ull) != FALSE; }
// The game's own "no autosave" byte. When the game writes it meanwhile, that is what it gets back at the end.
void holdSaves(bool hold) {
    static uint8_t* const byte = [] { uint8_t* const b = knownBase(); return b && guarded::writable(uint64_t(b + 0x078B27F1), 1) ? b + 0x078B27F1 : nullptr; }();
    constexpr uint8_t kOurs = 1;
    static bool held = false;
    static uint8_t before = 0;
    if (!byte || (!hold && !held)) return;
    if (hold) {
        if (!held || *byte != kOurs) before = *byte;
        *byte = kOurs;
        if (!held) logf("autosave: waits while you are the dragon");
    } else {
        if (*byte == kOurs) *byte = before;
        logf("autosave: as before");
    }
    held = hold;
}
bool has(uint64_t id) {
    static std::vector<std::pair<uint64_t, bool>> known;
    for (const auto& k : known) if (k.first == id) return k.second;
    known.emplace_back(id, nativeExists(id) != FALSE);
    return known.back().second;
}
bool mindless(const Entity& e) {
    static const uint8_t* const base = knownBase();
    if (!base) return true;
    if (!e.a) return false;
    alignas(16) uint64_t ref[2] = {e.a, e.b};
    bool missing = false;
    askMind(base, ref, &missing);
    return missing;
}
std::vector<Ped> nearbyPeds(float radius, int most) {
    const Ped self = me();
    if (!self.valid() || !has(0x8173B594DC070A03ull)) return {};
    return around(radius, most, self, [&](Any b) { PED::GET_PED_NEARBY_PEDS(self, b, -1); }, [](const Entity& e) { return ENTITY::IS_ENTITY_A_PED(e) && !PED::IS_PED_A_PLAYER(e); });
}
std::vector<Vehicle> nearbyVehicles(float radius, int most) {
    const Ped self = me();
    if (!self.valid() || !has(0x05DEF27D30079634ull)) return {};
    return around(radius, most, vehicle(), [&](Any b) { PED::GET_PED_NEARBY_VEHICLES(self, b); }, [](const Entity& e) { return ENTITY::IS_ENTITY_A_VEHICLE(e) != FALSE; });
}
}  // namespace game

namespace util {
double now() {
    static const double tick = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1.0 / double(f.QuadPart); }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return double(c.QuadPart) * tick;
}
uint32_t joaat(const char* s) {
    uint32_t h = 0;
    for (; *s; ++s) h += uint8_t(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s), h += h << 10, h ^= h >> 6;
    h += h << 3, h ^= h >> 11;
    return h + (h << 15);
}
std::string fmt(const char* f, ...) {
    char b[1024];
    va_list a;
    va_start(a, f), vsnprintf(b, sizeof b, f, a), va_end(a);
    return b;
}
void log(const char* f, ...) {
    char b[1400];
    va_list a;
    va_start(a, f), vsnprintf(b, sizeof b, f, a), va_end(a);
    logf("%s", b);
}
bool notify(const char* f, ...) {
    char b[512];
    va_list a;
    va_start(a, f), vsnprintf(b, sizeof b, f, a), va_end(a);
    logf("on screen: %s", b);
    if (strlen(b) <= 48) showNotification(b);   // the loader's box holds one short line
    else menu::hint(b, 9.0);
    return true;
}
std::vector<std::string> split(const std::string& s, char by) {
    std::vector<std::string> out;
    size_t from = 0;
    for (;;) {
        const size_t to = s.find(by, from);
        out.push_back(s.substr(from, to == std::string::npos ? to : to - from));
        if (to == std::string::npos) return out;
        from = to + 1;
    }
}
}  // namespace util

namespace keys {
namespace {
// The keys come from the loader's own reading: while a menu keeps the keyboard from the game, Windows' key state is
// answered with "nothing pressed" in the whole process. Controller buttons arrive the same way.
bool g_held[256], g_new[256];
int g_hits[256];
void onKey(DWORD k, WORD, BYTE, BOOL, BOOL, BOOL, BOOL isUp) {   // called by the loader between two runs of this script
    if (k >= 256) return;
    g_held[k] = !isUp;
    if (!isUp) ++g_hits[k];
}
bool inFront() {
    const HWND w = GetForegroundWindow();
    DWORD pid = 0;
    if (w) GetWindowThreadProcessId(w, &pid);
    return w && pid == GetCurrentProcessId();
}
}  // namespace
void start() {
    keyboardHandlerUnregister(onKey);
    memset(g_held, 0, sizeof g_held), memset(g_hits, 0, sizeof g_hits);
    keyboardHandlerRegister(onKey);
}
void frame() { for (int k = 0; k < 256; ++k) g_new[k] = g_hits[k] > 0, g_hits[k] = 0; }   // a tap shorter than a picture counts too
bool down(int vk) { return vk > 0 && vk < 256 && (g_held[vk] || g_new[vk]); }
bool pressed(int vk) { return vk > 0 && vk < 256 && g_new[vk]; }
int anyPressed() {
    for (int k : buttons::keys()) if (pressed(k)) return k;
    return 0;
}
bool pad(Pad* out) {
    using Hooked = BOOL (*)(void*);
    using Direct = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
    static const Hooked hooked = [] { const HMODULE m = GetModuleHandleW(L"ViceHook.dll"); return m ? reinterpret_cast<Hooked>(GetProcAddress(m, "getPadState")) : nullptr; }();
    static const Direct direct = [] { const HMODULE m = hooked ? nullptr : LoadLibraryExW(L"xinput1_4.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); return m ? reinterpret_cast<Direct>(GetProcAddress(m, "XInputGetState")) : nullptr; }();
    static_assert(sizeof(Pad) == sizeof(XINPUT_GAMEPAD), "the same layout");
    *out = Pad{};
    if (!inFront()) return false;
    if (hooked) return hooked(out) != FALSE;
    static DWORD missing[4] = {};
    for (DWORD i = 0; direct && i < 4; ++i) {   // an empty slot is asked every two seconds only: asking it is slow
        const DWORD t = GetTickCount();
        if (missing[i] && t - missing[i] < 2000) continue;
        XINPUT_STATE s{};
        if (direct(i, &s) != ERROR_SUCCESS) { missing[i] = t | 1; continue; }
        missing[i] = 0;
        memcpy(out, &s.Gamepad, sizeof *out);
        // An older loader hides the D-pad, A and B here as well while a menu is open, but still reports them as keys.
        static const struct { int vk; uint16_t bit; } named[] = {{VK_GAMEPAD_A, 0x1000}, {VK_GAMEPAD_B, 0x2000}, {VK_GAMEPAD_DPAD_UP, 0x0001}, {VK_GAMEPAD_DPAD_DOWN, 0x0002}, {VK_GAMEPAD_DPAD_LEFT, 0x0004}, {VK_GAMEPAD_DPAD_RIGHT, 0x0008}};
        for (const auto& n : named) if (g_held[n.vk]) out->buttons |= n.bit;
        return true;
    }
    return false;
}
}  // namespace keys

namespace screen {
float aspect() {
    static float a = 16.f / 9.f;
    static ULONGLONG next = 0;
    if (const ULONGLONG t = GetTickCount64(); t >= next) {
        next = t + 500;
        const HWND w = GetForegroundWindow();
        DWORD pid = 0;
        RECT r{};
        if (w && GetWindowThreadProcessId(w, &pid) && pid == GetCurrentProcessId() && GetClientRect(w, &r) && r.right > 0 && r.bottom > 0) a = float(r.right) / float(r.bottom);
    }
    return a;
}
void rect(float x, float y, float w, float h, uint32_t c) { drawRect(x, y, w, h, c); }
void text(const std::string& s, float x, float middle, float size, uint32_t c, int align) {
    drawText(s.c_str(), x, middle - 0.74f * size, size, c, align);   // the middle of its capitals
}
}  // namespace screen
