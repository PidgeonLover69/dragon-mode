#include "menu.h"

#include "buttons.h"
#include "dragon.h"
#include "drawing.h"
#include "settings.h"

#include <algorithm>
#include <functional>

namespace menu {
namespace {
using settings::now;
// ---- pages ---------------------------------------------------------------------------------------------------------
enum Page { Main, Hands, Flight, Fire, Looks, Pages };
struct Row {
    const char* label;
    std::string about;
    float* number = nullptr; float lo = 0, hi = 0, step = 0; const char* format = nullptr;
    bool* flag = nullptr;
    int* choice = nullptr; std::vector<const char*> words;
    int to = -1;
    std::function<void()> act;
    std::function<std::string()> shows;
};
struct Shown { const char* title; std::vector<Row> rows; };
bool g_open = false, g_asked = false;
int g_page = Main, g_row[Pages] = {}, g_top[Pages] = {};
constexpr int kMost = 13;

struct Catch { int* to = nullptr; bool pad = false, clean = false; std::string name; double from = 0, still = 0; int held = 0; } g_catch;
std::string g_note;
double g_noteUntil = 0, g_boxUntil = 0;
std::string g_box;
void note(const std::string& s) { g_note = s, g_noteUntil = util::now() + 6.0, util::log("menu: %s", s.c_str()); }

void begin(int* to, bool pad, const char* name) {
    g_catch = Catch{};
    g_catch.to = to, g_catch.pad = pad, g_catch.name = name, g_catch.from = util::now();
    g_noteUntil = 0;
}
void stop() { g_catch = Catch{}; }
void take(int code) {
    std::string why;
    const buttons::Fit fit = g_catch.pad ? buttons::padFits(code, &why) : buttons::keyFits(code, &why);
    if (fit == buttons::Fit::No) { note(why), g_catch.clean = false, g_catch.held = 0, g_catch.from = util::now(); return; }
    int& other = g_catch.pad ? (g_catch.to == &now.menuPad ? now.dragonPad : now.menuPad) : (g_catch.to == &now.menuKey ? now.dragonKey : now.menuKey);
    const std::string name = g_catch.pad ? buttons::padName(code) : buttons::keyName(code);
    if (code == other) { note(name + " is already taken by this mod, please take another"), g_catch.clean = false, g_catch.held = 0, g_catch.from = util::now(); return; }
    *g_catch.to = code;
    settings::touch();
    note(fit == buttons::Fit::Shared ? g_catch.name + ": " + why : g_catch.name + " is now " + name);
    stop();
}
void catchTick(double t, const keys::Pad& p) {
    const bool escape = keys::pressed(VK_ESCAPE);
    if (escape || t - g_catch.from > 15.0) { note("Nothing was changed"); return stop(); }
    // Until everything is let go nothing counts: Enter or A that started this is still down.
    if (!g_catch.clean) {
        g_catch.clean = !p.buttons && t - g_catch.from > 0.15;
        return;
    }
    if (!g_catch.pad) {
        if (p.buttons & 0x2000) { note("Nothing was changed"); return stop(); }
        if (const int k = keys::anyPressed()) take(k);
        return;
    }
    if (p.buttons != g_catch.held) {
        if (!p.buttons && g_catch.held == 0x2000) { note("Nothing was changed"); return stop(); }   // B alone
        g_catch.held = p.buttons, g_catch.still = t;
    } else if (g_catch.held && (g_catch.held & (g_catch.held - 1)) && t - g_catch.still > 0.6) {
        take(g_catch.held);
    }
}

Row link(const char* l, int to, const char* about) { Row r{l, about}; r.to = to; return r; }
Row real(const char* l, float* v, float lo, float hi, float step, const char* f, const char* about) { Row r{l, about}; r.number = v, r.lo = lo, r.hi = hi, r.step = step, r.format = f; return r; }
Row flag(const char* l, bool* v, const char* about) { Row r{l, about}; r.flag = v; return r; }
Row list(const char* l, int* v, std::vector<const char*> w, const char* about) { Row r{l, about}; r.choice = v, r.words = std::move(w); return r; }
Row info(const char* l, const char* about, std::function<std::string()> v) { Row r{l, about}; r.shows = std::move(v); return r; }
Row bind(const char* l, int* v, bool pad, const char* about) {
    Row r{l, about};
    r.act = [=] { begin(v, pad, l); };
    r.shows = [=] {
        if (g_catch.to == v) return std::string(pad ? "hold the buttons" : "press a key");
        const std::string s = pad ? buttons::padName(*v) : buttons::keyName(*v);
        return s.empty() ? std::string("none") : s;
    };
    return r;
}
std::string body() {
    if (const char* why = drawing::why()) { (void)why; return "not on this setup"; }
    return drawing::loading() ? "loading" : "ready";
}
std::vector<Shown>& pages() {
    static std::vector<Shown> all = [] {
        std::vector<Shown> v(Pages);
        const auto key = [](const char* what, const char* how, const char* button) { return info(what, how, [button] { return std::string(button); }); };
        Row become{"Become the Dragon", "You turn into a dragon where you stand, outdoors and on foot. Again: yourself on your feet below it. Not in missions."};
        become.act = [] { g_asked = true; };
        become.shows = [] { return dragon::running() ? std::string("Human Again") : std::string(); };
        v[Main] = {"Dragon", {become,
            real("Size", &now.size, 6, 25, 1, "%.0f m", "From nose to tail. Bigger is faster, heavier and turns wider. Changes while you fly."),
            info("Its Body", "Whether this mod can draw the dragon here. If not, it stays off.", body),
            link("Buttons", Hands, "Change the menu button here, and see what each button does."),
            link("Flight", Flight, "Speed, turning, how much it does by itself."),
            link("Fire and Wind", Fire, "Reach, heat, what burns, the gust."),
            link("Look and City", Looks, "Camera, sound, police, people."),
            info("Now", "Speed, height, what it did.", [] { return dragon::state(); })}};
        Row normal{"Reset to Default", "Menu key, dragon key and both controller combinations as they came."};
        normal.act = [] {
            const settings::Values d;
            now.menuKey = d.menuKey, now.menuPad = d.menuPad, now.dragonKey = d.dragonKey, now.dragonPad = d.dragonPad;
            settings::touch();
            note("The buttons are as they came: " + buttons::keyName(now.menuKey) + ", " + buttons::padName(now.menuPad));
        };
        v[Hands] = {"Buttons", {
            bind("Menu Key", &now.menuKey, false, "Opens this menu. Select it, then press the new key. Escape: leave it as it is."),
            bind("Menu Controller Buttons", &now.menuPad, true, "Opens this menu. Select it, then hold two or more buttons together for a moment. B alone: leave it as it is."),
            bind("Dragon Key", &now.dragonKey, false, "Becomes the dragon and yourself again. Select it, then press the new key. Escape: leave it as it is."),
            bind("Dragon Controller Buttons", &now.dragonPad, true, "Becomes the dragon and yourself again. Select it, then hold two or more buttons together for a moment. B alone: leave it as it is."),
            normal,
            key("Walk, Steer", "On the ground it goes where you push. In the air: left and right bank, forward dives, back climbs.", "Left Stick  /  W A S D"),
            key("Look and Aim", "The fire goes where the middle of the picture is.", "Right Stick  /  Mouse"),
            key("Run, Flap", "In the air: harder wing beats, faster and higher.", "RT  /  Shift"),
            key("Glide, Brake", "A little: glide. All the way: brake until it hovers. While hovering: down.", "LT  /  Ctrl"),
            key("Take Off, Land", "It lands on whatever lies below: street, roof, sea. Again while landing: up again.", "A  /  Space"),
            key("Fire", "Hold it.", "B or RB  /  Left Mouse"),
            key("Gust", "The wings push everything away.", "X  /  F"),
            key("Roar", "Everybody runs.", "Y  /  R"),
            key("Yourself Again", "Any time, also in the air. The dragon key and buttons above do it too. View alone, twice: the map.", "View + D-pad Down  /  H")}};
        v[Flight] = {"Flight", {
            real("Speed", &now.speed, 40, 250, 10, "%.0f%%", "How fast it flies and runs."),
            real("Turning", &now.turning, 50, 200, 10, "%.0f%%", "How quickly it banks and turns."),
            flag("Keeps Its Height", &now.keepsHeight, "Flaps by itself when you let go. Off: it sinks unless you hold RT."),
            flag("Avoids Houses", &now.avoidsHouses, "Turns away or pulls up before a wall."),
            flag("Lands by Itself", &now.landsByItself, "Low, slow and gliding: it puts its feet down without A."),
            flag("Forward Climbs", &now.forwardClimbs, "Swaps up and down on the left stick in the air.")}};
        v[Fire] = {"Fire and Wind", {
            real("Fire Reach", &now.fireReach, 40, 200, 10, "%.0f%%", "100% is 25 metres for a dragon of 15."),
            real("Fire Heat", &now.fireHeat, 0, 300, 10, "%.0f%%", "How fast people and cars catch fire and how much it hurts. 0: only a show."),
            real("Fire Thickness", &now.fireThickness, 40, 250, 10, "%.0f%%", "Size of the flames."),
            real("Fire Light", &now.fireLight, 0, 300, 10, "%.0f%%", "How much it lights the street."),
            real("Ground Burns", &now.groundBurns, 0, 40, 2, "%.0f s", "How long the fires on the ground and walls last, 14 at once. 0: none."),
            flag("Cars Blow Up", &now.carsBlowUp, "After some seconds in flames."),
            list("Flame Style", &now.flameStyle, {"Bursts", "Stream", "Both"}, "Which of the game's flame effects are used. Both is fullest and costs most."),
            list("Flame Turn", &now.flameTurn, {"A", "B", "C"}, "If the fire goes up or sideways instead of forward: try the next one."),
            real("Gust Force", &now.gust, 0, 300, 10, "%.0f%%", "How far it throws people and cars."),
            list("Gust Goes", &now.gustShape, {"By Itself", "Ahead", "All Around"}, "By itself: ahead on the ground, all around in the air.")}};
        v[Looks] = {"Look and City", {
            real("Camera Distance", &now.cameraDistance, 60, 220, 10, "%.0f%%", "It also moves back by itself with speed."),
            real("Pad Shake", &now.shake, 0, 200, 10, "%.0f%%", "Steps, landing, wings, roar."),
            real("Sound", &now.sound, 0, 100, 5, "%.0f%%", "Roar, fire, wings and wind. Made here, not from the game."),
            flag("Speed and Height", &now.numbers, "Small numbers at the bottom."),
            flag("Buttons on Screen", &now.buttonLine, "The line with the buttons stays. Off: only for the first seconds."),
            list("The Police", &now.police, {"Stay Out of It", "Come for You"}, "Stars you got as a dragon go when you are yourself again."),
            flag("People Run", &now.peopleRun, "From the dragon. From its fire and roar they run further."),
            flag("You Can Be Hurt", &now.canBeHurt, "Shots wear the dragon down; at the end you are yourself again. Off: nothing hurts it.")}};
        return v;
    }();
    return all;
}

// ---- keys -----------------------------------------------------------------------------------------------------------
struct Key { bool down = false, fired = false, first = false; double since = 0, next = 0; };
Key g_keys[6];   // up, down, left, right, pick, back
void keysTick(double t, const keys::Pad& p) {
    const bool is[6] = {keys::down(VK_UP) || (p.buttons & 0x0001) || p.ly > 16384, keys::down(VK_DOWN) || (p.buttons & 0x0002) || p.ly < -16384,
                        keys::down(VK_LEFT) || (p.buttons & 0x0004) || p.lx < -16384, keys::down(VK_RIGHT) || (p.buttons & 0x0008) || p.lx > 16384,
                        keys::down(VK_RETURN) || (p.buttons & 0x1000), keys::down(VK_BACK) || (p.buttons & 0x2000)};
    const bool combined = (p.buttons & (now.menuPad | now.dragonPad) & 0x01F0) != 0 && (p.buttons & 0xF00F);   // LB or the like is held: not for the menu
    for (int i = 0; i < 6; ++i) {
        Key& k = g_keys[i];
        const bool on = is[i] && !combined;
        k.first = on && !k.down, k.fired = false;
        if (k.first) k.fired = true, k.since = t, k.next = t + 0.32;
        else if (on && t >= k.next) k.fired = true, k.next = t + (t - k.since > 1.2 ? 0.030 : 0.075);
        k.down = on;
    }
}
void adjust(Row& r, int by) {
    if (r.number) *r.number = std::min(r.hi, std::max(r.lo, std::round((*r.number + float(by) * r.step) / r.step) * r.step));
    else if (r.flag) *r.flag = !*r.flag;
    else if (r.choice) *r.choice = (*r.choice + by + int(r.words.size())) % int(r.words.size());
    else return;
    settings::touch();
}
void navigate() {
    std::vector<Row>& rows = pages()[size_t(g_page)].rows;
    const int n = int(rows.size());
    int& at = g_row[g_page];
    if (g_keys[0].fired) at = at > 0 ? at - 1 : g_keys[0].first ? n - 1 : 0;
    if (g_keys[1].fired) at = at < n - 1 ? at + 1 : g_keys[1].first ? 0 : n - 1;
    int& top = g_top[g_page];
    top = std::max(std::min(top, at), at - kMost + 1);
    Row& r = rows[size_t(at)];
    if (g_keys[2].fired) adjust(r, -1);
    else if (g_keys[3].fired) adjust(r, 1);
    if (g_keys[4].first) {
        if (r.to >= 0) g_page = r.to;
        else if (r.act) r.act();
        else if (r.flag || r.choice) adjust(r, 1);
        return;
    }
    if (g_keys[5].first) { if (g_page != Main) g_page = Main; else shut(); }
}

// ---- the picture ---------------------------------------------------------------------------------------------------
constexpr uint32_t kFace = 0x120C0BEB, kDeep = 0x0B0706F5, kHead = 0xC4431CFF, kPicked = 0xC4431CD8, kText = 0xEDE6E2FF, kSoft = 0xB9ABA4FF, kWhite = 0xFFFFFFFF;
float wide(const std::string& s, float size) { return float(s.size()) * size * 0.50f / screen::aspect(); }
std::vector<std::string> wrapped(const std::string& s, float most, float size) {
    std::vector<std::string> out(1);
    for (const std::string& w : util::split(s, ' ')) {
        if (!out.back().empty() && wide(out.back() + " " + w, size) > most) out.emplace_back();
        out.back() += (out.back().empty() ? "" : " ") + w;
    }
    return out;
}
std::string valueOf(const Row& r) {
    if (r.shows) return r.shows();
    if (r.number) return util::fmt(r.format, double(*r.number));
    if (r.flag) return *r.flag ? "On" : "Off";
    if (r.choice) return r.words[size_t(std::max(0, std::min(int(r.words.size()) - 1, *r.choice)))];
    return r.to >= 0 ? ">" : "";
}
}  // namespace

bool open() { return g_open; }
bool catching() { return g_catch.to != nullptr; }
void toggle() {
    if (catching()) return;
    g_open = !g_open;
    if (g_open) g_page = Main, g_noteUntil = 0, g_boxUntil = 0;
    for (Key& k : g_keys) k.down = true, k.next = 1e18;   // what is held while it opens moves nothing
}
void shut() { g_open = false, stop(); }
bool askedDragon() { const bool a = g_asked; g_asked = false; return a; }
void hint(const std::string& line, double seconds) { g_box = line, g_boxUntil = util::now() + seconds; }

void tick(double t, const keys::Pad& p) {
    if (!g_open) return;
    if (catching()) { catchTick(t, p); for (Key& k : g_keys) k.down = true, k.next = 1e18; return; }
    keysTick(t, p);
    navigate();
}

void draw(double t) {
    const float a = screen::aspect();
    if (t < g_boxUntil) {
        const float size = 0.0215f, high = 0.030f;
        const std::vector<std::string> text = wrapped(g_box, 0.50f, size);
        float w = 0;
        for (const std::string& s : text) w = std::max(w, wide(s, size) + 0.03f);
        screen::rect(0.5f - 0.5f * w, 0.060f, w, 0.016f + high * float(text.size()), kFace);
        screen::rect(0.5f - 0.5f * w, 0.060f, w, 0.004f, kHead);
        for (size_t i = 0; i < text.size(); ++i) screen::text(text[i], 0.5f, 0.070f + high * (float(i) + 0.5f), size, kWhite, 1);
    }
    if (!g_open) return;
    const Shown& page = pages()[size_t(g_page)];
    const float x = 0.026f, w = 0.52f / a, pad = 0.014f / a, line = 0.0345f, size = 0.0195f;
    float y = 0.10f;
    screen::rect(x, y, w, 0.058f, kHead);
    screen::text(g_page == Main ? "Dragon Mode" : page.title, x + pad, y + 0.029f, 0.030f, kWhite, 0);
    y += 0.058f;
    const int n = int(page.rows.size()), top = g_top[g_page], shown = std::min(kMost, n);
    screen::rect(x, y, w, line * float(shown) + 0.008f, kFace);
    y += 0.004f;
    for (int i = top; i < top + shown; ++i, y += line) {
        const Row& r = page.rows[size_t(i)];
        const bool on = i == g_row[g_page];
        if (on) screen::rect(x, y, w, line, kPicked);
        const std::string value = valueOf(r);
        screen::text(r.label, x + pad, y + 0.5f * line, size, on ? kWhite : kText, 0);
        const bool turns = on && (r.number || r.choice || r.flag);
        screen::text(turns ? "<  " + value + "  >" : value, x + w - pad, y + 0.5f * line, size, on ? kWhite : kSoft, 2);
    }
    y += 0.004f;
    if (n > shown) {
        const float h = line * float(shown);
        screen::rect(x + w - 0.0035f / a, y - 0.004f - h + h * float(top) / float(n), 0.0035f / a, h * float(shown) / float(n), kHead);
    }
    const Row& r = page.rows[size_t(g_row[g_page])];
    std::string about = r.about;
    if (catching()) about = g_catch.pad ? "Hold the new buttons together for a moment. B alone or Escape: leave it as it is." : "Press the new key. Escape or B: leave it as it is.";
    if (&r == &pages()[Main].rows[0] && drawing::why()) about = drawing::why();
    std::vector<std::string> text = wrapped(about, w - 2 * pad, 0.0170f);
    const size_t first = text.size();
    if (t < g_noteUntil) for (const std::string& s : wrapped(g_note, w - 2 * pad, 0.0170f)) text.push_back(s);
    const float tall = 0.0235f * float(text.size()) + 0.012f;
    screen::rect(x, y, w, tall + 0.026f, kDeep);
    screen::rect(x, y, w, 0.0015f, kHead);
    y += 0.006f;
    for (size_t i = 0; i < text.size(); ++i, y += 0.0235f) screen::text(text[i], x + pad, y + 0.01175f, 0.0170f, i < first ? kText : 0xFFC36BFF, 0);
    y += 0.006f;
    screen::text("Arrows or D-pad: move, change     Enter or A: pick     Backspace or B: back", x + pad, y + 0.012f, 0.0145f, kSoft, 0);
}
}  // namespace menu
