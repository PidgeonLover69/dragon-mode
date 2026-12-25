// Where every bone stands: clips blended, single bones turned, all relative to the model.
#pragma once
#include "../dragon_cell.h"
#include "model.h"

#include <vector>

namespace pose {
struct Place { float m[3][4]; };
struct Quat { float x = 0, y = 0, z = 0, w = 1; };
struct Wish {
    uint32_t turn = 0;
    float at[3] = {}, scale = 1;
    Quat facing;
    bool cut = false;
    float shown = 1, fire = 0, eyes = 0;
    CellClip clips[6] = {};
    CellTurn turns[8] = {};
};
bool take(const Cell& c, Wish* out);
Place place(Quat q, const float at[3], float scale);
Place joined(const Place& a, const Place& b);
void stand(const model::Body& body, const Wish& wish, std::vector<Place>* places);
void skins(const model::Body& body, const std::vector<Place>& places, std::vector<Place>* out);
}  // namespace pose
