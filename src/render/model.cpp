#include "model.h"

#include <cmath>
#include <cstring>

namespace model {
namespace {
struct Chunk { size_t count = 0, at = 0, bytes = 0; };

struct Reader {
    const std::vector<uint8_t>& f;
    std::string why;
    bool fail(const std::string& s) { if (why.empty()) why = s; return false; }
    uint32_t u32(size_t at) { uint32_t v = 0; if (at + 4 <= f.size()) memcpy(&v, f.data() + at, 4); else fail("it ends too early"); return v; }
    uint64_t u64(size_t at) { return uint64_t(u32(at)) | uint64_t(u32(at + 4)) << 32; }
    float num(size_t at) { const uint32_t w = u32(at); float v; memcpy(&v, &w, 4); if (!std::isfinite(v)) { fail("a number in it is not finite"); v = 0; } return v; }
    bool chunk(const char* tag, size_t each, Chunk* c) {
        const uint32_t n = u32(8);
        for (uint32_t i = 0; i < n && i < 64; ++i) {
            const size_t e = 16 + 24 * size_t(i);
            if (e + 24 > f.size()) break;
            if (memcmp(f.data() + e, tag, 4)) continue;
            c->count = u32(e + 4);
            const uint64_t at = u64(e + 8), len = u64(e + 16);
            if (at > f.size() || len > f.size() - at) return fail(std::string("part ") + tag + " lies outside the file");
            c->at = size_t(at), c->bytes = size_t(len);
            if (each && c->count * each != c->bytes) return fail(std::string("part ") + tag + " has the wrong size");
            return true;
        }
        return fail(std::string("part ") + tag + " is missing");
    }
};
int spot(uint32_t v, size_t bones) { return v == kNone || v >= bones ? -1 : int(v); }
}  // namespace

bool read(std::vector<uint8_t> file, Body* b, std::string* why) {
    *b = Body{};
    b->file = std::move(file);
    Reader r{b->file, {}};
    const auto out = [&](const char* s = nullptr) { if (s) r.fail(s); *why = r.why; return false; };
    if (b->file.size() < 64 || r.u32(0) != kMagic || r.u32(4) != kVersion) return out("it is not a dragon file of this version");
    Chunk c;
    if (!r.chunk("BNDS", 0, &c) || c.bytes < 48) return out("its bounds are missing");
    for (int i = 0; i < 3; ++i) b->middle[i] = r.num(c.at + 4 * size_t(i));
    b->radius = r.num(c.at + 12), b->length = r.num(c.at + 36) - r.num(c.at + 20);
    if (!r.chunk("BONE", 96, &c)) return out();
    if (!c.count || c.count > kBonesMost) return out("the number of bones is wrong");
    for (size_t i = 0; i < c.count; ++i) {
        const size_t at = c.at + 96 * i;
        Bone n{};
        const uint32_t p = r.u32(at);
        if (p != kNone && p >= i) return out("a bone stands before its parent");
        n.parent = p == kNone ? -1 : int(p), n.name = r.u32(at + 4);
        float* rest = reinterpret_cast<float*>(&n.rest);
        for (size_t k = 0; k < 8; ++k) rest[k] = r.num(at + 16 + 4 * k);
        for (size_t k = 0; k < 12; ++k) n.bind[k / 4][k % 4] = r.num(at + 48 + 4 * k);
        b->bones.push_back(n);
    }
    if (!r.chunk("SPOT", 4, &c)) return out();
    if (c.count < 8) return out("its spots are missing");
    b->mouth = spot(r.u32(c.at), b->bones.size()), b->jaw = spot(r.u32(c.at + 4), b->bones.size());
    for (size_t i = 0; i < 4; ++i) b->feet[i] = spot(r.u32(c.at + 16 + 4 * i), b->bones.size());
    Chunk v, x;
    if (!r.chunk("VERT", kVertexBytes, &v) || !r.chunk("INDX", 4, &x)) return out();
    for (size_t i = 0; i < x.count; ++i) if (r.u32(x.at + 4 * i) >= v.count) return out("a triangle names a missing vertex");
    for (size_t i = 0; i < v.count; ++i)
        for (size_t k = 28; k < 32; ++k) if (b->file[v.at + kVertexBytes * i + k] >= b->bones.size()) return out("a vertex names a missing bone");
    b->vertexAt = v.at, b->vertexBytes = v.bytes, b->indexAt = x.at, b->indexBytes = x.bytes;
    if (!r.chunk("DRAW", 24, &c)) return out();
    for (size_t i = 0; i < c.count; ++i) {
        const size_t at = c.at + 24 * i;
        const Draw d{r.u32(at), r.u32(at + 4), r.u32(at + 8), r.u32(at + 12)};
        if (d.material >= kMaterials || uint64_t(d.first) + d.count > x.count) return out("a part of the mesh is missing");
        b->draws.push_back(d);
        if (d.lod > b->lods) b->lods = d.lod;
    }
    Chunk data;
    if (!r.chunk("TEXT", 32, &c) || !r.chunk("TEXD", 1, &data)) return out();
    if (c.count > kMaterials * kMaps) return out("too many pictures");
    for (size_t i = 0; i < c.count; ++i) {
        const size_t at = c.at + 32 * i;
        Texture t{r.u32(at), r.u32(at + 4), r.u32(at + 8), r.u32(at + 12), size_t(r.u64(at + 16)), size_t(r.u64(at + 24))};
        const auto side = [](uint32_t s) { return s && s <= 16384 && !(s & (s - 1)); };
        if (!side(t.width) || !side(t.height) || t.levels < 1 || t.levels > 15) return out("a picture has a wrong size");
        if (t.format != 98 && t.format != 99 && t.format != 83) return out("a picture has an unknown format");
        size_t want = 0;
        for (uint32_t l = 0; l < t.levels; ++l) want += size_t(blocks(t.width, l)) * blocks(t.height, l) * 16;
        if (want != t.bytes || t.at > data.bytes || t.bytes > data.bytes - t.at) return out("a picture does not fit its bytes");
        t.at += data.at;
        b->textures.push_back(t);
    }
    if (!r.chunk("MATL", 80, &c)) return out();
    if (c.count != kMaterials) return out("the number of materials is wrong");
    for (size_t i = 0; i < kMaterials; ++i) {
        const size_t at = c.at + 80 * i;
        Material& m = b->materials[i];
        for (size_t k = 0; k < kMaps; ++k) {
            const uint32_t t = r.u32(at + 4 * k);
            if (t != kNone && t >= b->textures.size()) return out("a material names a missing picture");
            m.maps[k] = t == kNone ? -1 : int(t);
        }
        for (size_t k = 0; k < 4; ++k) m.colour[k] = r.num(at + 16 + 4 * k);
        for (size_t k = 0; k < 3; ++k) m.glow[k] = r.num(at + 32 + 4 * k);
        m.normal = r.num(at + 44), m.rough = r.num(at + 48), m.metal = r.num(at + 52), m.twoSided = (r.u32(at + 64) & 1) != 0;
    }
    Chunk p;
    if (!r.chunk("CLIP", 16, &c) || !r.chunk("CLID", 32, &p)) return out();
    b->poses.resize(p.count);
    for (size_t i = 0; i < p.count * 8; ++i) reinterpret_cast<float*>(b->poses.data())[i] = r.num(p.at + 4 * i);
    for (size_t i = 0; i < c.count; ++i) {
        const size_t at = c.at + 16 * i;
        const uint32_t flags = r.u32(at + 12);
        const Clip k{r.u32(at), r.u32(at + 4), r.u32(at + 8) / 8, (flags & 1) != 0, (flags & 2) != 0};
        if (!k.frames || k.frames > 60000 || uint64_t(k.first) + uint64_t(k.frames) * b->bones.size() > p.count) return out("a clip is longer than its poses");
        b->clips.push_back(k);
    }
    return r.why.empty() ? true : out();
}
}  // namespace model
