// The PC side: Direct3D 12 lists as the layer records them. Knows what is set on each list, draws the dragon at a marker
// and sets everything back.
#pragma once
#include "model.h"
#include "pose.h"

#include <cstdint>
#include <string>

namespace host {
enum class Kind : uint32_t { Surface, Sun, Lamp };
constexpr uint32_t kRows = 26;

struct Shot {                 // one picture of the dragon for one view, made on the game's side
    Kind kind = Kind::Surface;
    uint32_t lod = 0;
    float rows[kRows][4] = {};   // as cbuffer Frame in dragon.hlsl
    const std::vector<pose::Place>* now = nullptr;
    const std::vector<pose::Place>* then = nullptr;
};

void watchDevices();                                // from now on every new device is noticed; call before the layer makes its own
void adopt(void* device);                           // an ID3D12Device made before
bool seen();                                        // a device is known
void lookForDevice();                               // it was made before anyone watched
std::string card();                                 // for the log
bool load(const model::Body& body, std::string* why);   // pictures and mesh onto the card; waits, so from a thread of its own
bool ready();
void work();                                        // makes programs that were asked for; from the same thread
void scout(bool on);                                // look at the game's targets and ask for the programs they need, before a dragon is there
bool prepared();                                    // the programs for surface and sun are made
bool making();                                      // a program is still being made
void track(bool on);                                // follow what lists set: only while a dragon is there
uint32_t offer(const Shot& shot);                   // a number for a marker, 0: no room
bool marker(uint32_t number, float out[4]);
uint32_t drawn(Kind kind);                          // how often it was drawn
void timing(bool on);
std::string report();
}  // namespace host
