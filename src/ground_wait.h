// The wait for ground after the way back: far from where you were, the world there may not be loaded yet, so you are held
// where you were put down until it is. No game in it, so that it can be tested.
#pragma once

namespace groundwait {
struct Seen {
    bool here = false;      // the person put down is still the one played
    bool on = false;        // the mod's body is out again
    bool dead = false, mission = false, dark = false;
    bool loaded = false;    // the world around the person is there
    float away = 0;         // how far the person stands from where they were put down, sideways or up (a fall does not count)
    double now = 0, until = 0;
};
// Someone else has moved or taken over the person (a respawn, a mission, a loaded save, a scene): from then on they decide.
inline bool takenOver(const Seen& s) { return s.dead || s.mission || s.dark || s.away > 3.f; }
// Held for one more frame.
inline bool holds(const Seen& s) { return s.here && !s.on && !takenOver(s) && s.now < s.until && !s.loaded; }
// At the end: let go of the hold, if this wait made one and the person is still the one played.
inline bool letGo(const Seen& s, bool held) { return held && s.here && !s.on; }
}  // namespace groundwait
