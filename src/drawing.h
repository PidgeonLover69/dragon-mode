// The drawing part as the rest sees it.
#pragma once
#include <string>

namespace drawing {
void start(void* image, unsigned build);   // at once when the plugin is loaded, before the game makes its graphics device
void want();                               // the world is there: load the dragon (once)
const char* why();                         // null: a dragon can be drawn; else one plain sentence
bool loading();
void set(bool on);
bool making();                             // the driver still makes a program
unsigned drawn();                          // pictures it was drawn into
std::string said();                        // for the log
}  // namespace drawing
