// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The picture of what a level's occluders hide (docs/dead-air/VULKAN_RENDERER.md, "Occluders"): the depth of the farthest
// thing seen in every pixel. A pixel is taken only where the occluders fill all of it, so a gap narrower than a pixel stays
// open, and holds the farthest depth they have there. A question is refused only when every pixel it touches is nearer than
// what is asked about.
#pragma once

#include "xrCore/_matrix.h"
#include "xrCore/_plane.h"
#include "xrCore/xr_types.h"
#include "xrCommon/xr_vector.h"

#include <span>

namespace xray::render
{
// A view's transform that ends on a screen of 0 to 1, its top first.
inline Fmatrix screen_of(const Fmatrix& view)
{
    const Fmatrix to_screen = {{0.5f, 0.f, 0.f}, 0.f, {0.f, -0.5f, 0.f}, 0.f, {0.f, 0.f, 1.f}, 0.f, {0.5f, 0.5f, 0.f}, 1.f};
    Fmatrix result;
    result.mul(to_screen, view);
    return result;
}

// The occluders. Each edge of a triangle knows the others that run along it: a pixel on the edge is full only with a triangle
// on its other side.
class OcclusionMesh
{
public:
    struct Triangle
    {
        u32 corner[3];
        // Hides from behind as well.
        bool two_sided;
    };

    OcclusionMesh() = default;
    OcclusionMesh(xr_vector<Fvector> points, xr_vector<Triangle> triangles);

    bool empty() const { return m_triangles.empty(); }
    std::span<const Fvector> points() const { return m_points; }
    std::span<const Triangle> triangles() const { return m_triangles; }

private:
    friend class OcclusionBuffer;

    xr_vector<Fvector> m_points;
    xr_vector<Triangle> m_triangles;
    xr_vector<Fplane> m_planes;
    // An edge is three times its triangle and the corner it begins at. Those between the same two corners are a ring: here is
    // the next one of each.
    xr_vector<u32> m_along;
};

class OcclusionBuffer
{
public:
    static constexpr int WIDTH = 256;
    static constexpr int HEIGHT = 144;
    static constexpr int TILE = 8;
    static constexpr int COLUMNS = WIDTH / TILE;
    static constexpr int ROWS = HEIGHT / TILE;

    OcclusionBuffer();

    // One thread draws, over the jobs where that pays. While nobody draws any number of threads may ask. The transform is
    // screen_of the view; an occluder that shows its back to the eye hides nothing.
    void draw(const OcclusionMesh& mesh, const Fmatrix& to_screen, const Fvector& eye);

    // Whether all of a rectangle of the screen is hidden at this depth. What lies off the screen counts as its border; a
    // rectangle that is none is not hidden.
    bool hidden(float left, float top, float right, float bottom, float depth) const;

    // How many triangles the picture is made of.
    u32 triangles_drawn() const { return u32(m_order.size()); }
    float depth(int x, int y) const { return m_depth[y][x]; }
    // The farthest depth of a tile.
    float farthest(int column, int row) const { return m_tiles[row][column]; }

private:
    // A triangle on the screen, with a fourth edge where the near plane cut a corner off. Its functions of a pixel are counted
    // from the pixel (left, top).
    struct Drawn
    {
        // How far inside of each edge the middle of a pixel lies, where half is the farthest a pixel reaches towards it.
        float across[4], down[4], inside[4];
        float per_across[4];
        // The box round each edge, in pixels.
        float low_x[4], low_y[4], high_x[4], high_y[4];
        // Who lies on the other side of it.
        u32 beyond[4];
        // The farthest depth within a pixel, and of the whole.
        float depth, depth_across, depth_down, farthest;
        float nearest;
        s16 left, top, right, bottom;
    };

    // Which way round a triangle is drawn, or that it is not.
    enum class Side : s8
    {
        None,
        Left,
        Right,
    };

    Side place(const OcclusionMesh& mesh, u32 triangle, const Fmatrix& to_screen, const Fvector& eye);
    void join(const OcclusionMesh& mesh, u32 triangle);
    void draw_tiles(int row);
    void draw_rows(u32 triangle, int from, int to);
    float fill_together(u32 triangle, int x, int y, float than) const;

    float m_depth[HEIGHT][WIDTH];
    float m_tiles[ROWS][COLUMNS];

    // By the triangle of the mesh.
    xr_vector<Drawn> m_drawn;
    xr_vector<Side> m_sides;
    // The drawn ones from the nearest on, each under its depth; and the same for every row of tiles.
    xr_vector<u64> m_order;
    xr_vector<u32> m_in_rows;
    u32 m_row_begin[ROWS + 1]{};
};
} // namespace xray::render
