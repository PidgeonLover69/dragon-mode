// What the control part tells the drawing part, and back: one block of plain memory, written once a frame.
// turn is odd while it is written. Clips and bones are named by FNV-1a hashes of their lower case names.
#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>

struct CellClip { uint32_t index; float time, weight; uint32_t flags; };   // flags 1 loop, 2 on top of the others
struct CellTurn { uint32_t bone, mode; float weight; uint32_t zero; float q[4]; };   // mode 1 in the bone's axes, 2 in the model's, 3 instead of the clip
struct CellName { uint32_t hash; float length; };
struct Cell {
    volatile uint32_t turn;
    uint32_t on;
    float position[3], scale, rotation[4];
    uint32_t flags;   // 4: jumped here, no motion from the last place
    float shown, fire, eyes;
    CellClip clips[6];
    CellTurn turns[8];
    // from the drawing part
    volatile uint32_t backTurn;
    std::atomic<uint32_t> state;   // 0 nothing, 1 loading, 2 ready, 3 failed
    uint32_t bones, clipCount;
    float length;
    float mouth[3];
    uint32_t mouthOk;
    CellName names[32];
    uint32_t boneNames[256];
};
extern Cell g_theCell;
