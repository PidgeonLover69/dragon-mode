// The model file (dragon.drg): bones, clips, meshes, materials and packed textures. Every number in it is checked before use.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace model {
constexpr uint32_t kMagic = 0x31475244u, kVersion = 1, kNone = 0xFFFFFFFFu;
constexpr size_t kBonesMost = 256, kMaterials = 4, kMaps = 4, kVertexBytes = 36;

struct Part { float q[4], at[3], scale; };
struct Bone { int parent; uint32_t name; Part rest; float bind[3][4]; };
struct Draw { uint32_t lod, material, first, count; };
struct Material { int maps[kMaps]; float colour[4], glow[3], normal, rough, metal; bool twoSided; };
struct Texture { uint32_t format, width, height, levels; size_t at, bytes; };
struct Clip { uint32_t name; uint32_t frames, first; bool loops, adds; float seconds() const { return float(frames - 1) / 30.f; } };

struct Body {
    std::vector<uint8_t> file;
    float middle[3] = {}, radius = 0, length = 0;
    std::vector<Bone> bones;
    int mouth = -1, jaw = -1, feet[4] = {-1, -1, -1, -1};
    std::vector<Draw> draws;
    std::array<Material, kMaterials> materials{};
    std::vector<Texture> textures;
    std::vector<Clip> clips;
    std::vector<Part> poses;
    size_t vertexAt = 0, vertexBytes = 0, indexAt = 0, indexBytes = 0;
    uint32_t lods = 0;
};

inline uint32_t blocks(uint32_t side, uint32_t level) { const uint32_t s = side >> level; return ((s ? s : 1) + 3) / 4; }
bool read(std::vector<uint8_t> file, Body* out, std::string* why);
}  // namespace model
