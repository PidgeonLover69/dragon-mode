static const uint MATERIALS = 4u;
static const uint PLACES = 256u;
static const float GLOW = 4.0f;
static const float PI2 = 6.28318531f;

struct Material
{
    float4 colour;
    float4 glow;
    float4 how;
    float4 has;
};

cbuffer Frame : register(b0)
{
    float4 view[4];
    float4 before[4];
    float4 size;
    float4 state;
    Material materials[MATERIALS];
};

cbuffer Which : register(b1)
{
    uint which;
};

ByteAddressBuffer vertices : register(t0);
StructuredBuffer<float4> places : register(t1);
Texture2D<float4> maps[16] : register(t0, space1);
SamplerState wrapped : register(s0);

struct Skinned
{
    float4 position : SV_Position;
    float3 normal : NORMAL;
    float4 tangent : TANGENT;
    float2 uv : TEXCOORD0;
    float3 was : TEXCOORD1;
    float3 ray : TEXCOORD2;
};

struct Surface
{
    float4 diffuse : SV_Target0;
    float4 normal : SV_Target1;
    float4 specular : SV_Target2;
    float4 more : SV_Target3;
    float2 moved : SV_Target4;
    float4 extra : SV_Target5;
};

float3 unfolded(float2 e)
{
    float3 n = float3(e, 1.0f - abs(e.x) - abs(e.y));
    float t = saturate(-n.z);
    n.xy += float2(n.x >= 0.0f ? -t : t, n.y >= 0.0f ? -t : t);
    return normalize(n);
}

float2 halves(uint w)
{
    int2 s = int2(w << 16u, w) >> 16;
    return max(float2(s) / 32767.0f, -1.0f);
}

float3x4 place_of(uint4 bones, float4 weights, uint from)
{
    float3x4 m = 0.0f;
    [unroll] for (uint i = 0u; i < 4u; ++i)
    {
        uint at = from + 3u * bones[i];
        m += weights[i] * float3x4(places[at], places[at + 1u], places[at + 2u]);
    }
    return m;
}

float4 clip(float4 rows[4], float3 p)
{
    return rows[3] + rows[2] * p.z + rows[1] * p.y + rows[0] * p.x;
}

uint4 bytes(uint w)
{
    return uint4(w, w >> 8u, w >> 16u, w >> 24u) & 255u;
}

Skinned surface_vertex(uint index : SV_VertexID)
{
    uint at = 36u * index;
    float3 p = asfloat(vertices.Load3(at));
    uint2 packed = vertices.Load2(at + 12u);
    float2 uv = asfloat(vertices.Load2(at + 20u));
    uint2 bound = vertices.Load2(at + 28u);
    uint4 bones = bytes(bound.x);
    float4 weights = float4(bytes(bound.y)) / 255.0f;
    float3x4 now = place_of(bones, weights, 0u);
    float3x4 last = place_of(bones, weights, 3u * PLACES);
    float3 n = unfolded(halves(packed.x));
    int2 side = int2(packed.y << 16u, packed.y) >> 16;
    float hand = side.x < 0 ? -1.0f : 1.0f;
    side.x = side.x < 0 ? -side.x - 1 : side.x;
    float3 t = unfolded(float2(side) / 32767.0f * 2.0f - 1.0f);

    Skinned v;
    float3 world = mul(now, float4(p, 1.0f));
    v.position = clip(view, world);
    v.normal = mul((float3x3)now, n);
    v.tangent = float4(mul((float3x3)now, t), hand);
    v.uv = uv;
    float4 was = clip(before, mul(last, float4(p, 1.0f)));
    v.was = float3(0.5f * size.x * was.x, -0.5f * size.y * was.y, was.w);
    v.ray = world;
    return v;
}

float4 depth_vertex(uint index : SV_VertexID) : SV_Position
{
    uint at = 36u * index;
    uint2 bound = vertices.Load2(at + 28u);
    float3x4 now = place_of(bytes(bound.x), float4(bytes(bound.y)) / 255.0f, 0u);
    return clip(view, mul(now, float4(asfloat(vertices.Load3(at)), 1.0f)));
}

struct Lit
{
    float4 position : SV_Position;
    float3 ray : TEXCOORD0;
};

Lit lamp_vertex(uint index : SV_VertexID)
{
    uint at = 36u * index;
    uint2 bound = vertices.Load2(at + 28u);
    float3x4 now = place_of(bytes(bound.x), float4(bytes(bound.y)) / 255.0f, 0u);
    Lit v;
    v.ray = mul(now, float4(asfloat(vertices.Load3(at)), 1.0f));
    v.position = clip(view, v.ray);
    return v;
}

