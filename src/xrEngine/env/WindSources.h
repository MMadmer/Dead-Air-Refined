// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The local sources of the wind (docs/dead-air/MODDING.md, "Wind"): the air that a blast, an anomaly, a rotor or a fan
// moves about a place. The engine asks them through EnvironmentFrame::AirAt; the renderer keeps the plants' answer to them
// and the air they move in volumes round the camera (src/Layers/Vulkan/Render/da_wind_local.cpp). Both read one text of
// the shapes (r3\da_wind_source.h).
#pragma once

#include "xrCore/_vector3d.h"
#include "xrCommon/xr_vector.h"

namespace env
{
struct WindSource
{
    enum class Shape : u8
    {
        blast, // a front that runs out from the centre to the radius, once
        push, // air pressed out from the centre
        pull, // air drawn into the centre
        vortex, // air that turns about the axis, clockwise seen from its tip
        downwash, // under a rotor: down to the ground and out over it
        jet // along the axis, as from a pipe
    };

    Shape shape{};
    Fvector pos{};
    Fvector axis{0.f, 1.f, 0.f};
    // Metres: how far it reaches; of a downwash the rotor's radius, of a jet its length.
    float radius{};
    // Metres: of a vortex half its height, of a downwash the rotor's height over the ground, of a jet its width at the end.
    float height{};
    // 1 lays the grass down and blows at six metres per second.
    float strength{1.f};
    // Seconds up to the strength, at it, and back to nothing. A blast keeps its own time; a held source has no `hold`.
    float rise{};
    float hold{};
    float fall{};
};

// A source as one frame has it, in the layout of the shaders (r3\da_wind_source.h da_wind_src).
struct WindSourceRow
{
    Fvector pos{};
    float reach{};
    Fvector axis{};
    float size{};
    float amplitude{};
    float shape{};
    float from{};
    float to{};

    // The radius of the sphere about `pos` past which the source gives nothing.
    float Bound() const;
};
static_assert(sizeof(WindSourceRow) == 48);

// The sources of one frame, the nearest to the camera first.
struct WindField
{
    static constexpr u32 max_rows = 512;

    xr_vector<WindSourceRow> rows;
    // Of every row, how much sky there is over it (OpennessFrame::Sky); empty where nobody has asked.
    xr_vector<float> skies;

    // The push of the air at a point, in units of strength. A source moves the air on its own side of a roof: `sky` is
    // the point's own; less than nothing takes every source for one of the same side.
    Fvector PushAt(const Fvector& pos, float sky = -1.f) const;
    // Whether a source moves the air anywhere within a radius of a point.
    bool Reaches(const Fvector& pos, float radius = 0.f) const;
    // Which rows a place has to ask: after `rows` are set.
    void Index();

private:
    // A row as a cell keeps it: the sphere past which it gives nothing.
    struct Item
    {
        Fvector pos;
        float bound;
        bool Holds(const Fvector& p, float radius = 0.f) const { return pos.distance_to_sqr(p) < _sqr(bound + radius); }
    };
    // Cells of the ground, wrapped, and after them one for the wide sources, which every place asks: a cell's items are
    // [m_first[cell], m_first[cell + 1]).
    static constexpr int cells = 16;
    static constexpr float cell_size = 16.f;
    static constexpr u32 wide_cell = u32(cells * cells);
    static constexpr float wide = 2.f * cell_size;

    static int CellAt(float x) { return iFloor(x * (1.f / cell_size)); }
    static u32 Cell(int x, int z) { return u32((z & (cells - 1)) * cells + (x & (cells - 1))); }
    // Calls fn(cell) for the cells of the ground a square about a point touches.
    template <typename Fn>
    static void ForCells(const Fvector& pos, float reach, const Fn& fn);
    template <typename Fn>
    void ForItems(u32 cell, const Fn& fn) const;

    xr_vector<u32> m_first;
    xr_vector<Item> m_items;
    xr_vector<u16> m_rows; // of every item
};

class WindSources
{
public:
    // A source that lives by its own times.
    void Submit(const WindSource& source);
    // A source that lives as long as its owner says it every frame, and falls when the owner is silent. An owner has one
    // source; 0 is nobody: such a source is told by its place.
    void Hold(u32 owner, const WindSource& source);

    void Pack(float time, const Fvector& eye, WindField& field);

private:
    struct Live
    {
        WindSource what;
        float start{};
        float front{}; // a blast: where the last frame left it
    };
    struct Held : Live
    {
        u32 owner{};
        float said{}; // last
        float level{}; // the share of its strength it has risen to
    };
    static void Begin(Live& live, const WindSource& source);
    // The row of a source at a share of its strength.
    static WindSourceRow Row(Live& live, float share, float time);

    xr_vector<Live> m_timed; // in the order they were said
    xr_vector<Held> m_held; // by their owners
    float m_time{-1.f};

    // Of the frame being packed: every row, and the order they go in.
    struct Place
    {
        float distance2;
        u32 row;
    };
    xr_vector<WindSourceRow> m_packed;
    xr_vector<Place> m_order;
};
} // namespace env
