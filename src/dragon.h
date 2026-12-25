#pragma once
#include <string>

namespace dragon {
bool running();
void toggle();
std::string state();   // "in the air, 90 km/h, 2 alight"
void off();
void tick(double now, float dt);
void draw();
}  // namespace dragon
