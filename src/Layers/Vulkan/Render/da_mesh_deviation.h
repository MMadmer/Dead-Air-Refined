// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How far a simplified surface is from the one it stands for (docs/dead-air/CLUSTERS.md, "The error of a level"): the
// distance between them both ways, and how far what is drawn on it - its pictures, its normals - has moved, all in the
// units of the positions. The hierarchy of clusters and the levels of detail of the models choose what to draw by this
// number alone. Pure geometry with no engine types.
#pragma once

#include <cstdint>
#include <vector>

namespace da_mesh
{
// What an attribute is: for its weight in the simplifier and for what is compared of two surfaces.
enum AttrKind : uint8_t
{
    akNormal,
    akTangent,
    akColor,
    akUV, // the u and the v of one set side by side
    akIgnore,
};

struct SurfaceInput
{
    const float* positions{}; // three floats a vertex
    const float* attributes{}; // attr_count floats a vertex
    uint32_t attr_count{};
    const uint8_t* attr_kinds{}; // AttrKind per attribute
    const uint32_t* indices{}; // three a triangle
    uint32_t tri_count{};
};

// A point of a surface: the way the surface faces there, and how wide the piece it is a point of is - the second of its
// three sides, a plank's width, a wire's thickness. No point is farther from another surface than that: a piece that
// has gone is no more than itself missing.
struct SurfacePoint
{
    float at[3];
    float facing[3];
    float width;
};

// The triangles of a mesh under a tree of boxes. It keeps the pointers of its input.
class Surface
{
public:
    explicit Surface(const SurfaceInput& input);

    // The points that stand for the surface where another one is measured against it: the middle of each triangle and
    // every vertex once. `of` takes the triangle of each.
    void sample(std::vector<SurfacePoint>& points, std::vector<uint32_t>& of) const;

    // The distance from a point to the nearest triangle that faces its way, and which one it is (~0u for none). A distance
    // not over `enough` is as good as the least one.
    float distance(const SurfacePoint& point, float enough, uint32_t* nearest = nullptr) const;

    // How far this surface is from `original` and what is drawn on it from what is drawn there, never less than `most`.
    float strays_from(const Surface& original, float most) const;

private:
    static constexpr uint32_t kMaxSets = 4;
    struct Triangle
    {
        float corner[3][3];
        float facing[3]; // of unit length, none for one without an area
        float size; // the root of its area
        uint32_t vertex[3];
    };
    struct Node
    {
        float low[3], high[3];
        uint32_t first, count; // an inner node: its second child and 0
    };
    // The moments of a piece's surface.
    struct Spread
    {
        double area{}, first[3]{}, second[6]{};
        float width() const;
    };
    struct Look
    {
        float normal[3];
        float set[kMaxSets][2];
    };

    uint32_t build(uint32_t first, uint32_t count);
    template <typename Visit>
    void visit(const float* point, float& reach, Visit&& triangle) const;
    Look look(const Triangle& triangle, float u, float v) const;
    float difference(const Look& look, float size, const Triangle& triangle, float u, float v) const;

    SurfaceInput in;
    int32_t normal{-1};
    uint32_t sets{};
    uint32_t set_at[kMaxSets]{};
    std::vector<Triangle> triangles; // in the order of the tree
    std::vector<uint32_t> ids; // theirs in the input
    std::vector<Node> nodes;
};

// How far `made` is from the surface it was made of, both ways.
float deviation(const Surface& original, const Surface& made);
} // namespace da_mesh
