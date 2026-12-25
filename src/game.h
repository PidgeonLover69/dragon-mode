// Small helpers around the script loader: the game's functions, keys and controller, the picture, the log.
#pragma once
#include "log.h"
#include "natives.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace game {
Ped me();
Vehicle vehicle();
bool exists(const Entity& e);
Vector3 vec(float x, float y, float z);
Vector3 coords(const Entity& e);
float heading(const Entity& e);
void teleport(const Entity& e, Vector3 to);
bool has(uint64_t native);
bool missionRuns();
void holdSaves(bool hold);   // the game's autosave waits while you are the dragon, then runs again as before
inline bool nativeOk(uint64_t id) { return has(id); }
inline bool rotIsDegrees() { return false; }
bool mindless(const Entity& person);   // far-off people the game has simplified: they take no orders
std::vector<Ped> nearbyPeds(float radius, int most);
std::vector<Vehicle> nearbyVehicles(float radius, int most);
}  // namespace game

namespace util {
double now();
uint32_t joaat(const char* s);
std::string fmt(const char* format, ...);
void log(const char* format, ...);
bool notify(const char* format, ...);   // on screen and in the log
std::vector<std::string> split(const std::string& s, char by);
}  // namespace util

namespace keys {
struct Pad { uint16_t buttons = 0; BYTE leftTrigger = 0, rightTrigger = 0; SHORT lx = 0, ly = 0, rx = 0, ry = 0; };
void start();                // the script begins, or begins again
void frame();
bool down(int vk);
bool pressed(int vk);
int anyPressed();            // a named key that went down this frame
bool pad(Pad* out);
}  // namespace keys

namespace screen {
float aspect();
void rect(float x, float y, float w, float h, uint32_t rgba);
void text(const std::string& s, float x, float middle, float size, uint32_t rgba, int align);
}  // namespace screen
