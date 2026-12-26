// The game's side: its command lists as it calls them on the layer. Reads the camera block of the very draw, poses the
// dragon for it and leaves a marker behind the draw, which host.cpp meets when the layer records that list.
#pragma once
#include "model.h"

#include <cstdint>
#include <string>

namespace gameside {
enum class Standing { Waiting, Watching, Unknown, Late };
void watch(uint8_t* image, uint32_t build);   // puts itself before the game's device call; again until it is not Waiting
void lookForDevice();                         // the game runs and its call was never met: asks for the device it already has
Standing standing();
bool understood();                            // the layer's records read as expected
void show(const model::Body* body);           // ready to be drawn
void set(bool on);
std::string report();
void adopt(void* device);                     // tests: a device of the console kind
}  // namespace gameside
