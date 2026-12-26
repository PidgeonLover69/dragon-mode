// Dragon Mode: loaded by the script loader beside it. Starts the drawing part at once and the rest with the game's scripts.
#include "buttons.h"
#include "dragon.h"
#include "drawing.h"
#include "early.h"
#include "game.h"
#include "menu.h"
#include "settings.h"

#include <cstdarg>
#include <cstdio>

HMODULE g_module = nullptr;

void logf(const char* f, ...) {
    static SRWLOCK lock = SRWLOCK_INIT;
    static FILE* file = nullptr;
    static long written = 0;
    char b[1500];
    va_list a;
    va_start(a, f), vsnprintf(b, sizeof b, f, a), va_end(a);
    SYSTEMTIME t;
    GetLocalTime(&t);
    AcquireSRWLockExclusive(&lock);
    if (!file) CreateDirectoryW(settings::folder().c_str(), nullptr), file = _wfsopen((settings::folder() + L"DragonMode.log").c_str(), L"w", _SH_DENYWR);
    if (file && written < 4 << 20) written += fprintf(file, "[%02d:%02d:%02d.%03d] %s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, b), fflush(file);
    ReleaseSRWLockExclusive(&lock);
}

namespace {
// View opens the game's map as soon as it is pressed, and then every script stands still. So while View belongs to this mod
// (as a dragon, or when it was chosen for the menu), a short press of it alone sets it free for the next press.
// More than one mod may want View. One of them looks after the map: the one that made this event in the game's process.
bool ownsView(double now, bool wanted) {
    static HANDLE mine = nullptr;
    static double again = 0;
    if (!wanted) { if (mine) CloseHandle(mine), mine = nullptr; return false; }
    if (mine || now < again) return mine != nullptr;
    again = now + 0.5;
    mine = CreateEventW(nullptr, TRUE, FALSE, (L"Local\\view-button-" + std::to_wstring(GetCurrentProcessId())).c_str());
    if (mine && GetLastError() == ERROR_ALREADY_EXISTS) CloseHandle(mine), mine = nullptr;
    return mine != nullptr;
}
void mapWaits(double now, const keys::Pad& p, bool wanted) {
    static const uint32_t map[] = {0xE31C6A41u, 0x171910DCu, 0xC8722109u};
    static double since = 0, freeUntil = 0;
    static bool plain = false;
    if (!wanted) { since = freeUntil = 0; return; }
    if (now < freeUntil) return;
    if (p.buttons & 0x0020) {
        if (!since) since = now, plain = true;
        plain = plain && p.buttons == 0x0020 && p.leftTrigger < 60 && p.rightTrigger < 60;
    } else if (since) {
        if (plain && now - since < 0.35) freeUntil = now + 2.5, util::notify("View once more: the map");
        since = 0;
    }
    for (uint32_t c : map)
        for (int group : {0, 2}) PAD::DISABLE_CONTROL_ACTION(group, c, TRUE);
}
// LB opens the weapon wheel while it is held: it comes a moment later, so that a quick LB and D-pad does not flash it up.
void wheelWaits(double now, const keys::Pad& p, int held) {
    static const uint32_t wheel[] = {0xAC4BD4F1u, 0x972F8D1Eu, 0xCE303F91u};
    static double since = 0;
    if (!(p.buttons & 0x0100)) { since = 0; return; }
    if (!since) since = now;
    if (now - since < 0.22 || (held & 0x0100)) for (uint32_t c : wheel) PAD::DISABLE_CONTROL_ACTION(0, c, TRUE);
}
// The combination that is held now, the longer one when one is part of the other. 0: none.
int combination(int held) {
    const int menuPad = settings::now.menuPad, dragonPad = settings::now.dragonPad;
    const bool m = menuPad && (held & menuPad) == menuPad, d = dragonPad && (held & dragonPad) == dragonPad;
    if (m && d) return (menuPad & dragonPad) == dragonPad ? menuPad : dragonPad;
    return m ? menuPad : d ? dragonPad : 0;
}
void quiet() {   // while a new button is asked for, the buttons do nothing in the game
    static const uint32_t all[] = {0xD82E0BD2u, 0x4A903C11u, 0x4F444B42u, 0xD9D0E1C0u, 0xCEFD9220u, 0xDB096B85u, 0xDE794E3Eu, 0xB73BCA77u, 0xE6360A8Eu, 0xE30CD707u,
                                   0xB2F377E8u, 0x07CE1E61u, 0xF84FA74Fu, 0xAC4BD4F1u, 0x9959A6F0u, 0x4CF871D0u, 0xD2EE3B1Eu, 0x972F8D1Eu, 0xCEE12B50u};
    for (uint32_t c : all) for (int group : {0, 2}) PAD::DISABLE_CONTROL_ACTION(group, c, TRUE);
}
std::string program() {   // its name without the folder, and its version
    wchar_t path[MAX_PATH] = L"";
    GetModuleFileNameW(nullptr, path, MAX_PATH - 1);
    const wchar_t* const slash = wcsrchr(path, L'\\');
    char name[300] = "";
    WideCharToMultiByte(CP_UTF8, 0, slash ? slash + 1 : path, -1, name, sizeof name - 1, nullptr, nullptr);
    std::string s = name;
    const HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(16));
    const HGLOBAL h = r ? LoadResource(nullptr, r) : nullptr;
    const uint32_t* const w = h ? static_cast<const uint32_t*>(LockResource(h)) : nullptr;
    for (DWORD i = 0; w && i + 4 <= SizeofResource(nullptr, r) / 4; ++i)
        if (w[i] == 0xFEEF04BDu) { s += " " + std::to_string(w[i + 2] >> 16) + "." + std::to_string(w[i + 2] & 0xFFFF) + "." + std::to_string(w[i + 3] >> 16) + "." + std::to_string(w[i + 3] & 0xFFFF); break; }
    return s;
}
std::string opens() {
    const settings::Values& v = settings::now;
    const std::string k = v.menuKey ? buttons::keyName(v.menuKey) : "", p = v.menuPad ? buttons::padName(v.menuPad) : "";
    return k + (k.empty() || p.empty() ? "" : " or ") + p;
}

void scriptMain() {
    static unsigned runs = 0;
    const unsigned mine = ++runs;
    const uint32_t loader = getHookVersion();
    logf("Dragon Mode 1.0.5: scripts run%s, game build %u, loader %u.%u.%u, program %s", mine > 1 ? " again" : "", getGameVersion(), loader >> 16, loader >> 8 & 255, loader & 255, program().c_str());
    keys::start();
    if (mine > 1) menu::shut(), dragon::off();
    double last = util::now(), since = 0, hello = 0, armed = 0, started = 0, report = 0;
    int heldBefore = 0;
    unsigned drawnAt = 0;
    bool told = false, wants = false, menuHad = false, caught = false;
    while (mine == runs) {   // a newer one takes over
        const double now = util::now();
        const float dt = float(std::min(0.1, std::max(0.0, now - last)));
        last = now;
        settings::look(now);
        keys::frame();
        if (!hello && game::me().valid()) hello = now, drawing::want();
        const char* why = drawing::why();
        if (hello && !told && now - hello > 4.0) {
            told = true;
            if (why) util::notify("%s", why), logf("stays off: %s", drawing::said().c_str());
            else if (settings::firstStart) menu::hint(opens() + " opens the Dragon Mode menu. You can change this there under Buttons.", 14.0);
            else util::notify("Dragon Mode: %s opens the menu", opens().c_str());
        }
        if (told) if (const std::string t = settings::trouble(); !t.empty()) util::notify("%s", t.c_str());

        keys::Pad p;
        keys::pad(&p);
        const int used = settings::now.menuPad | settings::now.dragonPad;
        const bool viewUsed = (used & 0x0020) != 0 || dragon::running() || menu::catching();
        mapWaits(now, p, ownsView(now, !why && viewUsed));
        // Pressed together, not one long after the other: the D-pad has its own work in the weapon wheel.
        if (!(p.buttons & used)) since = 0;
        else if (!since) since = now;
        const int all = combination(p.buttons), held = all && (all == heldBefore || now - since < 0.7) ? all : 0;
        if (used & 0x0100) wheelWaits(now, p, held);
        if ((viewUsed && (p.buttons & 0x0020)) || held || (since > 0 && now - since < 0.7)) blockGameInput(VH_BLOCK_PAD_NAV);
        bool asked = false;
        if (menu::catching()) {
            quiet(), caught = true;
        } else {
            caught = caught && p.buttons;   // the new buttons are still down: they count from the next press on
            const bool fresh = held && held != heldBefore && !caught;
            if (keys::pressed(settings::now.menuKey) || (fresh && held == settings::now.menuPad)) menu::toggle();
            asked = keys::pressed(settings::now.dragonKey) || (fresh && held == settings::now.dragonPad);
        }
        heldBefore = held;
        // Also until the button that closed it is let go: the game never sees half a press.
        const bool letGo = !keys::down(VK_BACK) && !keys::down(settings::now.menuKey) && !(p.buttons & 0x2000);
        menuHad = menu::open() || (menuHad && !letGo);
        if (menuHad) blockGameInput(VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV);
        menu::tick(now, p);
        if (menu::askedDragon()) asked = true;
        if (asked && now >= armed) {
            armed = now + 0.5;
            if (dragon::running()) dragon::off();
            else if (why) util::notify("%s", why);
            else wants = true;
            if (wants && drawing::loading()) util::notify("Dragon Mode: the dragon is being loaded, a moment");
        }
        if (wants && !drawing::loading()) {
            wants = false;
            if (!drawing::why()) dragon::toggle(), started = now, drawnAt = drawing::drawn();
        }
        dragon::tick(now, dt);
        game::holdSaves(dragon::running());
        if (dragon::running()) {
            // never an unseen dragon: when no picture took it in the first seconds, the player is human again
            if (started && drawing::making()) started = now;   // the driver is still at work
            if (started && now - started > 6.0) {
                if (drawing::drawn() == drawnAt) {
                    logf("not drawn: %s", drawing::said().c_str());
                    dragon::off();
                    util::notify("Dragon Mode: the dragon cannot be drawn on this setup.");
                }
                started = 0;
            }
            if (now >= report) report = now + 20.0, logf("%s", drawing::said().c_str());
        } else {
            started = 0;
        }
        dragon::draw();
        menu::draw(now);
        WAIT(0);
    }
}
}  // namespace

