// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How open a place is to the sky and to the wind, as a lookup: maps made of the level's static collision as it is loaded,
// with the voxel terrain as it stands now beside them. No question casts a ray, so whoever is in the wind or in the rain
// asks as often as it likes, on any thread.
#pragma once

#include "xrCDB/xrCDB.h"
#include "xrCommon/xr_smart_pointers.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/_fbox.h"

struct vox_field;
class CVoxelTerrain;

namespace env
{
// What a level is made of for the maps: its triangles and what each game material does to what falls and blows.
struct OpennessSource
{
    enum Kind : u8
    {
        solid,
        crown, // leaves: the rain falls through, the wind loses a part of itself
        nothing, // water, and what is there for bullets or for the ear alone
    };
    const Fvector* vertices{};
    const CDB::TRI* triangles{};
    u32 count{};
    Fbox bounds{};
    xr_vector<Kind> kinds; // by the triangle's material, solid past the end
};

struct OpennessMap
{
    // The texels of a side at most, and the least metres of one: an eave stays an eave.
    static constexpr int max_side = 2048;
    static constexpr float min_texel = 0.5f;
    // A height as it is kept: 0 for nothing there, else base + (value - 1) * step.
    using Height = u16;

    Fvector2 corner{};
    float texel{};
    float base{}, step{};
    int width{}, depth{}; // texels, z by rows
    xr_vector<Height> roof; // the topmost solid surface at a texel's centre

    // Over two by two of those texels: the span of what stands there and holds the wind, the ground when that hangs clear
    // of it - the edge of a bridge, a fence on legs -, and the top of the leaves.
    struct Block
    {
        Height low, high;
        Height ground;
        Height crown;
    };
    int block_width{}, block_depth{};
    xr_vector<Block> blocks;

    void Bake(const OpennessSource& source);
    bool Valid() const { return !roof.empty(); }

    // The share of the point covered from above, 0..1, soft over a texel.
    float CoverAt(const Fvector& pos) const;
    // A place in blocks from the map's corner, and the block it falls into; null off the map.
    Fvector2 BlockPlace(float x, float z) const;
    const Block* BlockAt(const Fvector2& place) const;
    float Unpack(Height value) const { return value ? base + float(value - 1) * step : -flt_max; }
    // A height on the scale of the kept ones that are not 0.
    float Pack(float y) const { return (y - base) / step + 1.f; }
};

// The openness as one frame has it (EnvironmentFrame::openness).
struct OpennessFrame
{
    // The level's, replaced only as a level is loaded or left; null without one.
    const OpennessMap* map{};
    // The voxel terrain as it stands in this frame, and where it is.
    xr_shared_ptr<const vox_field> terrain;
    Fbox terrain_box{};

    // How much sky there is right over a point: 1 in the open, 0 under anything solid, a crown of leaves being no roof.
    // 0 without a level.
    float Sky(const Fvector& pos) const;
    // How much of the wind reaches a point: the sky's share, less in the lee of a wall or a bank (0.35 close behind it)
    // and under leaves. heading: where the wind blows to, WindFrame::dir.
    float Wind(const Fvector& pos, float heading) const { return Wind(pos, heading, Sky(pos)); }
    // The same where Sky(pos) is known.
    float Wind(const Fvector& pos, float heading, float sky) const;

    // The lowest of what lies under the open sky over a square of that size about a place: its ground, whatever stands on
    // a part of it. With a level alone, as the next one.
    Fvector OpenGround(float x, float z, float size) const;
    // How much of the sun reaches a point under the open sky: none behind what stands in its way, 0.4 through leaves.
    // to_sun: the way to it, a unit long.
    float Sun(const Fvector& pos, const Fvector& to_sun) const;
};

// The owner of the maps.
class Openness
{
public:
    // The level that is being loaded: its static model, with the game's materials.
    void Load(const CDB::MODEL& model, const Fbox& bounds);
    void Reset();
    // The voxel terrain as it is now.
    void Follow(const CVoxelTerrain& terrain);

    const OpennessFrame& State() const { return m_now; }

private:
    OpennessMap m_map;
    OpennessFrame m_now;
};
} // namespace env
