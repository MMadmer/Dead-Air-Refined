// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The sprites of all particles of a frame (docs/dead-air/LIT_PARTICLES.md): an effect writes a record per particle, one
// compute pass (da_particle_quads.cs) turns the records into the vertices every pass of the frame draws.
#pragma once

namespace xray::render
{
namespace PS
{
class CParticleEffect;
}

// What an effect says of its sprites. The shader's structure of the same name.
struct ParticleQuadEffect
{
    enum : u32
    {
        AlignedToPath = 1 << 0, // turned along the way of the particle
        StillInPlane = 1 << 1, // one that stands lies in the plane of still_top and still_right
        MovingFacesWay = 1 << 2, // one that moves faces its way
        Framed = 1 << 3, // a frame of the texture, else the whole
        Blended = 1 << 4, // on the way to the next frame
        FadesColor = 1 << 5, // what `fade` takes from: the light of an additive sprite,
        FadesAlpha = 1 << 6, // the coverage of a blended one,
        FadesSize = 1 << 7, // the size of any other
    };
    Fvector4 frame[3]; // from the particles' space to the world's
    Fvector still_top; // the way of a particle that stands, or the top of its plane
    float fade; // 1 is whole
    Fvector still_right;
    u32 flags;
    Fvector2 velocity_scale;
    Fvector2 frame_size;
    u32 frame_columns;
    u32 frame_count;
    u32 pad[2];
};
static_assert(sizeof(ParticleQuadEffect) == 112);

struct ParticleQuadRecord
{
    Fvector pos;
    float rotation;
    Fvector2 size;
    u32 color;
    u32 effect;
    Fvector vel;
    u16 frame; // in 1/255 of a frame
    u16 backward; // the flipbook runs from its end
};
static_assert(sizeof(ParticleQuadRecord) == 48);

class ParticleQuads
{
    struct Gpu;

    Lock m_lock;
    xr_vector<PS::CParticleEffect*> m_waiting;

    xr_vector<ParticleQuadEffect> m_effects;
    xr_vector<ParticleQuadRecord> m_records;
    u32 m_effect_count{};
    u32 m_count{};
    u32 m_stage{};
    bool m_uploaded{};
    Gpu* m_gpu{};

public:
    ParticleQuads() = default;
    ParticleQuads(const ParticleQuads&) = delete;
    ParticleQuads& operator=(const ParticleQuads&) = delete;
    ~ParticleQuads() { Destroy(); }

    void Create();
    void Destroy();

    // Within the particles' stage of the frame, from any thread: the effect has sprites to show.
    void Add(PS::CParticleEffect& effect);
    // The stage is over: every effect writes its records.
    void Write();
    // On the immediate context, before anything draws: the vertices for this camera.
    void Expand(CBackend& cmd_list);

    // An effect draws what it wrote in this stage, and nothing of an earlier one.
    u32 Stage() const { return m_stage; }
    // What the sprites are drawn from, four vertices each; null when the device cannot make them.
    SGeometry* Geometry() const;
};
} // namespace xray::render