static DWORD WINAPI startWhenKnown(void*) {
    early::wait([] { return getGameBase(); }, [] { return getGameVersion(); },
                [](void* image, unsigned build) { logf("Dragon Mode was loaded before the loader knew the game: starting now, build %u", build), drawing::start(image, build); }, [] { Sleep(5); });
    return 0;
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(module);
    // The loader can load all mods again while the game runs. The first copy stays with its entries and the loaded dragon,
    // so a later copy only lends its name to the script of the first.
    const HANDLE shared = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, 64, (L"Local\\dragon-mode-" + std::to_wstring(GetCurrentProcessId())).c_str());
    const bool later = shared && GetLastError() == ERROR_ALREADY_EXISTS;
    using Script = void (*)();
    Script* const first = shared ? static_cast<Script*>(MapViewOfFile(shared, FILE_MAP_WRITE, 0, 0, 64)) : nullptr;
    if (later && first && *first) {
        scriptRegister(module, *first);
        UnmapViewOfFile(first), CloseHandle(shared);
        return TRUE;
    }
    if (first) *first = scriptMain;
    g_module = module;
    HMODULE self = nullptr;   // entries of other tables lead here: it stays until the program ends
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&DllMain), &self);
    if (getGameBase() && getGameVersion()) drawing::start(getGameBase(), getGameVersion());
    else if (const HANDLE t = CreateThread(nullptr, 0, startWhenKnown, nullptr, 0, nullptr)) CloseHandle(t);   // the loader does not know the game yet
    scriptRegister(module, scriptMain);
    return TRUE;
}