float lamp_pixel(Lit v) : SV_Depth
{
    float away = (length(v.ray) + size.y) * size.x;
    return saturate(away + abs(size.z) * max(abs(ddx(away)), abs(ddy(away))));
}

float grain(float2 pixel)
{
    float2 at = pixel + size.z * 5.58823776f;
    return frac(52.9829178f * frac(0.0671105608f * at.x + 0.00583714992f * at.y));
}

float3 packed_normal(float3 n)
{
    n /= abs(n.x) + abs(n.y) + abs(n.z);
    float t = saturate(-n.z);
    n.xy += float2(n.x >= 0.0f ? t : -t, n.y >= 0.0f ? t : -t);
    uint2 e = uint2(2047.5f * n.xy + 2047.5f);
    uint w = e.x | (e.y << 12u);
    return float3(w & 255u, (w >> 8u) & 255u, (w >> 16u) & 255u) / 255.0f;
}

float4 shared_light(float3 c)
{
    c = clamp(c, 0.0f, 65408.0f);
    float top = max(max(c.x, c.y), max(c.z, 1.52587891e-5f));
    uint up = (asuint(top) + 0x07804000u) & 0x7F800000u;
    uint3 parts = asuint(c + asfloat(up));
    uint w = ((up << 4u) + 0x10000000u) | (parts.z << 18u) | (parts.y << 9u) | (parts.x & 0x1FFu);
    return float4(bytes(w)) / 255.0f;
}

Surface surface_pixel(Skinned v, bool front : SV_IsFrontFace)
{
    Material m = materials[which];
    float noise = grain(v.position.xy);
    if (noise >= state.y) discard;
    float3 n = normalize(v.normal);
    float2 dx = ddx(v.uv);
    float2 dy = ddy(v.uv);
    float4 colour = m.colour;
    if (m.has.x != 0.0f) colour *= maps[4u * which].SampleGrad(wrapped, v.uv, dx, dy);
    if (m.has.y != 0.0f)
    {
        float2 bump = (maps[4u * which + 1u].SampleGrad(wrapped, v.uv, dx, dy).xy * 2.0f - 1.0f) * m.how.x;
        float3 t = normalize(v.tangent.xyz - n * dot(n, v.tangent.xyz));
        float3 b = cross(n, t) * v.tangent.w;
        n = normalize(t * bump.x + b * bump.y + n * sqrt(max(1e-4f, 1.0f - dot(bump, bump))));
    }
    float3 facing = normalize(-v.ray);
    if (m.how.w != 0.0f && !front) n = -n;
    n = dot(n, facing) < -0.2f ? normalize(n - 1.2f * dot(n, facing) * facing) : n;
    float3 kind = float3(1.0f, m.how.yz);
    if (m.has.z != 0.0f) kind *= maps[4u * which + 2u].SampleGrad(wrapped, v.uv, dx, dy).xyz;
    float rough = clamp(kind.y, 0.04f, 1.0f);
    float metal = saturate(kind.z);
    float3 nx = ddx_coarse(n);
    float3 ny = ddy_coarse(n);
    rough = saturate(rough + sqrt(min(0.18f, 0.15915494f * (dot(nx, nx) + dot(ny, ny)))));
    float3 glow = 0.0f;
    if (m.has.w != 0.0f) glow = m.glow.xyz * m.glow.w * maps[4u * which + 3u].SampleGrad(wrapped, v.uv, dx, dy).xyz;
    float shine = max(glow.x, max(glow.y, glow.z));
    float3 base = saturate(colour.xyz) * lerp(1.0f, kind.x, 0.5f);
    float wet = saturate(state.x);
    rough = lerp(rough, clamp(0.45f * rough, 0.22f, rough), wet);
    float3 diffuse = base * (1.0f - metal) * lerp(1.0f, 0.5f, wet);
    float3 f0 = lerp(0.04f, base, metal);
    bool lit = shine > 0.004f;
    float thin = m.how.w != 0.0f ? 0.8f * saturate(colour.w) : 0.0f;
    bool sheer = !lit && thin > 0.02f;
    float off = noise / 127.5f - 1.0f / 255.0f;

    Surface o;
    o.diffuse = float4(diffuse, (lit ? 4.0f : sheer ? 5.0f : 0.0f) / 255.0f);
    o.normal = float4(1.0f - rough, packed_normal(n));
    o.specular = float4(sqrt(1.0f - sqrt(1.0f - saturate(f0))), lit ? 0.0f : sheer ? thin : 0.5f);
    o.more = float4(saturate(0.5f + off), saturate(off), 1.0f, 1.0f);
    o.moved = v.was.xy / v.was.z - v.position.xy + 0.5f * size.xy;
    o.extra = lit ? shared_light(glow * GLOW) : 0.0f;
    return o;
}
