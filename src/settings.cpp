#include "settings.h"

#include "buttons.h"
#include "log.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

extern HMODULE g_module;

namespace settings {
Values now;
bool firstStart = false;
namespace {
std::string g_trouble;
double g_saveAt = 0;
bool g_dirty = false;
FILETIME g_seen{};
struct Button { const char* name; int Values::*code; bool pad; const char* about; };
const Button kButtons[] = {
    {"menu_key", &Values::menuKey, false, "Key that opens the menu. Example: menu_key = Num 5"},
    {"menu_pad", &Values::menuPad, true, "Controller buttons that open the menu, held together. Example: menu_pad = LB + LS"},
    {"dragon_key", &Values::dragonKey, false, "Key that turns you into the dragon and back. Example: dragon_key = F13"},
    {"dragon_pad", &Values::dragonPad, true, "Controller buttons for the same. Example: dragon_pad = LB + D-pad left"},
};
struct Row { const char* name; float Values::*number; bool Values::*flag; int Values::*choice; float lo, hi; const char* about; };
const Row kRows[] = {
    {nullptr, nullptr, nullptr, nullptr, 0, 0, "The dragon"},
    {"size", &Values::size, nullptr, nullptr, 6, 25, "Metres from nose to tail, 6 to 25. Bigger is faster, heavier and turns wider."},
    {"speed", &Values::speed, nullptr, nullptr, 40, 250, "How fast it flies and runs, percent, 40 to 250."},
    {"turning", &Values::turning, nullptr, nullptr, 50, 200, "How quickly it turns, percent, 50 to 200."},
    {"keeps_height", nullptr, &Values::keepsHeight, nullptr, 0, 1, "It flaps by itself when you let go. 0: it sinks."},
    {"avoids_houses", nullptr, &Values::avoidsHouses, nullptr, 0, 1, "It turns away or pulls up before a wall."},
    {"lands_by_itself", nullptr, &Values::landsByItself, nullptr, 0, 1, "Low, slow and gliding, it puts its feet down without a button."},
    {"forward_climbs", nullptr, &Values::forwardClimbs, nullptr, 0, 1, "Swaps up and down on the left stick in the air."},
    {nullptr, nullptr, nullptr, nullptr, 0, 0, "Fire and wind"},
    {"fire_reach", &Values::fireReach, nullptr, nullptr, 40, 200, "Percent, 40 to 200. 100 is 25 metres for a dragon of 15."},
    {"fire_heat", &Values::fireHeat, nullptr, nullptr, 0, 300, "Percent, 0 to 300. How fast people and cars catch fire. 0: only a show."},
    {"fire_thickness", &Values::fireThickness, nullptr, nullptr, 40, 250, "Percent, 40 to 250."},
    {"fire_light", &Values::fireLight, nullptr, nullptr, 0, 300, "Percent, 0 to 300. How much it lights the street."},
    {"ground_burns", &Values::groundBurns, nullptr, nullptr, 0, 40, "Seconds the fires on the ground last, 0 to 40. 0: none."},
    {"cars_blow_up", nullptr, &Values::carsBlowUp, nullptr, 0, 1, "After some seconds in flames."},
    {"flame_style", nullptr, nullptr, &Values::flameStyle, 0, 2, "0 bursts, 1 stream, 2 both (fullest)."},
    {"flame_turn", nullptr, nullptr, &Values::flameTurn, 0, 2, "0, 1 or 2. Only if the fire goes up or sideways instead of forward: try the next one."},
    {"gust", &Values::gust, nullptr, nullptr, 0, 300, "Percent, 0 to 300. How far the wings throw people and cars."},
    {"gust_shape", nullptr, nullptr, &Values::gustShape, 0, 2, "0 by itself (ahead on the ground, all around in the air), 1 ahead, 2 all around."},
    {nullptr, nullptr, nullptr, nullptr, 0, 0, "Sound, picture, city"},
    {"sound", &Values::sound, nullptr, nullptr, 0, 100, "Roar, fire, wings and wind, percent, 0 to 100."},
    {"shake", &Values::shake, nullptr, nullptr, 0, 200, "How much the controller shakes, percent, 0 to 200."},
    {"camera_distance", &Values::cameraDistance, nullptr, nullptr, 60, 220, "Percent, 60 to 220."},
    {"numbers", nullptr, &Values::numbers, nullptr, 0, 1, "Speed and height at the bottom."},
    {"button_line", nullptr, &Values::buttonLine, nullptr, 0, 1, "The line with the buttons stays. 0: only for the first seconds."},
    {"police", nullptr, nullptr, &Values::police, 0, 1, "1 the police come for the dragon, 0 they stay out of it."},
    {"people_run", nullptr, &Values::peopleRun, nullptr, 0, 1, "People run away from the dragon."},
    {"can_be_hurt", nullptr, &Values::canBeHurt, nullptr, 0, 1, "Shots wear the dragon down; at the end you are human again. 0: nothing hurts it."},
    {nullptr, nullptr, nullptr, nullptr, 0, 0, "For fault reports"},
    {"measure", nullptr, &Values::measure, nullptr, 0, 1, "1: the log says how long the graphics card draws the dragon."},
};
std::wstring path() { return folder() + L"DragonMode.ini"; }
std::string number(float v) { char b[32]; snprintf(b, sizeof b, "%g", double(v)); return b; }
std::string valueOf(const Values& v, const Row& r) { return r.number ? number(v.*r.number) : r.flag ? (v.*r.flag ? "1" : "0") : std::to_string(v.*r.choice); }
std::string valueOf(const Values& v, const Button& b) {
    const int c = v.*b.code;
    return !c ? "none" : b.pad ? buttons::padName(c) : buttons::keyName(c);
}
std::string trimmed(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
bool lines(std::vector<std::string>* out) {
    FILE* f = _wfopen(path().c_str(), L"rb");
    if (!f) return false;
    std::string all;
    char b[4096];
    for (size_t n; all.size() < 262144 && (n = fread(b, 1, sizeof b, f)) > 0;) all.append(b, n);
    fclose(f);
    if (all.compare(0, 3, "\xEF\xBB\xBF") == 0) all.erase(0, 3);
    for (size_t from = 0; from < all.size();) {
        const size_t to = std::min(all.find('\n', from), all.size());
        std::string s = all.substr(from, to - from);
        while (!s.empty() && s.back() == '\r') s.pop_back();
        out->push_back(s), from = to + 1;
    }
    return true;
}
std::string nameIn(const std::string& line) {
    const std::string s = trimmed(line);
    const size_t eq = s.find('=');
    return s.empty() || s[0] == ';' || s[0] == '#' || eq == std::string::npos ? "" : trimmed(s.substr(0, eq));
}
void remember() {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (GetFileAttributesExW(path().c_str(), GetFileExInfoStandard, &a)) g_seen = a.ftLastWriteTime;
}
void store(const std::vector<std::string>& all) {   // beside it first: a power cut never leaves half a file
    CreateDirectoryW(folder().c_str(), nullptr);
    const std::wstring part = path() + L".new";
    FILE* f = _wfopen(part.c_str(), L"wb");
    if (!f) return logf("settings: DragonMode.ini cannot be written");
    bool ok = true;
    for (const std::string& s : all) ok = fprintf(f, "%s\r\n", s.c_str()) >= 0 && ok;
    ok = fclose(f) == 0 && ok;
    if (!ok || !MoveFileExW(part.c_str(), path().c_str(), MOVEFILE_REPLACE_EXISTING)) logf("settings: DragonMode.ini cannot be written (error %lu)", GetLastError());
    remember();
}
std::vector<std::string> fresh(const Values& v) {
    std::vector<std::string> out = {"; Dragon Mode. Save this file and the change counts at once, also while you play. 1 is yes, 0 is no.", "; If something here is unreadable the normal value is used. Delete the file to start over.", "",
                                    "; ---- The buttons (easier: in the menu under Buttons) ----",
                                    "; Keys: F1 to F24, A to Z, 0 to 9, Delete, Home, End, Page Up, Page Down, Pause, Num 0 to Num 9, none.",
                                    "; Controller: two or more of View, Menu, LB, RB, LS, RS, D-pad up, D-pad down, D-pad left, D-pad right, A, B, X, Y with + between them, or none."};
    for (const Button& b : kButtons) out.push_back(std::string("; ") + b.about), out.push_back(std::string(b.name) + " = " + valueOf(v, b));
    for (const Row& r : kRows) {
        if (!r.name) { out.push_back(""), out.push_back(std::string("; ---- ") + r.about + " ----"); continue; }
        out.push_back(std::string("; ") + r.about), out.push_back(std::string(r.name) + " = " + valueOf(v, r));
    }
    return out;
}
int g_line = 0, g_bad = 0;
void bad(const std::string& text, const std::string& instead) {
    const bool readable = std::all_of(text.begin(), text.end(), [](char c) { return c >= ' ' && c <= '~'; });
    const std::string line = readable ? text.substr(0, 60) : "line " + std::to_string(g_line) + " is not text";
    if (++g_bad <= 10) logf("settings: not usable: %s; %s", line.c_str(), instead.c_str());
    if (g_trouble.empty()) g_trouble = "Dragon Mode: DragonMode.ini has a line that cannot be used: " + line + ". " + instead;
}
void read() {
    std::vector<std::string> all;
    if (!lines(&all)) return;
    Values v;
    const Values normal;
    g_line = g_bad = 0;
    for (const std::string& line : all) {
        ++g_line;
        const std::string name = nameIn(line), s = trimmed(line);
        if (name.empty()) {
            if (!s.empty() && s[0] != ';' && s[0] != '#' && s[0] != '[') bad(s, "It is left out.");
            continue;
        }
        const std::string text = trimmed(s.substr(s.find('=') + 1));
        const auto b = std::find_if(std::begin(kButtons), std::end(kButtons), [&](const Button& k) { return name == k.name; });
        if (b != std::end(kButtons)) {
            const int c = b->pad ? buttons::padFrom(text) : buttons::keyFrom(text);
            std::string why;
            if (c < 0 || (c > 0 && (b->pad ? buttons::padFits(c, &why) : buttons::keyFits(c, &why)) == buttons::Fit::No)) bad(s, "Using " + valueOf(normal, *b) + ".");
            else v.*b->code = c;
            continue;
        }
        const auto row = std::find_if(std::begin(kRows), std::end(kRows), [&](const Row& r) { return r.name && name == r.name; });
        char* end = nullptr;
        const float n = strtof(text.c_str(), &end);
        if (row == std::end(kRows)) { bad(s, "It is left out."); continue; }
        if (end == text.c_str() || !std::isfinite(n)) { bad(s, "Using " + valueOf(normal, *row) + "."); continue; }
        const float c = std::min(row->hi, std::max(row->lo, n));
        if (row->number) v.*row->number = c; else if (row->flag) v.*row->flag = c != 0; else v.*row->choice = int(c);
    }
    if (v.menuKey && v.menuKey == v.dragonKey) bad("menu_key and dragon_key are the same", "Using the normal keys."), v.menuKey = normal.menuKey, v.dragonKey = normal.dragonKey;
    if (v.menuPad && v.menuPad == v.dragonPad) bad("menu_pad and dragon_pad are the same", "Using the normal buttons."), v.menuPad = normal.menuPad, v.dragonPad = normal.dragonPad;
    if (!v.menuKey && !v.menuPad) bad("menu_key and menu_pad are both none", "Using " + valueOf(normal, kButtons[0]) + "."), v.menuKey = v.dragonKey == normal.menuKey ? VK_NEXT : normal.menuKey;
    if (g_bad > 10) logf("settings: %d lines are not usable", g_bad);
    now = v;
}
}  // namespace

std::wstring folder() {
    static const std::wstring at = [] {
        wchar_t p[1024] = {};
        GetModuleFileNameW(g_module, p, 1023);
        std::wstring s(p);
        return s.substr(0, s.find_last_of(L"\\/") + 1) + L"DragonMode\\";
    }();
    return at;
}
std::string trouble() {
    std::string s;
    s.swap(g_trouble);
    return s;
}
void touch() { g_dirty = true, g_saveAt = 0; }
void save() {   // only the values change: whatever else stands in the file stays
    g_dirty = false;
    std::vector<std::string> all;
    if (!lines(&all) || all.empty()) return store(fresh(now));
    const auto put = [&](const std::string& name, const std::string& value) {
        bool there = false;
        for (std::string& s : all) if (nameIn(s) == name) s = name + " = " + value, there = true;
        if (!there) all.push_back(name + " = " + value);
    };
    for (const Button& b : kButtons) put(b.name, valueOf(now, b));
    for (const Row& r : kRows) if (r.name) put(r.name, valueOf(now, r));
    store(all);
}
void look(double t) {
    static double next = 0;
    if (g_dirty) {
        if (!g_saveAt) g_saveAt = t + 1.0;
        else if (t >= g_saveAt) save();
        return;
    }
    if (t < next) return;
    next = t + 1.5;
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(path().c_str(), GetFileExInfoStandard, &a)) {
        firstStart = true;
        now = Values{};
        store(fresh(now));
        return;
    }
    if (!CompareFileTime(&a.ftLastWriteTime, &g_seen)) return;
    g_seen = a.ftLastWriteTime;
    read();
}
}  // namespace settings
