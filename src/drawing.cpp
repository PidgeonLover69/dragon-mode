#include "drawing.h"

#include "dragon_cell.h"
#include "log.h"
#include "render/gameside.h"
#include "render/host.h"
#include "settings.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <fstream>
#include <iterator>

extern HMODULE g_module;
Cell g_theCell{};

namespace drawing {
namespace {
std::atomic<bool> g_want{false};
std::atomic<const char*> g_failed{nullptr};
uint8_t* g_image = nullptr;
unsigned g_build = 0;
model::Body g_body;

std::wstring modelPath() { return settings::folder() + L"dragon.drg"; }

void tell(const model::Body& b) {
    Cell& c = g_theCell;
    c.bones = uint32_t(b.bones.size()), c.clipCount = uint32_t(std::min<size_t>(32, b.clips.size())), c.length = b.length;
    for (uint32_t i = 0; i < c.clipCount; ++i) c.names[i] = {b.clips[i].name, b.clips[i].seconds()};
    for (uint32_t i = 0; i < c.bones; ++i) c.boneNames[i] = b.bones[i].name;
}

bool load() {
    const ULONGLONG from = GetTickCount64();
    std::ifstream in(modelPath().c_str(), std::ios::binary);
    if (!in) return g_failed = "Dragon Mode: the file dragon.drg is missing. Unzip the download again.", false;
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
    std::string why;
    if (!model::read(std::move(bytes), &g_body, &why)) {
        logf("drawing: dragon.drg: %s", why.c_str());
        return g_failed = "Dragon Mode: the file dragon.drg is damaged. Unzip the download again.", false;
    }
    if (!host::load(g_body, &why)) {
        logf("drawing: the dragon was not loaded: %s", why.c_str());
        return g_failed = "Dragon Mode: the dragon could not be loaded onto the graphics card.", false;
    }
    logf("drawing: %zu bones, %zu clips, %zu pictures, %zu MB, loaded in %llu ms beside the game", g_body.bones.size(), g_body.clips.size(), g_body.textures.size(), g_body.file.size() >> 20, GetTickCount64() - from);
    g_body.file.clear(), g_body.file.shrink_to_fit();
    tell(g_body);
    gameside::show(&g_body);
    return true;
}

DWORD WINAPI worker(void*) {
    for (int i = 0; !g_want && gameside::standing() == gameside::Standing::Waiting; ++i) gameside::watch(g_image, g_build), Sleep(gameside::standing() == gameside::Standing::Waiting && i > 2000 ? 20 : 1);
    const bool late = gameside::standing() == gameside::Standing::Waiting;   // the scripts run, so the game has its device
    if (late) gameside::lookForDevice();
    if (gameside::standing() == gameside::Standing::Watching) {   // the game has its device, so the layer made one before
        logf("drawing: the game has its graphics device");
        for (int i = 0; i < 100 && !host::seen(); ++i) Sleep(1);
        if (!host::seen()) host::lookForDevice();
        logf("drawing: %s", host::card().c_str());
    }
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    while (!g_want) Sleep(100);
    for (int i = 0; i < 100 && gameside::standing() == gameside::Standing::Watching && !gameside::understood(); ++i) Sleep(20);   // its first views are read back
    if (!why() && host::seen()) {
        g_theCell.state = 1;
        const bool ok = load();
        // The programs are made now, not when the first dragon waits for them: the driver takes up to ten seconds or more beside the game.
        const ULONGLONG from = GetTickCount64();
        if (ok) {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
            host::scout(true);
            while (!host::prepared() && GetTickCount64() - from < 60000) host::work(), Sleep(15);
            host::scout(false);
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            logf("drawing: programs %s after %llu ms", host::prepared() ? "ready" : "not ready", GetTickCount64() - from);
        }
        g_theCell.state.store(ok ? 2 : 3, std::memory_order_release);
    } else {
        g_theCell.state = 3;
    }
    if (g_theCell.state != 2) return 0;
    for (;;) host::work(), Sleep(15);
}
}  // namespace

void start(void* image, unsigned build) {
    g_image = static_cast<uint8_t*>(image), g_build = build;
    gameside::watch(g_image, g_build);   // first: with a version of the game it does not know, nothing at all is watched
    if (gameside::standing() == gameside::Standing::Unknown) return logf("drawing: this version of the game is not known, nothing is watched");
    host::watchDevices();
    if (const HANDLE t = CreateThread(nullptr, 0, worker, nullptr, 0, nullptr)) CloseHandle(t);
}
void want() { g_want = true; }
const char* why() {
    if (g_failed) return g_failed;
    switch (gameside::standing()) {
        case gameside::Standing::Unknown: return "Dragon Mode: this version of the game is not supported, so the mod stays off.";
        case gameside::Standing::Late: return "Dragon Mode was loaded too late. Close the game and start it again.";
        case gameside::Standing::Waiting: return "Dragon Mode: not ready yet. Try again in a moment.";
        case gameside::Standing::Watching: break;
    }
    if (!host::seen() || !gameside::understood()) return "Dragon Mode: the dragon cannot be drawn on this setup, so the mod stays off.";
    return nullptr;
}
bool loading() { return !why() && g_theCell.state != 2; }
void set(bool on) {
    host::timing(settings::now.measure);
    host::track(on), gameside::set(on);
}
bool making() { return host::making(); }
unsigned drawn() { return host::drawn(host::Kind::Surface); }
std::string said() { return host::report() + "; " + gameside::report(); }
}  // namespace drawing
