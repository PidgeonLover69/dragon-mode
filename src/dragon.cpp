// The dragon as the player has it: buttons, flight, fire, wind, people, sound, camera, and the way back.
//   dragon_core.h    flight, ground, camera, clips, flame, gust, voice: no game in it
//   dragon_cell.h    what the drawing part reads
//   this file        what the game is asked: rays, fire, damage, wind, people, stars, buttons
// The player is hidden inside the trunk and moved along; end() puts him or her on free ground, in every case.
#include "dragon.h"
#include "buttons.h"
#include "dragon_cell.h"
#include "dragon_core.h"
#include "drawing.h"
#include "game.h"
#include "menu.h"
#include "guarded.h"
#include "ground_wait.h"
#include "settings.h"
#include <mmsystem.h>
#undef near
#undef far

#include <atomic>
#include <cstring>
#include <set>

namespace dragon {
namespace {
using namespace core;

Vector3 gv(V3 v) { return game::vec(v.x, v.y, v.z); }
V3 v3(const Vector3& v) { return {v.x, v.y, v.z}; }
V3 where(const Entity& e) { return v3(game::coords(e)); }
float toGame(float rad) { return game::rotIsDegrees() ? rad * 57.2957795f : rad; }
float toRad(float v) { return game::rotIsDegrees() ? v * 0.01745329252f : v; }
float frand(float lo, float hi) { return lo + (hi - lo) * float(rand()) / float(RAND_MAX); }
uint32_t key32(const char* s) { return util::joaat(s); }

// ---- choices: DragonMode.ini, read again whenever it is saved --------------------------------------------------------
// ---- state -----------------------------------------------------------------------------------------------------------
bool g_on = false;
int g_gen = 0;                     // jobs posted before the last end() do nothing
Ped g_me;
Flight g_f;
Camera g_cam;
Aim g_aim;
Flame g_flame;
Gust g_gust;
Player g_play;
Clips g_clips;
Voice g_voice;
In g_in;
Tune g_tune;
double g_from = 0;
float g_shown = 0, g_life = 1, g_waited = 0;
V3 g_start, g_dry, g_mouth, g_goal;
bool g_dryOk = false, g_hidden = false, g_cut = true, g_raised = false, g_hitSoon = false, g_pad = true, g_mortalOn = false, g_told = false;
int g_ownStars = 0, g_maxHealth = 0, g_health = 0, g_rays = 0, g_floors = 0, g_rayKind = 1;
int g_lit = 0, g_blown = 0, g_thrown = 0, g_simple = 0, g_fires = 0, g_rescues = 0;

// ---- the world, as the flight asks for it ----------------------------------------------------------------------------
bool sight(V3 a, V3 b, int what, const Entity& skip, V3* hit, V3* normal) {
    ++g_rays;
    const int h = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(gv(a), gv(b), what, skip, 7);
    alignas(16) uint64_t yes[2] = {}, end[2] = {}, n[2] = {}, e[2] = {};
    if (vh::invoke<uint32_t>(0xAEF704E212175383ull, h, yes, end, n, e, FALSE) != 2 || !(yes[0] & 0xFF)) return false;
    if (hit) memcpy(hit, end, sizeof(V3));
    if (normal) memcpy(normal, n, sizeof(V3));
    return true;
}
struct Title : World {
    bool ray(V3 a, V3 b, Hit* h) override { return hits(a, b, g_rayKind, h); }
    bool leaf(V3 a, V3 b, Hit* h) override { return hits(a, b, g_rayKind | 256, h); }
    static bool hits(V3 a, V3 b, int what, Hit* h) {
        if (!finite(a) || !finite(b)) return false;
        V3 at, n;
        if (!sight(a, b, what, g_me, &at, &n) || !finite(at)) return false;
        h->at = at, h->normal = finite(n) && len(n) > 0.5f ? unit(n) : unit(a - b), h->d = len(at - a);
        return true;
    }
    bool floor(V3 from, float* z) override {
        ++g_floors;
        alignas(16) float found[4] = {}, normal[4] = {};
        if (!finite(from) || !MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(gv(from), reinterpret_cast<Any>(found), reinterpret_cast<Any>(normal))) return false;
        if (!std::isfinite(found[0]) || std::fabs(found[0]) < 1e-6f || found[0] > from.z + 0.5f) return false;
        *z = found[0];
        return true;
    }
    bool water(V3 at, float* z) override {
        alignas(16) float h[4] = {};
        if (!finite(at) || !WATER::GET_WATER_HEIGHT_NO_WAVES(gv(at), reinterpret_cast<Any>(h)) || !std::isfinite(h[0])) return false;
        *z = h[0];
        return true;
    }
} g_world;

const char* blocked() {
    const Ped me = game::me();
    if (!game::exists(me)) return "no character to change right now";
    if (ENTITY::IS_ENTITY_DEAD(me)) return "you are dead";
    if (game::missionRuns()) return "a mission is running";
    if (STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS()) return "a character switch is going on";
    if (CAM::IS_SCREEN_FADED_OUT()) return "the screen is dark: wait a moment";
    if (game::vehicle().valid()) return "get out of the vehicle first";
    return nullptr;
}

// ---- the game's own effects, by name --------------------------------------------------------------------------------
constexpr uint64_t kOnce = 0xAEF262DAD70A4BA1ull, kLoop = 0x98DF1D7AC33CD18Cull;
enum Pack { Core, Exp, Veh, kPacks };
struct PackState { const char* name; bool asked = false, in = false; double look = 0; };
std::vector<PackState> g_pack = {{"ent_core"}, {"exp_core"}, {"veh_core"}};
const char* keep(const std::string& s) { static std::set<std::string> all; return all.insert(s).first->c_str(); }
int packOf(const std::string& name) {
    for (size_t i = 0; i < g_pack.size(); ++i) if (name == g_pack[i].name) return int(i);
    g_pack.push_back({keep(name)});
    return int(g_pack.size()) - 1;
}
bool packIn(int i, double now) {
    PackState& p = g_pack[i];
    if (p.in || now < p.look) return p.in;
    p.look = now + 0.25;
    if (!p.asked) p.asked = true, STREAMING::REQUEST_NAMED_PTFX_ASSET(key32(p.name));
    return p.in = STREAMING::HAS_NAMED_PTFX_ASSET_LOADED(key32(p.name)) != FALSE;
}
struct Puff { V3 at, turn; float size; int pack; const char* fx; };
std::vector<Puff> g_puffs;
float g_budget = 6;
int g_madeStyle = -1;
void puff(V3 at, float size, const char* fx = "ent_dst_dust", V3 turn = {}, int pack = Core) { if (g_puffs.size() < 32 && finite(at)) g_puffs.push_back({at, turn, clampf(size, 0.3f, 16.f), pack, fx}); }
void ring(V3 at, float r, int n, float size, const char* fx = "ent_dst_dust") {
    const float a = frand(0, 2 * kPi);
    for (int i = 0; i < n; ++i) puff(at + ahead(a + 2 * kPi * float(i) / float(n)) * r + V3{0, 0, 0.1f}, size, fx);
}
void puffsTick(double now, float dt) {
    g_budget = std::min(6.f, g_budget + 30.f * dt);
    for (int i = 0; i < 2 && !g_puffs.empty() && g_budget >= 1; ++i) {
        const Puff p = g_puffs.back();
        g_puffs.pop_back();
        if (!packIn(p.pack, now)) continue;
        g_budget -= 1;
        GRAPHICS::USE_PARTICLE_FX_ASSET(int(key32(g_pack[p.pack].name)));
        vh::invoke<int>(kOnce, int(key32(p.fx)), gv(p.at), gv(p.turn), p.size, FALSE, FALSE, FALSE, FALSE, 0);
    }
}
struct Loop { int h = 0; const char* fx = nullptr; float size = 0; double look = 0, retry = 0; bool asked = false; };
constexpr int kJets = 12;
Loop g_loop[kJets + 1];
int g_loopBad = 0;
void loopStop(Loop& l) {
    if (l.h) GRAPHICS::STOP_PARTICLE_FX_LOOPED(l.h, FALSE);
    l = Loop{};
}
struct Evo { const char* name = nullptr; float v = 0; };
void loopAt(Loop& l, int pack, const char* fx, V3 at, V3 turn, float size, double now, const Evo* evo = nullptr, int evos = 0) {
    if (!finite(at)) return;
    if (l.fx && l.fx != fx) loopStop(l);
    l.fx = fx, l.asked = true;
    if (l.h && now >= l.look) {
        l.look = now + 0.4;
        if (!GRAPHICS::DOES_PARTICLE_FX_LOOPED_EXIST(l.h)) l.h = 0;
    }
    if (l.h) {
        GRAPHICS::SET_PARTICLE_FX_LOOPED_OFFSETS(l.h, gv(at), gv(turn));
        if (std::fabs(size - l.size) > 0.06f * l.size) GRAPHICS::SET_PARTICLE_FX_LOOPED_SCALE(l.h, l.size = size);
        return;
    }
    if (now < l.retry || !packIn(pack, now)) return;
    l.retry = now + 0.3;
    GRAPHICS::USE_PARTICLE_FX_ASSET(int(key32(g_pack[pack].name)));
    l.h = vh::invoke<int>(kLoop, int(key32(fx)), gv(at), gv(turn), size, FALSE, FALSE, FALSE, FALSE, 0);
    l.size = size, l.look = now + 0.4;
    for (int i = 0; l.h && i < evos; ++i) GRAPHICS::SET_PARTICLE_FX_LOOPED_EVOLUTION(l.h, int(key32(evo[i].name)), evo[i].v, FALSE);
    if (!l.h && ++g_loopBad == 30) util::log("dragon: the game starts no loop of %s (30 tries)", fx);
}
void jetsStop() { for (int i = 0; i < kJets; ++i) loopStop(g_loop[i]); }
void loopsTick() {
    for (Loop& l : g_loop) {
        if (l.fx && !l.asked) loopStop(l);
        l.asked = false;
    }
}
void effectsOff() {
    for (Loop& l : g_loop) loopStop(l);
    for (PackState& p : g_pack) {
        if (p.asked) STREAMING::REMOVE_NAMED_PTFX_ASSET(key32(p.name));
        p.asked = p.in = false, p.look = 0;
    }
    g_puffs.clear();
}
// The jets in the effect files run from their middle along their own +Z (read: start and goal boxes of the flames).
V3 turnTo(V3 dir, char along = 'z') {   // y, n: effects made along their own +Y or -Y
    if (along == 'n') dir = dir * -1.f;
    const float yaw = yawOf(dir), pitch = pitchOf(dir);
    if (along == 'y' || along == 'n') return {pitch, 0, yaw};
    if (settings::now.flameTurn == 1) return {pitch, 0, yaw};
    if (settings::now.flameTurn == 2) return {0, -pitch, yaw + 0.5f * kPi};
    return {pitch - 0.5f * kPi, 0, yaw};
}

// ---- who is near, and who is left alone (the story's people and their cars never) ----------
bool fair(const Ped& p) {
    const uint32_t kind = ENTITY::GET_ENTITY_POPULATION_TYPE(p);
    return kind >= 1 && kind <= 5;
}
bool fairCar(const Vehicle& v) {
    const Ped d = VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1);
    if (d.valid() && !fair(d)) return false;
    return !ENTITY::IS_ENTITY_A_MISSION_ENTITY(v);
}
struct Near { Entity e; V3 at; bool car = false, simple = false, lit = false, done = false; float kg = 80, size = 0.9f, heat = 0; double litAt = 0, hurtAt = 0, pushed = 0; };
std::vector<Near> g_cars, g_folk;
size_t g_carNext = 0, g_folkNext = 0;
int g_scan = 0;
double g_nextScan = 0;
float massOf(const Entity& e, float d) {
    if (!game::nativeOk(0xA558E927B96DD88Cull)) return d;
    const float m = vh::invoke<float>(0xA558E927B96DD88Cull, e);
    return std::isfinite(m) && m > 0.05f && m < 200000.f ? m : d;
}
void refresh(std::vector<Near>* list, const std::vector<Entity>& found, bool cars) {
    std::vector<Near> next;
    next.reserve(found.size() + 8);
    for (const Entity& e : found) {
        const auto old = std::find_if(list->begin(), list->end(), [&](const Near& n) { return n.e == e; });
        if (old != list->end()) { next.push_back(*old); continue; }
        if (!e.valid() || e == g_me || !game::exists(e) || (cars ? !fairCar(e) : !fair(e))) continue;
        Near n;
        n.e = e, n.car = cars, n.at = where(e);
        if (cars) n.kg = massOf(e, 1500.f), n.size = clampf(2.2f * std::pow(n.kg / 1500.f, 0.33f), 1.4f, 5.f);
        else n.simple = game::mindless(e);
        next.push_back(n);
    }
    for (const Near& n : *list)  // a burning one that fell out of the list is followed to its end
        if (n.lit && !n.done && next.size() < 48 && std::none_of(next.begin(), next.end(), [&](const Near& o) { return o.e == n.e; })) next.push_back(n);
    *list = std::move(next);
}
void follow(std::vector<Near>* list, size_t* at, int n) {
    for (; n > 0 && !list->empty(); --n) {
        if (*at >= list->size()) *at = 0;
        Near& c = (*list)[*at];
        if (!game::exists(c.e)) { list->erase(list->begin() + long(*at)); continue; }
        c.at = where(c.e);
        ++*at;
    }
}
float seen() { return clampf(30.f + 2.5f * g_f.s.L + g_f.height, 40.f, 120.f); }
void scan(double now) {
    if (now >= g_nextScan) {
        g_nextScan = now + 0.16;
        if (++g_scan & 1) {
            const auto v = game::nearbyVehicles(seen(), 24);
            refresh(&g_cars, {v.begin(), v.end()}, true);
        } else {
            const auto p = game::nearbyPeds(seen(), 28);
            refresh(&g_folk, {p.begin(), p.end()}, false);
        }
    }
    follow(&g_cars, &g_carNext, 4), follow(&g_folk, &g_folkNext, 4);
}

// ---- fire ------------------------------------------------------------------------------------------------------------
constexpr uint32_t kPetrol = 0x517AB3F0u;
constexpr int kBlazes = 14;
struct Blaze { V3 at; double t0; };
std::vector<Blaze> g_blazes;
double g_nextBlaze = 0, g_nextScorch = 0, g_nextBang = 0;
// What the flame is made of: "pack:effect:where:at:metres:cover[:name=value,...]", several with ";". where: j along the jet, at is
// where it starts (a second letter y or n: the effect runs along its own +Y or -Y, not +Z) (0 the mouth, 1 the tip); t at the tip, h where it hits, both rising a little; o a one-shot every `at` seconds
// somewhere on the jet. metres is the effect's own length, cover how much of the jet it has to fill; below 0: that many metres.
struct Jet { int pack = 0; const char* fx = nullptr; char where = 'j', along = 'z'; float at = 0, metres = 1, cover = 1; Evo evo[4]; int evos = 0; double next = 0; };
std::vector<Jet> g_jets;
std::string g_jetsText;
void jetsRead(const std::string& text) {
    g_jets.clear(), g_jetsText = text;
    for (const std::string& one : util::split(text, ';')) {
        const std::vector<std::string> w = util::split(one, ':');
        if (w.size() < 6 || g_jets.size() >= size_t(kJets)) { if (!one.empty()) util::log("dragon: not a jet: %s", one.c_str()); continue; }
        Jet j;
        j.pack = packOf(w[0]), j.fx = keep(w[1]), j.where = w[2].empty() ? 'j' : w[2][0], j.along = w[2].size() > 1 ? w[2][1] : 'z';
        j.at = float(atof(w[3].c_str())), j.metres = std::max(0.1f, float(atof(w[4].c_str()))), j.cover = float(atof(w[5].c_str()));
        if (w.size() > 6)
            for (const std::string& e : util::split(w[6], ',')) {
                const size_t eq = e.find('=');
                if (eq != std::string::npos && j.evos < 4) j.evo[j.evos++] = {keep(e.substr(0, eq)), float(atof(e.c_str() + eq + 1))};
            }
        g_jets.push_back(j);
    }
}
#include "dragon_flames.h"
void blaze(V3 at, double now) {
    if (settings::now.groundBurns < 0.5f || now < g_nextBlaze || !finite(at)) return;
    for (const Blaze& b : g_blazes) if (len(b.at - at) < 3.f) return;
    g_nextBlaze = now + 0.12;
    if (int(g_blazes.size()) >= kBlazes) FIRE::STOP_FIRE_IN_RANGE(gv(g_blazes.front().at), 1.6f), g_blazes.erase(g_blazes.begin());
    FIRE::START_SCRIPT_FIRE(gv(at), 25.f, Any(0), 1.0f, 0);
    g_blazes.push_back({at, now});
    ++g_fires;
}
void blazesTick(double now) {
    if (g_blazes.empty() || now - g_blazes.front().t0 < double(settings::now.groundBurns)) return;
    FIRE::STOP_FIRE_IN_RANGE(gv(g_blazes.front().at), 1.6f);
    g_blazes.erase(g_blazes.begin());
}
Entity culprit() { return settings::now.police ? Entity(g_me) : Entity{}; }
bool mindless(Near& n) {   // it can change: people far off are made simple, near ones whole again
    n.simple = game::mindless(n.e);
    return n.simple;
}
void light(Near& n, double now) {
    n.lit = true, n.litAt = now;
    ++g_lit;
    FIRE::START_ENTITY_FIRE(n.e, 25.f, 0, 0);
}
void scorchPerson(Near& n, float k, float dt, double now) {
    n.heat += k * dt * settings::now.fireHeat / 100.f;
    if (n.heat < 0.08f || PED::IS_PED_IN_ANY_VEHICLE(n.e, FALSE, FALSE, FALSE)) return;
    if (mindless(n)) { if (!n.done) n.done = true, ++g_simple; return; }
    if (!n.lit) light(n, now);
    if (now < n.hurtAt) return;
    n.hurtAt = now + 0.3;
    if (!ENTITY::IS_ENTITY_DEAD(n.e)) PED::APPLY_DAMAGE_TO_PED(n.e, int(6.f + 26.f * k * settings::now.fireHeat / 100.f), -1, culprit(), FALSE, kPetrol);
}
void scorchCar(Near& n, float k, float dt, double now) {
    n.heat += k * dt * settings::now.fireHeat / 100.f / clampf(n.kg / 1500.f, 0.6f, 4.f);
    if (n.heat > 0.4f && !n.lit) light(n, now);
}
void carsBurn(double now) {
    for (Near& n : g_cars) {
        if (!n.lit || n.done || now < g_nextBang || (n.heat < 2.2f && now - n.litAt < 7.0)) continue;
        n.done = true;
        if (!settings::now.carsBlowUp || !game::exists(n.e) || ENTITY::IS_ENTITY_DEAD(n.e)) continue;
        g_nextBang = now + 0.35;
        VEHICLE::EXPLODE_VEHICLE(n.e, TRUE, FALSE, culprit());
        ++g_blown;
        return;
    }
}
void mouthNow(float dt);
struct Skid { V3 at, dir; float len = 0; } g_skid;   // what the fire does where it hits: it runs on along the street or the wall
float farNow() { return flameReach(g_f.s.L, settings::now.fireReach) * (1.f + clampf(len(g_f.v) / 60.f, 0.f, 0.9f)); }   // longer with speed
void fireTick(double now, float dt) {
    const float far = farNow();
    float clear = 1e9f;
    Hit h;
    if (g_in.fire || g_flame.heat > 0) {
        if (g_world.ray(g_mouth, g_mouth + g_aim.dir * (far + 1.f), &h)) clear = h.d;
    }
    g_flame.tick(g_in.fire, far, clear, dt);
    const float heat = g_flame.heat, out = g_flame.out;
    g_skid = Skid{};
    if (heat <= 0.05f) return;
    const V3 dir = g_aim.dir, turn = turnTo(dir);
    if (clear < out + 0.5f) {
        const V3 along = dir - h.normal * dot(dir, h.normal);
        g_skid.at = h.at + h.normal * 0.7f, g_skid.dir = unit(along), g_skid.len = clampf((far - clear) * 0.7f * (0.25f + 0.75f * len(along)), 0.f, far);
        if (len(along) < 0.05f) g_skid.len = 0;
    }
    if (g_jets.empty() || g_madeStyle != settings::now.flameStyle) g_madeStyle = settings::now.flameStyle, jetsRead(kFlames[settings::now.flameStyle]);
    const float big = settings::now.fireThickness / 100.f * std::pow(g_f.s.L / kMean, 0.4f), strong = 0.6f + 0.4f * heat;
    const V3 rise = unit(dir + V3{0, 0, 0.6f});
    const bool hits = clear < out + 0.5f;
    for (size_t i = 0; i < g_jets.size(); ++i) {
        Jet& j = g_jets[i];
        const float size = clampf((j.cover < 0 ? -j.cover : j.cover * out) / j.metres * big * strong, 0.25f, 14.f);
        if (j.where == 'j') {
            if (j.at * out < out - 0.5f) loopAt(g_loop[i], j.pack, j.fx, g_mouth + dir * (j.at * out), j.along == 'z' ? turn : turnTo(dir, j.along), size, now, j.evo, j.evos);
        } else if (j.where == 't') {
            if (!hits) loopAt(g_loop[i], j.pack, j.fx, g_mouth + dir * (j.at * out), turnTo(rise, j.along), size, now, j.evo, j.evos);
        } else if (j.where == 'h') {
            if (hits) loopAt(g_loop[i], j.pack, j.fx, g_skid.at + g_skid.dir * (j.at * g_skid.len), turnTo(g_skid.len > 1.f ? unit(g_skid.dir + h.normal * 0.35f) : h.normal, j.along), size, now, j.evo, j.evos);
        } else if (now >= j.next && heat > 0.3f) {
            j.next = now + std::max(0.03f, j.at);
            if (hits && g_skid.len > 2.f && frand(0, 1) < 0.4f) puff(g_skid.at + g_skid.dir * (frand(0.f, 0.7f) * g_skid.len), size, j.fx, turnTo(unit(g_skid.dir + h.normal * 0.15f)), j.pack);
            else puff(g_mouth + dir * (frand(0.f, 0.75f) * out), size, j.fx, turn, j.pack);
        }
    }
    if (settings::now.fireLight > 0)
        for (int i = 0; i < 3; ++i) {
            const float u = out * (0.12f + 0.38f * float(i)), flick = 0.8f + 0.2f * std::sin(float(std::fmod(now, 100.0)) * (31.f + 7.f * float(i)) + float(i));
            GRAPHICS::DRAW_LIGHT_WITH_RANGE(gv(g_mouth + dir * u + V3{0, 0, 0.4f}), 255, 140 - 14 * i, 46, (7.f + 5.f * float(i)) * std::sqrt(g_f.s.L / kMean) + 3.f, 9.f * heat * flick * settings::now.fireLight / 100.f);
        }
    if (clear < out + 0.5f && heat > 0.5f) blaze(h.at + h.normal * 0.15f, now);
    if (now < g_nextScorch) return;
    const float step1 = 0.1f;
    g_nextScorch = now + step1;
    Flame skid = g_flame;
    skid.out = g_skid.len, skid.reach = 1.5f * g_skid.len, skid.heat *= 0.8f;
    if (heat > 0.5f && g_skid.len > 3.f) {
        float z = 0, sea = 0;
        const V3 p = g_skid.at + g_skid.dir * (g_skid.len * frand(0.3f, 0.95f));
        if (g_world.floor(p + V3{0, 0, 1.f}, &z) && p.z - z < 2.f && !(g_world.water({p.x, p.y, z}, &sea) && sea > z)) blaze({p.x, p.y, z + 0.05f}, now);
    } else if (heat > 0.5f) {
        const float u = out * frand(0.45f, 1.f);
        const V3 p = g_mouth + dir * u;
        float z = 0, sea = 0;
        if (g_world.floor(p + V3{0, 0, 0.5f}, &z) && p.z - z < Flame::wide(u) + 0.4f && !(g_world.water({p.x, p.y, z}, &sea) && sea > z)) blaze({p.x, p.y, z + 0.05f}, now);
    }
    for (std::vector<Near>* list : {&g_folk, &g_cars})
        for (Near& n : *list) {
            const V3 d = n.at - g_mouth;
            const float along = dot(d, dir);
            const bool first = along > -8.f && along < out + 8.f && len(d - dir * along) < 12.f, second = g_skid.len > 1.f && len(n.at - g_skid.at) < g_skid.len + 8.f;
            if ((!first && !second) || !game::exists(n.e)) continue;
            n.at = where(n.e);
            const float k = std::max(g_flame.at(g_mouth, dir, n.at, n.size), second ? skid.at(g_skid.at, g_skid.dir, n.at, n.size) : 0.f);
            if (k > 0) n.car ? scorchCar(n, k, step1, now) : scorchPerson(n, k, step1, now);
        }
}

// ---- wind -----------------------------------------------------------------------------------------------------------
void knock(Near& n, V3 v) {
    if (!mindless(n)) TASK::TASK_KNOCKED_OUT(n.e, 2200, FALSE);
    ENTITY::SET_ENTITY_VELOCITY(n.e, gv(v));
}
void toss(Near& n, V3 v, double now) {
    n.pushed = now;
    ++g_thrown;
    ENTITY::SET_ENTITY_VELOCITY(n.e, gv(v3(vh::invoke<Vector3>(0x95BE623A0D24F67Eull, n.e, FALSE)) * 0.5f + v));
    const float l = std::min(3.f, 0.22f * len(v));
    ENTITY::SET_ENTITY_ANGULAR_VELOCITY(n.e, gv({frand(-l, l), frand(-l, l), frand(-l, l)}));
}
int g_set = 0;
bool stands(const Entity& e) { return vh::invoke<BOOL>(0x5F09479E79B97520ull, e) != FALSE; }
void things(double) {   // loose things: one look when the wind starts, at most 40 of them fly. A new speed wakes a loose one at once; what is fixed stands on and does not count
    const uint64_t needs[] = {0xCCDFF9A55E50E9F7ull, 0xF6411EB9DF5B40F1ull, 0xF9ACE1E1A64A83B4ull, 0xF05489EDD8A5D1D3ull, 0x2B1050F111FB3F50ull, 0xEFAB646D8ED43960ull, 0x5F09479E79B97520ull};
    for (uint64_t id : needs) if (!game::nativeOk(id)) return;
    if (!g_set) g_set = ITEMSET::CREATE_ITEMSET(TRUE);
    if (!g_set) return;
    const int n = ENTITY::_GET_ENTITIES_NEAR_POINT(gv(g_gust.at), g_gust.reach, g_set, 3);
    for (int i = 0, flying = 0; i < n && flying < 40; ++i) {
        const Entity e = MISC::_GET_ENTITY_FROM_ITEM(ITEMSET::GET_INDEXED_ITEM_IN_ITEMSET(i, g_set));   // the place in the list first, then the list
        if (!e.valid() || !game::exists(e) || ENTITY::IS_ENTITY_ATTACHED(e) || (ENTITY::IS_ENTITY_A_MISSION_ENTITY(e))) continue;
        const float kg = massOf(e, 60.f);
        const V3 v = kg < 3000.f ? g_gust.push(where(e), kg) : V3{};
        if (len(v) > 0.8f) ENTITY::SET_ENTITY_VELOCITY(e, gv(v)), flying += !stands(e);
    }
    ITEMSET::DESTROY_ITEMSET(g_set), g_set = 0;
}
bool roundIt() { return settings::now.gustShape == 2 || (settings::now.gustShape == 0 && g_f.flying()); }
void gustNow(float strong, bool all, double now) {
    if (settings::now.gust < 1) return;
    const float L = g_f.s.L;
    const V3 on = ahead(g_f.yaw);
    g_gust.begin(g_f.p + on * (all ? 0.f : 0.15f * L) + V3{0, 0, 0.4f}, on, (0.9f * L + 9.f) * (all ? 1.f : 1.35f), strong * settings::now.gust / 100.f * std::pow(L / kMean, 0.3f), all ? -2.f : 0.42f);
    things(now);
}
void gustTick(double now, float dt) {
    float a = 0, b = 0;
    if (!g_gust.advance(dt, &a, &b)) return;
    for (std::vector<Near>* list : {&g_cars, &g_folk})
        for (Near& n : *list) {
            const float rough = len(n.at - g_gust.at);
            if (rough <= a - 3.f || rough > b + 3.f || now - n.pushed < 0.4 || !game::exists(n.e)) continue;
            n.at = where(n.e);
            const float d = len(n.at - g_gust.at);
            if (d > b || (a > 0 && d <= a - 3.f)) continue;
            const V3 v = g_gust.push(n.at, n.kg);
            if (len(v) < 1.2f) continue;
            if (n.car) toss(n, v, now), len(v) > 5.f ? VEHICLE::SET_VEHICLE_ALARM(n.e, TRUE) : void();
            else if (!PED::IS_PED_IN_ANY_VEHICLE(n.e, FALSE, FALSE, FALSE)) n.pushed = now, ++g_thrown, knock(n, v);
        }
    if (g_f.height > 1.5f * g_f.s.L || std::floor(b / 5.f) <= std::floor(a / 5.f)) return;
    const float turn = frand(0, 2 * kPi), size = clampf(2.6f * g_gust.power * (1.f - b / (1.2f * g_gust.reach)) * std::sqrt(g_f.s.L / kMean), 0.6f, 6.f);
    for (int i = 0; i < 7; ++i) {
        const V3 p{g_gust.at.x + ahead(turn + float(i) * 0.898f).x * b, g_gust.at.y + ahead(turn + float(i) * 0.898f).y * b, g_f.floorZ + 0.2f};
        if (g_gust.covers(p)) puff(p, size, i == 2 ? "ent_col_debris_paper" : i == 5 ? "ent_col_veg_leaves_gen" : "ent_dst_dust");
    }
}
void downwash(double now) {   // the wings' wind on the ground below
    if (!g_f.flying() || g_f.flap < 0.35f || g_f.height > 1.3f * g_f.s.L) return;
    float sea = 0;
    const bool wet = g_world.water({g_f.p.x, g_f.p.y, g_f.floorZ}, &sea) && sea > g_f.floorZ + 0.3f;
    loopAt(g_loop[kJets], Veh, wet ? "veh_air_downwash_water" : "veh_air_downwash_dirt", {g_f.p.x, g_f.p.y, wet ? sea : g_f.floorZ + 0.05f}, {}, clampf(g_f.s.L / 13.f, 0.5f, 2.f), now);
}
void trample(double now) {   // cars and people don't stop a dragon on foot
    if (g_f.mode != Mode::Ground || flat(g_f.v) < 1.f) return;
    const float R = g_f.s.body + 0.6f, on = flat(g_f.v);
    const V3 f = ahead(g_f.yaw);
    for (std::vector<Near>* list : {&g_cars, &g_folk})
        for (Near& n : *list) {
            const V3 d = n.at - g_f.p;
            const float along = dot(d, f), off = dot(d, aside(g_f.yaw));
            if (along < -0.25f * g_f.s.L || along > 0.42f * g_f.s.L + n.size || std::fabs(off) > R + n.size || std::fabs(d.z) > g_f.s.high + 1.f || now - n.pushed < 0.5 || !game::exists(n.e)) continue;
            const V3 v = f * (on * 1.1f + 1.5f) + aside(g_f.yaw) * ((off > 0 ? 1.f : -1.f) * (1.5f + 0.35f * on)) + V3{0, 0, 1.5f + 0.15f * on};
            if (n.car) toss(n, v * clampf(std::sqrt(1500.f / n.kg), 0.3f, 1.2f), now);
            else if (!PED::IS_PED_IN_ANY_VEHICLE(n.e, FALSE, FALSE, FALSE)) n.pushed = now, knock(n, v);
        }
}

// ---- the city --------------------------------------------------------------------------------------------------------
double g_clearUntil = 0, g_clearNext = 0, g_nextCity = 0, g_nextFear = 0, g_panic = 0;
void starsClear(const Ped& me) { PLAYER::RAISE_PLAYER_WANTED_LEVEL(me, 0), PLAYER::CLEAR_PLAYER_WANTED_LEVEL(me); }
void starsBack(const Ped& me, double now) {
    if (PLAYER::GET_PLAYER_WANTED_LEVEL(me) <= g_ownStars) return;
    starsClear(me);
    if (g_ownStars) PLAYER::RAISE_PLAYER_WANTED_LEVEL(me, g_ownStars);
    else g_clearUntil = now + 3.0, g_clearNext = now + 1.0;
}
void starsTick(double now) {
    if (g_clearUntil <= 0) return;
    if (g_on || now > g_clearUntil || !game::me().valid() || game::missionRuns()) { g_clearUntil = 0; return; }
    if (now < g_clearNext) return;
    g_clearNext = now + 1.0;
    starsClear(game::me());
}
void cityTick(double now) {
    if (now < g_nextCity) return;
    g_nextCity = now + 0.7;
    if (!settings::now.police) {
        if (PLAYER::GET_PLAYER_WANTED_LEVEL(g_me) > g_ownStars) starsClear(g_me), g_ownStars ? PLAYER::RAISE_PLAYER_WANTED_LEVEL(g_me, g_ownStars) : void();
        return;
    }
    const int noise = g_lit + 2 * g_blown + g_thrown / 6;
    if (noise <= 0) return;
    const int want = std::min(std::min(5, PLAYER::GET_MAX_WANTED_LEVEL()), noise < 4 ? 1 : noise < 12 ? 2 : noise < 30 ? 3 : noise < 60 ? 4 : 5);
    if (PLAYER::GET_PLAYER_WANTED_LEVEL(g_me) < want) PLAYER::RAISE_PLAYER_WANTED_LEVEL(g_me, want), g_raised = true;
}
void fear(double now) {
    const bool panic = now < g_panic;
    if ((!settings::now.peopleRun && !panic) || now < g_nextFear) return;
    g_nextFear = now + (panic ? 0.1 : 0.3);
    const float far = clampf(1.8f * g_f.s.L + 14.f, 20.f, 60.f) * (panic || g_flame.heat > 0.2f ? 1.6f : 1.f);
    int n = 0;
    for (Near& f : g_folk) {
        if (n >= 3) break;
        if (f.lit || len(f.at - g_f.p) > far || !game::exists(f.e) || PED::IS_PED_FLEEING(f.e) || PED::IS_PED_RAGDOLL(f.e) || ENTITY::IS_ENTITY_DEAD(f.e) || mindless(f)) continue;
        TASK::TASK_FLEE_PED(f.e, g_me, 0, 0);
        ++n;
    }
}

// ---- hands ----------------------------------------------------------------------------------------------------------
void shake(float a) { if (settings::now.shake > 0 && a > 0.02f && g_pad) PAD::SET_CONTROL_SHAKE(0, int(80 + 260 * std::min(1.f, a)), int(clampf(a * settings::now.shake / 100.f, 0, 1) * 220)); }
float stick(SHORT v) {
    const float f = clampf(float(v) / 32767.f, -1, 1), a = std::fabs(f);
    return a < 0.14f ? 0.f : (f > 0 ? 1.f : -1.f) * (a - 0.14f) / 0.86f;
}
double g_padAt = 0;
float g_lookYaw = 0, g_lookPitch = 0;
bool g_lookKnown = false;
void holdTitle() {
    // moving, fighting, taking cover, the phone, the wheel: the game's own controls rest
    static const uint32_t keys[] = {0x4D8FB4C1u, 0xFDA83190u, 0x8FFC75D6u, 0xD9D0E1C0u, 0xCEFD9220u, 0xDB096B85u, 0xDE794E3Eu, 0x06052D11u, 0xB73BCA77u, 0xE6360A8Eu,
                                    0xE30CD707u, 0xB2F377E8u, 0x215BD5F2u, 0x72C288E6u, 0x2277FAE9u, 0xB5EEEFB7u, 0x07CE1E61u, 0x0283C582u, 0xF84FA74Fu, 0x9469BE68u,
                                    0xAC4BD4F1u, 0x9959A6F0u, 0x4CF871D0u, 0xD2EE3B1Eu, 0x4CC0E2FEu, 0xCE303F91u, 0x6070D032u, 0x972F8D1Eu};
    for (uint32_t k : keys) PAD::DISABLE_CONTROL_ACTION(0, k, TRUE);
}
bool g_wantOff = false;
void act(Act a) {
    if (g_play.act != Act::None) return;
    g_play.start(a), g_hitSoon = true;
}
void readHands(double now, float dt, float* turnX, float* turnY) {
    static WORD before = 0;
    static BYTE rb = 0;
    keys::Pad p{};
    if (!keys::pad(&p)) p = keys::Pad{};
    const WORD hit = WORD(p.buttons & ~before);
    before = p.buttons, (void)rb;
    g_in = In{};
    *turnX = *turnY = 0;
    const Vector3 look = CAM::GET_GAMEPLAY_CAM_ROT(2);
    const float yaw = toRad(look.z), pitch = toRad(look.x), rx = stick(p.rx), ry = stick(p.ry);
    if (p.buttons || p.leftTrigger > 30 || p.rightTrigger > 30 || rx != 0 || ry != 0 || stick(p.lx) != 0 || stick(p.ly) != 0) g_padAt = now, g_pad = true;
    if (g_lookKnown && now - g_padAt > 1.5) {
        const float dx = wrap(yaw - g_lookYaw), dy = pitch - g_lookPitch;
        if (std::fabs(dx) + std::fabs(dy) > 1e-4f && std::fabs(dx) < 1.f) *turnX = -dx, *turnY = dy, g_pad = false;
    }
    g_lookYaw = yaw, g_lookPitch = pitch, g_lookKnown = true;
    g_in.camYaw = g_cam.yaw;
    const auto down = [](int vk) { return keys::down(vk) ? 1.f : 0.f; };
    const float kx = down('D') - down('A'), ky = down('W') - down('S');
    if (kx != 0 || ky != 0 || keys::pressed(VK_SPACE) || keys::down(VK_LBUTTON)) g_pad = false;
    g_in.sx = clampf(stick(p.lx) + kx, -1, 1), g_in.sy = clampf(stick(p.ly) + ky, -1, 1);
    g_in.go = std::max(p.rightTrigger > 20 ? float(p.rightTrigger) / 255.f : 0.f, down(VK_SHIFT));
    g_in.hold = std::max(p.leftTrigger > 20 ? float(p.leftTrigger) / 255.f : 0.f, down(VK_CONTROL));
    if (rx != 0 || ry != 0) *turnX = rx * std::fabs(rx) * 2.9f * dt, *turnY = ry * std::fabs(ry) * 1.9f * dt;
    if (menu::open()) { g_in = In{}, g_in.camYaw = g_cam.yaw; return; }   // the menu has the hands; the eyes stay free
    // A button that is only there for a combination (View, LB, ...) is held: the others belong to it, see plugin.cpp.
    if (p.buttons & 0x0020) {   // View and D-pad down: a person again, always. View alone stays the map's
        if (hit & 0x0002) g_wantOff = true;
        return;
    }
    if (p.buttons & (settings::now.menuPad | settings::now.dragonPad) & ~buttons::kDragonPad) return;
    if (keys::pressed('H')) g_wantOff = true;
    if ((hit & 0x1000) || keys::pressed(VK_SPACE)) g_in.jump = true;
    if ((p.buttons & 0x2200) || keys::down(VK_LBUTTON)) g_in.fire = true;
    if ((hit & 0x4000) || keys::pressed('F')) act(Act::Gust);
    if ((hit & 0x8000) || keys::pressed('R')) act(Act::Roar);
}

// ----  the camera's place in the game --------------------------------------------------------------------
struct Rigging { int id = -1; bool good = false, failed = false; double check = 0; size_t next = 0; int taken = 0; std::vector<uint32_t> kinds; } g_rig;
void rigFree() {
    if (g_rig.id >= 0) {
        CAM::RENDER_SCRIPT_CAMS(FALSE, TRUE, 700, TRUE, FALSE, 0);
        CAM::SET_CAM_ACTIVE(g_rig.id, FALSE);
        CAM::DESTROY_CAM(g_rig.id, FALSE);
    }
    const bool failed = g_rig.failed;
    g_rig = Rigging{};
    g_rig.failed = failed;
}
bool rigMake(double now) {
    if (g_rig.failed) return false;
    if (g_rig.kinds.empty()) {
        g_rig.kinds.push_back(0x019286A9u);
        g_rig.kinds.push_back(0xFFE1773Du);
    }
    while (g_rig.next < g_rig.kinds.size()) {
        const int id = CAM::CREATE_CAMERA(g_rig.kinds[g_rig.next++], FALSE);
        if (id < 0) continue;
        g_rig.id = id;
        CAM::SET_CAM_ACTIVE(id, TRUE);
        CAM::RENDER_SCRIPT_CAMS(TRUE, TRUE, 700, TRUE, FALSE, 0);
        CAM::SET_CAM_CONTROLS_MINI_MAP_HEADING(id, TRUE);
        g_rig.check = now + 1.4;
        return true;
    }
    g_rig.failed = true;
    util::log("dragon: no script camera renders here: the game's own camera stays");
    return false;
}
float camPitch() { return std::max(-1.35f, g_cam.pitch - g_cam.lifted); }
void rigPlace() {
    CAM::SET_CAM_COORD(g_rig.id, gv(g_cam.at), FALSE);
    CAM::SET_CAM_ROT(g_rig.id, game::vec(toGame(camPitch()), toGame(g_cam.roll), toGame(g_cam.yaw)), 2, FALSE);
    CAM::SET_CAM_FOV(g_rig.id, g_cam.fov);
    CAM::SET_CAM_NEAR_CLIP(g_rig.id, 0.15f);
}
// The game can switch back to its own camera at any time, and that one follows the hidden person inside the body: take the picture back in the same frame.
// Any other camera, of a scene or of another mod, keeps it.
void rigKeep() {
    const bool own = CAM::IS_GAMEPLAY_CAM_RENDERING();
    if (!own && !CAM::IS_CAM_RENDERING(g_rig.id)) return;
    if (own && ++g_rig.taken <= 5) util::log("dragon: the game had switched to its own camera: taken back");
    if (!CAM::DOES_CAM_EXIST(g_rig.id)) {
        const int id = CAM::CREATE_CAMERA(g_rig.kinds[g_rig.next - 1], FALSE);
        if (id < 0) return;
        g_rig.id = id;
        rigPlace();
        CAM::SET_CAM_CONTROLS_MINI_MAP_HEADING(id, TRUE);
    }
    if (own) CAM::SET_CAM_ACTIVE(g_rig.id, TRUE);
    CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
}
void rigTick(double now) {
    if (g_rig.id < 0 && !rigMake(now)) return;
    rigPlace();
    if (now < g_rig.check) return;
    if (g_rig.good) return rigKeep();
    if (CAM::IS_CAM_RENDERING(g_rig.id) || len(v3(CAM::GET_FINAL_RENDERED_CAM_COORD()) - g_cam.at) < 0.5f * g_f.s.L) { g_rig.good = true; return; }
    CAM::SET_CAM_ACTIVE(g_rig.id, FALSE);
    CAM::DESTROY_CAM(g_rig.id, FALSE);
    g_rig.id = -1;
    if (!rigMake(now)) CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
}

#include "dragon_body.h"

// ---- sound: the voice of dragon_core.h through Windows' own output -------------------------------------------------
// Every call into Windows' sound happens on a thread of its own: opening the output can take long. The frame loop only mixes into a ring and never waits; what comes before the output is open is dropped.
constexpr int kFrames = 441, kBuffers = 4;
constexpr uint32_t kRing = 1u << 14, kAhead = kFrames * 5;   // frames
struct Buffer { WAVEHDR head; int16_t data[kFrames * 2]; };
Buffer* g_buf = nullptr;   // never given back, nor is the output closed: an unload can't pull it from under the sound card
HWAVEOUT g_out = nullptr;
int16_t g_ring[kRing * 2];
std::atomic<uint32_t> g_w{0}, g_r{0};
std::atomic<int> g_sound{0};   // 0 no thread, 2 opening, 1 plays, -1 given up
std::atomic<ULONGLONG> g_fed{0};
std::atomic<int> g_openMs{-1}, g_writeMs{0};
struct Out { decltype(&waveOutOpen) open; decltype(&waveOutPrepareHeader) ready; decltype(&waveOutWrite) write; };
Out winmm() {
    const HMODULE dll = LoadLibraryExW(L"winmm.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto at = [&](const char* n) { return dll ? GetProcAddress(dll, n) : nullptr; };
    return {reinterpret_cast<decltype(&waveOutOpen)>(at("waveOutOpen")), reinterpret_cast<decltype(&waveOutPrepareHeader)>(at("waveOutPrepareHeader")), reinterpret_cast<decltype(&waveOutWrite)>(at("waveOutWrite"))};
}
Out (*g_winmm)() = &winmm;   // the tests put a slow one here
int64_t micros() { static LARGE_INTEGER f = [] { LARGE_INTEGER q; QueryPerformanceFrequency(&q); return q; }(); LARGE_INTEGER c; QueryPerformanceCounter(&c); return c.QuadPart * 1000000 / f.QuadPart; }
DWORD WINAPI soundThread(void*) {
    HMODULE self = nullptr;   // the plugin stays loaded until this thread is through
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&soundThread), &self)) return g_sound = -1, 0;
    const auto leave = [&](int how) { g_sound.store(how, std::memory_order_release); FreeLibraryAndExitThread(self, 0); };
    const Out api = g_winmm();
    if (!api.open || !api.ready || !api.write) leave(-1);
    if (!g_out) {
        const int64_t t = micros();
        WAVEFORMATEX f{};
        f.wFormatTag = WAVE_FORMAT_PCM, f.nChannels = 2, f.nSamplesPerSec = Voice::kRate, f.wBitsPerSample = 16, f.nBlockAlign = 4, f.nAvgBytesPerSec = f.nSamplesPerSec * 4;
        const bool ok = api.open(&g_out, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR;
        g_openMs = int((micros() - t) / 1000);
        if (!ok) g_out = nullptr, leave(-1);
        g_buf = static_cast<Buffer*>(VirtualAlloc(nullptr, sizeof(Buffer) * kBuffers, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        if (!g_buf) leave(-1);
        for (int i = 0; i < kBuffers; ++i) {
            WAVEHDR& h = g_buf[i].head;
            h.lpData = reinterpret_cast<LPSTR>(g_buf[i].data), h.dwBufferLength = sizeof g_buf[i].data;
            if (api.ready(g_out, &h, sizeof h) != MMSYSERR_NOERROR) leave(-1);
            h.dwFlags |= WHDR_DONE;
        }
    }
    g_r.store(g_w.load(std::memory_order_acquire), std::memory_order_release);
    g_sound.store(1, std::memory_order_release);
    int next = 0;
    for (int i = 0; i < kBuffers; ++i) if (g_buf[i].head.dwFlags & WHDR_DONE) { next = i; break; }
    while (GetTickCount64() - g_fed.load() < 1500) {
        Buffer& b = g_buf[next];
        const uint32_t r = g_r.load(std::memory_order_relaxed);
        if (!(reinterpret_cast<volatile DWORD&>(b.head.dwFlags) & WHDR_DONE) || g_w.load(std::memory_order_acquire) - r < uint32_t(kFrames)) { Sleep(3); continue; }
        for (uint32_t i = 0; i < uint32_t(kFrames); ++i) memcpy(b.data + i * 2, g_ring + ((r + i) % kRing) * 2, 4);
        g_r.store(r + kFrames, std::memory_order_release);
        b.head.dwFlags &= ~DWORD(WHDR_DONE);
        const int64_t t = micros();
        if (api.write(g_out, &b.head, sizeof b.head) != MMSYSERR_NOERROR) leave(-1);
        g_writeMs = std::max(g_writeMs.load(), int((micros() - t) / 1000));
        next = (next + 1) % kBuffers;
    }
    leave(0);
    return 0;
}
void soundTick(float) {
    static int told = 0;
    const int is = g_sound.load(std::memory_order_acquire);
    if (told != is && (is == 1 || is == -1)) {
        if (is == -1 || !told) util::log("dragon: sound %s, opened in %d ms beside the game, longest write %d ms", is == 1 ? "ready" : "given up", g_openMs.load(), g_writeMs.load());
        told = is;
    }
    if (is < 0 || (g_on ? settings::now.sound < 1 : g_voice.quiet())) return;
    g_fed = GetTickCount64();
    if (!is) {
        g_sound = 2;
        if (const HANDLE t = CreateThread(nullptr, 0, soundThread, nullptr, 0, nullptr)) CloseHandle(t);
        else g_sound = -1;
        return;
    }
    if (is != 1) return;
    int16_t mixed[kFrames * 2];
    for (uint32_t w = g_w.load(std::memory_order_relaxed); w - g_r.load(std::memory_order_acquire) < kAhead; w += kFrames) {
        g_voice.render(mixed, kFrames);
        for (uint32_t i = 0; i < uint32_t(kFrames); ++i) memcpy(g_ring + ((w + i) % kRing) * 2, mixed + i * 2, 4);
        g_w.store(w + kFrames, std::memory_order_release);
    }
}
// ---- there and back --------------------------------------------------------------------------------------------------
Ped g_soft;
double g_softUntil = 0, g_standUntil = 0, g_standAt = 0;
void hide(bool on) {
    if (g_hidden == on || !game::exists(g_me)) return;
    g_hidden = on;
    ENTITY::SET_ENTITY_VISIBLE(g_me, on ? FALSE : TRUE);
}
bool deep(V3 at, float ground) { float sea = 0; return g_world.water({at.x, at.y, ground}, &sea) && sea > ground + 0.9f; }
V3 freeSpot(V3 base, const Ped& p) {
    std::vector<V3> cars;
    for (const Vehicle& v : game::nearbyVehicles(45.f, 48)) cars.push_back(where(v));
    for (int i = 0; i < 49; ++i) {
        V3 q = base + ahead(float((i + 7) % 8) * 0.7854f) * (i ? 3.f * float(1 + (i - 1) / 8) : 0.f);
        if (std::any_of(cars.begin(), cars.end(), [&](V3 c) { return flat(c - q) < 5.f && std::fabs(c.z - q.z) < 5.f; })) continue;
        if (i) {
            float z = 0;
            V3 hit;
            if (!g_world.floor(q + V3{0, 0, 1.5f}, &z) || std::fabs(z - base.z) > 0.7f || deep(q, z)) continue;
            q.z = z;
            if (sight(base + V3{0, 0, 1.f}, q + V3{0, 0, 1.f}, 1, p, &hit, nullptr)) continue;
        }
        return q;
    }
    return base;
}
// Far from where you were, the ground may not be loaded yet: held in place until it is.
// Never against the game: a respawn, a mission, a loaded save or a scene that moves you ends the wait at once.
struct Awaited { Ped who; V3 at; double until = 0; bool held = false; } g_awaited;
void awaitGround(double now) {
    if (!g_awaited.until) return;
    groundwait::Seen s;
    s.here = game::exists(g_awaited.who) && g_awaited.who == game::me(), s.on = g_on, s.now = now, s.until = g_awaited.until;
    if (s.here) {
        const V3 off = where(g_awaited.who) - g_awaited.at;
        s.dead = ENTITY::IS_ENTITY_DEAD(g_awaited.who) != FALSE, s.mission = game::missionRuns(), s.dark = CAM::IS_SCREEN_FADED_OUT() != FALSE;
        s.away = std::max(flat(off), off.z), s.loaded = ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(g_awaited.who) != FALSE;
    }
    if (groundwait::holds(s)) {
        ENTITY::FREEZE_ENTITY_POSITION(g_awaited.who, TRUE);
        STREAMING::REQUEST_COLLISION_AT_COORD(gv(g_awaited.at));
        game::teleport(g_awaited.who, gv(g_awaited.at));
        g_awaited.held = true;
        return;
    }
    if (groundwait::letGo(s, g_awaited.held)) ENTITY::FREEZE_ENTITY_POSITION(g_awaited.who, FALSE);
    if (s.here && groundwait::takenOver(s)) util::log("%s: the wait for ground ended, the game moved you (%.0f m, dead %d, mission %d, dark %d)", "dragon", s.away, int(s.dead), int(s.mission), int(s.dark));
    g_awaited = Awaited{};
}
void putDown(const Ped& p) {
    float z = 0;
    const V3 mid = g_f.middle();   // the trunk is never in a wall, the feet of a steep one may be
    V3 to = g_start;
    bool here1 = g_world.floor(mid, &z) && !deep(mid, z);
    if (here1) to = {mid.x, mid.y, z};
    else if (g_dryOk) to = g_dry;
    const float far = len(to - g_f.p);
    if (here1 || far < 150.f) to = freeSpot(to, p);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, gv(to + V3{0, 0, 1.04f}), FALSE, FALSE, FALSE, 0.f);
    ENTITY::SET_ENTITY_VELOCITY(p, gv({}));
    ENTITY::SET_ENTITY_HEADING(p, g_f.yaw);
    if (!here1 && far >= 150.f && p == game::me() && !ENTITY::IS_ENTITY_DEAD(p)) g_awaited = {p, to + V3{0, 0, 1.04f}, util::now() + 12.0};
    util::log("dragon: put down at %.1f %.1f %.1f, %.0f m from the dragon (%s)", to.x, to.y, to.z, far, here1 ? "below it" : g_dryOk ? "the last dry land" : "where it began");
}
void healthBack(const Ped& p) {
    if (!g_mortalOn) return;
    g_mortalOn = false;
    ENTITY::SET_ENTITY_MAX_HEALTH(p, g_maxHealth);
    if (!ENTITY::IS_ENTITY_DEAD(p)) ENTITY::SET_ENTITY_HEALTH(p, std::max(1, std::min(g_health, g_maxHealth)), Entity{}, FALSE, FALSE);
}
// The game keeps its own camera's pitch while ours shows, and that may end straight up. No native sets it, so for a moment
// the game is given the look a hand on the stick would give, until its camera is level and behind you. A real hand ends it.
struct Leveller { double until = 0, from = 0; float yaw = 0, first = 0, last = 0, sign[2] = {1, 1}, was[2] = {}; int frames = 0, worse[2] = {}; } g_level;
void levelBegin(double now, float yaw) {
    g_level = Leveller{};
    g_level.from = now, g_level.until = now + 2.0, g_level.yaw = yaw;
}
void levelTick(double now) {
    Leveller& l = g_level;
    if (l.until <= 0) return;
    const char* why = nullptr;
    keys::Pad p{};
    const Vector3 r = CAM::GET_GAMEPLAY_CAM_ROT(2);
    const float e[2] = {-0.12f - toRad(r.x), wrap(l.yaw - toRad(r.z))};
    if (!l.frames) l.first = toRad(r.x);
    l.last = toRad(r.x);
    if (g_on) why = "a dragon again";
    else if (!std::isfinite(e[0] + e[1])) why = "no camera";
    else if (now > l.from + 1.0 && !CAM::IS_GAMEPLAY_CAM_RENDERING()) why = "another camera";
    else if (keys::pad(&p) && (stick(p.rx) != 0 || stick(p.ry) != 0)) why = "your hand";
    else if (std::fabs(e[0]) < 0.06f && std::fabs(e[1]) < 0.12f) why = "level";
    else if (now > l.until) why = "time over";
    if (why) {
        util::log("dragon: the game's camera: %s after %d frames, pitch %.2f to %.2f, %.2f off your back, signs %.0f %.0f", why, l.frames, l.first, l.last, e[1], l.sign[0], l.sign[1]);
        l.until = 0;
        return;
    }
    static const uint32_t keys[2] = {0xD2047988u, 0xA987235Fu};
    for (int i = 0; i < 2; ++i) {
        const bool off = std::fabs(e[i]) > (i ? 0.12f : 0.06f);
        const float grew = std::fabs(e[i]) - std::fabs(l.was[i]);
        if (l.frames > 1 && off && grew > -0.001f) {   // the wrong way, or at the stop already: the other way
            if ((l.worse[i] += grew > 0.002f ? 3 : 1) >= 9) l.sign[i] = -l.sign[i], l.worse[i] = -4;
        } else if (l.worse[i] > 0) l.worse[i] = 0;
        l.was[i] = e[i];
        if (off) PAD::SET_CONTROL_VALUE_NEXT_FRAME(0, keys[i], clampf(-e[i] * 1.8f, -1.f, 1.f) * l.sign[i]);
    }
    ++l.frames;
}
void end() {
    if (!g_on) return;
    const double now = util::now();
    const Ped p = g_me, me = game::me();
    g_on = false;
    ++g_gen;
    cellOff();
    for (const Blaze& b : g_blazes) FIRE::STOP_FIRE_IN_RANGE(gv(b.at), 1.6f);
    g_blazes.clear();
    effectsOff();
    if (g_set) ITEMSET::DESTROY_ITEMSET(g_set), g_set = 0;
    g_cars.clear(), g_folk.clear();
    rigFree();
    g_rig.failed = false;
    if (game::exists(p)) {
        g_hidden = true, hide(false);
        ENTITY::SET_ENTITY_COLLISION(p, TRUE, TRUE, FALSE);
        ENTITY::FREEZE_ENTITY_POSITION(p, FALSE);
        PED::SET_PED_CAN_RAGDOLL(p, TRUE);
        healthBack(p);
        putDown(p);
        if (p == me && !ENTITY::IS_ENTITY_DEAD(p)) levelBegin(now, g_f.yaw);
        ENTITY::SET_ENTITY_INVINCIBLE(p, TRUE);
        g_soft = p, g_softUntil = now + 3.0, g_standUntil = now + 4.0, g_standAt = now + 0.4;
    }
    if (game::exists(me) && (g_raised || !settings::now.police)) starsBack(me, now);
    g_raised = false;
    g_voice.hush(), g_voice.volume = 0;
    g_flame = Flame{}, g_gust = Gust{}, g_play = Player{};
    g_wantOff = g_hitSoon = false;
    g_me = Ped{};
    util::log("dragon: you are yourself again (%d set alight, %d cars blown up, %d thrown, %d fires on the ground, %d simplified people left alone, %d rescues)", g_lit, g_blown, g_thrown, g_fires, g_simple, g_rescues);
}
void softTick(double now) {
    if (!g_soft.valid() || g_on || now < g_softUntil) return;
    if (game::exists(g_soft)) ENTITY::SET_ENTITY_INVINCIBLE(g_soft, FALSE);
    g_soft = Ped{};
}
void standUp(double now) {
    if (g_on || now > g_standUntil || now < g_standAt) return;
    g_standAt = now + 0.2;
    const Ped me = game::me();
    if (!game::exists(me) || game::vehicle().valid() || PED::IS_PED_RAGDOLL(me) || PED::IS_PED_SWIMMING(me)) return;
    const V3 at = where(me);
    float z = 0;
    if (!g_world.floor(at + V3{0, 0, 1.2f}, &z) || at.z - z > 0.85f || at.z - z < -1.5f) return;
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(me, gv({at.x, at.y, z + 1.04f}), FALSE, FALSE, FALSE, 0.f);
}
bool roomHere(V3* at, const Size& s) {   // the trunk has to fit: moved off walls by up to its own width
    const V3 from = *at + V3{0, 0, 1.f};
    V3 c = *at + V3{0, 0, s.high};
    Hit h;
    if (g_world.ray(from, c + V3{0, 0, s.body}, &h)) return false;
    for (int round = 0; round < 3; ++round) {
        V3 push;
        bool tight = false;
        for (int i = 0; i < 8; ++i)
            if (g_world.ray(c, c + ahead(float(i) * 0.7854f) * (s.body + 0.4f), &h) && std::fabs(h.normal.z) < 0.6f) push = push + unit(V3{h.normal.x, h.normal.y, 0}) * (s.body + 0.4f - h.d) * 0.7f, tight = tight || h.d < s.body;
        if (!tight) {
            if (g_world.ray(from, c, &h)) return false;
            at->x = c.x, at->y = c.y;
            return true;
        }
        c = c + push;
    }
    return false;
}
bool begin(double now) {
    if (g_on) return true;
    static const uint64_t needs[] = {0x5CE1AA79C886F927ull, 0xAEF704E212175383ull, 0x5D9D3FC0230C96F5ull, 0x5BB297DD3B238BE7ull, 0x29C0E72B968EA831ull};
    for (uint64_t id : needs)
        if (!game::nativeOk(id)) return util::notify("Dragon: not available on this game build"), false;
    if (const char* why = blocked()) return util::notify("Dragon: %s", why), false;
    const Ped me = game::me();
    if (INTERIOR::GET_INTERIOR_FROM_ENTITY(me) != 0) return util::notify("Dragon: go outside first, there is no room in here"), false;
    g_me = me;
    const V3 mine = where(me);
    float z = 0;
    const bool ground = g_world.floor(mine + V3{0, 0, 0.5f}, &z);
    V3 at{mine.x, mine.y, ground && mine.z - z < 3.f ? z : mine.z - 1.f};
    g_tune = Tune{settings::now.speed / 100.f, settings::now.turning / 100.f, 1.f, settings::now.cameraDistance / 100.f, settings::now.keepsHeight, settings::now.avoidsHouses, settings::now.landsByItself, settings::now.forwardClimbs};
    if (!roomHere(&at, Size::of(settings::now.size, g_tune.speed))) { g_me = Ped{}; return util::notify("Dragon: too narrow here for %.0f metres. Step into the open, or make it smaller", settings::now.size), false; }
    g_on = true, g_from = now, g_waited = 0, g_shown = 0, g_life = 1, g_told = false;
    g_start = mine - V3{0, 0, 1.f}, g_dryOk = ground && !deep(mine, z);
    if (g_dryOk) g_dry = {mine.x, mine.y, z};
    g_f.begin(at, game::heading(me), settings::now.size, g_tune);
    if (!ground || mine.z - z >= 3.f) g_f.mode = Mode::Hover;
    g_cam.begin(g_f);
    g_aim = Aim{}, g_flame = Flame{}, g_gust = Gust{}, g_play = Player{};
    g_cut = true, g_lookKnown = false, g_wantOff = g_hitSoon = false;
    g_lit = g_blown = g_thrown = g_simple = g_fires = g_rescues = 0;
    g_ownStars = PLAYER::GET_PLAYER_WANTED_LEVEL(me), g_raised = false;
    g_maxHealth = ENTITY::GET_ENTITY_MAX_HEALTH(me, FALSE), g_health = ENTITY::GET_ENTITY_HEALTH(me), g_mortalOn = false;
    g_clearUntil = 0, g_soft = Ped{}, g_standUntil = 0;
    g_hidden = false;
    ENTITY::SET_ENTITY_COLLISION(me, FALSE, FALSE, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(me, TRUE);
    ENTITY::SET_ENTITY_INVINCIBLE(me, TRUE);
    PED::SET_PED_CAN_RAGDOLL(me, FALSE);
    g_voice.deep = std::pow(kMean / g_f.s.L, 0.5f);
    ring(at, 0.25f * g_f.s.L, 6, 2.2f);
    util::log("dragon: begin at %.1f %.1f %.1f, %.0f m, body: %s", at.x, at.y, at.z, g_f.s.L, bodyState().c_str());
    return true;
}
void bodyRules(double now) {
    static double again = 0;
    if (g_hidden) {   // only once out of sight: until then you stand where you stood
        game::teleport(g_me, gv(g_f.middle()));
        ENTITY::SET_ENTITY_HEADING(g_me, g_f.yaw);
    }
    if (g_shown > 0.45f) hide(true);
    if (now >= again) {   // scripts of the game put some of it back
        again = now + 0.5;
        if (g_hidden) ENTITY::SET_ENTITY_VISIBLE(g_me, FALSE);
        ENTITY::FREEZE_ENTITY_POSITION(g_me, TRUE);
        ENTITY::SET_ENTITY_COLLISION(g_me, settings::now.canBeHurt ? TRUE : FALSE, settings::now.canBeHurt ? TRUE : FALSE, FALSE);
        ENTITY::SET_ENTITY_INVINCIBLE(g_me, settings::now.canBeHurt ? FALSE : TRUE);
    }
    if (!settings::now.canBeHurt) return healthBack(g_me);
    constexpr int most = 5000;
    if (!g_mortalOn) {
        g_mortalOn = true;
        ENTITY::SET_ENTITY_MAX_HEALTH(g_me, most);
        ENTITY::SET_ENTITY_HEALTH(g_me, most, Entity{}, FALSE, FALSE);
        return;
    }
    const int h = ENTITY::GET_ENTITY_HEALTH(g_me);
    if (h >= most || h <= 0) return;
    ENTITY::SET_ENTITY_HEALTH(g_me, most, Entity{}, FALSE, FALSE);
    g_life -= std::min(600.f, float(most - h)) / (3500.f * g_f.s.L / kMean);
    shake(0.2f);
}

void soundWants() {
    const float V = g_f.speed();
    g_voice.volume = settings::now.sound / 100.f;
    g_voice.flame = g_flame.heat;
    g_voice.wind = g_f.flying() ? clampf((V - 12.f) / 60.f, 0.f, 1.f) : 0.f;
    static float beat = 0, steps = 0;
    if (g_f.flap > 0.2f && std::floor(g_f.beat) != std::floor(beat)) g_voice.wing(clampf(0.35f + 0.6f * g_f.flap, 0, 1));
    if (g_f.mode == Mode::Ground && flat(g_f.v) > 0.5f && std::floor(g_f.stride * 2.f) != std::floor(steps * 2.f)) {
        g_voice.thump(clampf(0.25f + flat(g_f.v) / 30.f, 0, 0.8f) * std::sqrt(g_f.s.L / kMean));
        shake(0.06f + 0.004f * g_f.s.L);
        puff(g_f.p + aside(g_f.yaw) * ((int(g_f.stride * 2.f) & 1) ? 0.1f * g_f.s.L : -0.1f * g_f.s.L), 0.06f * g_f.s.L);
    }
    beat = g_f.beat, steps = g_f.stride;
}

double ticks() {
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return double(t.QuadPart) / double(f.QuadPart);
}
std::string stateLine() {
    return util::fmt("%s, %.0f km/h, %.1f m over ground, at %.1f %.1f %.1f, pitch %.2f bank %.2f, heat %.2f out %.1f m blocked %.0f, mouth %.1f %.1f %.1f (%s), body %s, camera %s, near %d people %d cars, alight %d, blown %d, thrown %d, fires %d, simple %d, rescues %d, packs %d%d%d, loops %d%d%d%d%d",
                     nameOf(g_f.mode), g_f.speed() * 3.6f, g_f.height, g_f.p.x, g_f.p.y, g_f.p.z, g_f.pitch, g_f.bank, g_flame.heat, g_flame.out, std::min(999.f, g_flame.blocked), g_mouth.x, g_mouth.y, g_mouth.z,
                     cellMouth() ? "the model's" : "guessed", bodyState().c_str(), g_rig.good ? "ours" : g_rig.id >= 0 ? "checking" : "the game's", int(g_folk.size()), int(g_cars.size()), g_lit, g_blown, g_thrown, g_fires, g_simple, g_rescues,
                     g_pack[0].in, g_pack[1].in, g_pack[2].in, g_loop[0].h != 0, g_loop[1].h != 0, g_loop[2].h != 0, g_loop[3].h != 0, g_loop[4].h != 0);
}
struct Cost {
    double sum = 0, most = 0, said = 0;
    int n = 0;
    void add(double s, double now) {
        sum += s, most = std::max(most, s), ++n;
        if (now - said < 10.0) return;
        if (said > 0) util::log("dragon: %.3f ms a frame, most %.2f, %.1f rays %.1f ground asks a frame; %s", sum / n * 1000.0, most * 1000.0, double(g_rays) / n, double(g_floors) / n, stateLine().c_str());
        *this = Cost{};
        g_rays = g_floors = 0;
        said = now;
    }
} g_cost;

// Where a tick that hangs spent its time: one line, only when it took over 100 ms.
struct Phases {
    double at = 0, most = 0, from = 0;
    const char* worst = "";
    void begin() { *this = Phases{}, from = at = ticks(); }
    void done(const char* what) {
        const double t = ticks();
        if (t - at > most) most = t - at, worst = what;
        at = t;
    }
    void end() { if (at - from > 0.1) util::log("dragon: a slow tick: %.0f ms, %.0f of them in: %s", (at - from) * 1000.0, most * 1000.0, worst); }
} g_phases;

void run(double now, float dt) {
    static double nextLook = 0, nextDry = 0;
    if (game::me() != g_me || !game::exists(g_me)) return end();
    if (now >= nextLook) {
        nextLook = now + 0.25;
        if (const char* why = blocked()) {
            util::log("dragon: off: %s", why);
            util::notify("Dragon off: %s", why);
            return end();
        }
    }
    holdTitle();
    float tx = 0, ty = 0;
    readHands(now, dt, &tx, &ty);
    if (g_wantOff) return end();
    g_shown = clampf(float(now - g_from) / 1.4f, 0.f, 1.f);
    g_waited += dt;   // in steps that were played: a frame that hung counts as one
    g_f.t = Tune{settings::now.speed / 100.f, settings::now.turning / 100.f, 1.f, settings::now.cameraDistance / 100.f, settings::now.keepsHeight, settings::now.avoidsHouses, settings::now.landsByItself, settings::now.forwardClimbs};
    if (std::fabs(g_f.s.L - settings::now.size) > 0.05f) g_f.resize(g_f.s.L + clampf(settings::now.size - g_f.s.L, -6.f * dt, 6.f * dt)), g_voice.deep = std::pow(kMean / g_f.s.L, 0.5f);
    else g_f.resize(settings::now.size);

    g_phases.done("buttons");
    g_f.tick(g_in, g_world, dt);
    g_phases.done("flight");
    if (g_f.rescued) g_cut = true, ++g_rescues;
    if (g_f.noRoom) util::notify("No room above to take off");
    if (g_f.noPlace) util::notify("Too high to land: come lower first");
    if (g_f.jolt > 0) shake(clampf(g_f.jolt / 25.f, 0.1f, 1.f)), g_voice.thump(clampf(g_f.jolt / 18.f, 0.2f, 1.f));
    if (g_f.tookOff) g_voice.wing(1.f), ring(g_f.p, 0.3f * g_f.s.L, 6, 0.16f * g_f.s.L), shake(0.3f);
    if (g_f.landed) {
        shake(0.45f), g_voice.thump(0.9f), ring(g_f.p, 0.25f * g_f.s.L, 7, 0.16f * g_f.s.L);
        if (!g_gust.on) gustNow(0.35f, true, now);
    }

    cellRead(now);
    g_phases.done("reading the drawing part");
    mouthNow(dt);
    const V3 eye = g_cam.at, dir = toward(g_cam.yaw, camPitch());
    const float past = g_cam.shown + 2.f, far = farNow() + 30.f;
    Hit h;
    g_goal = eye + dir * (past + far);
    if (g_in.fire || g_flame.heat > 0) if (g_world.ray(eye + dir * past, g_goal, &h)) g_goal = h.at;
    const V3 away = g_goal - g_mouth;
    if (dot(away, dir) < 5.f) g_goal = g_mouth + dir * 12.f;
    g_aim.tick(g_f, g_mouth, g_goal, g_in.fire || g_flame.heat > 0.05f || g_cam.idle < 2.f, dt);
    g_cam.tick(g_f, tx, ty, g_in.fire, g_world, dt);

    if (g_hitSoon && g_play.act != Act::None && g_play.actT >= Player::hits(g_play.act)) {
        g_hitSoon = false;
        if (g_play.act == Act::Gust) gustNow(1.f, roundIt(), now), g_voice.wing(1.f), shake(0.7f);
        else g_voice.roar(1.f), g_panic = now + 1.8, shake(0.8f);
    }
    g_phases.done("camera and aim");
    scan(now);
    fireTick(now, dt);
    carsBurn(now);
    blazesTick(now);
    gustTick(now, dt);
    trample(now);
    downwash(now);
    fear(now);
    cityTick(now);
    g_phases.done("fire, wind and people");
    bodyRules(now);
    g_phases.done("your body");
    cellWrite(now, dt);
    g_phases.done("writing to the drawing part");
    soundWants();
    puffsTick(now, dt);
    loopsTick();
    g_phases.done("effects");
    rigTick(now);
    g_phases.done("the camera's place");
    if (now >= nextDry) {
        nextDry = now + 0.5;
        const V3 mid = g_f.middle();
        float z = 0;
        if (g_f.height < 150.f && !g_f.afloat && g_world.floor(mid, &z) && !deep(mid, z)) g_dry = {mid.x, mid.y, z}, g_dryOk = true;
    }
    if (g_life <= 0) {
        util::notify("The city won: you are yourself again");
        end();
    }
    g_life = std::min(1.f, g_life + dt / 60.f);
}
}  // namespace

bool running() { return g_on; }
std::string state() { return g_on ? util::fmt("%s, %.0f km/h, %d alight", nameOf(g_f.mode), g_f.speed() * 3.6f, g_lit) : std::string("off"); }
void off() { end(); }
void toggle() { g_on ? end() : void(begin(util::now())); }

void tick(double now, float dt) {
    starsTick(now);
    softTick(now);
    awaitGround(now);
    standUp(now);
    levelTick(now);
    g_phases.begin();
    soundTick(dt);
    g_phases.done("sound");
    if (!g_on) return g_phases.end();
    const double t = ticks();
    run(now, clampf(dt, 0.f, 0.1f));
    g_phases.done("the rest");
    g_phases.end();
    g_cost.add(ticks() - t, now);
}

void draw() {
    if (!g_on) return;
    const double now = util::now();
    if (g_in.fire || g_flame.heat > 0.05f || g_cam.idle < 2.f) {
        const float a = screen::aspect();
        screen::rect(0.5f - 0.0016f / a, 0.5f - 0.0016f, 0.0032f / a, 0.0032f, 0xFFFFFFB0);
    }
    if (settings::now.numbers) {
        screen::text(util::fmt("%.0f km/h", g_f.speed() * 3.6f), 0.5f, 0.905f, 0.020f, g_f.stalled ? 0xFF7050FF : 0xFFFFFFE0, 1);
        if (g_f.flying()) screen::text(g_f.stalled ? std::string("too slow: RT or dive") : util::fmt("%.0f m", g_f.height), 0.5f, 0.928f, 0.0145f, 0xFFFFFFB0, 1);
        if (settings::now.canBeHurt) {
            const float w = 0.16f / screen::aspect();
            screen::rect(0.5f - 0.5f * w, 0.884f, w, 0.004f, 0x000000A0);
            screen::rect(0.5f - 0.5f * w, 0.884f, w * clampf(g_life, 0, 1), 0.004f, 0xE0503CFF);
        }
    }
    const float t = float(now - g_from);
    if (!settings::now.buttonLine && t > 14.f) return;
    const bool air = g_f.flying();
    const char* line = g_pad ? (air ? "LS steer   RT flap   LT glide, brake   A land   B fire   X gust   Y roar   View + D-pad down: yourself" : "LS walk   RT run   A take off   B fire   X gust   Y roar   View + D-pad down: yourself")
                             : (air ? "WASD steer   Shift flap   Ctrl glide, brake   Space land   Left mouse fire   F gust   R roar   H yourself" : "WASD walk   Shift run   Space take off   Left mouse fire   F gust   R roar   H yourself");
    screen::text(line, 0.5f, 0.955f, 0.0135f, 0xFFFFFFC0, 1);
}

}  // namespace dragon
