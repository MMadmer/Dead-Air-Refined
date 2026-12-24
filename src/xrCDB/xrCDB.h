#pragma once

#include "xrCDB_tree.h"
#include "Common/Noncopyable.hpp"
#include "xrCore/math_constants.h"
#include "xrCore/_vector3d.h"
#include "xrCommon/xr_vector.h"

// forward declarations
class CFrustum;

struct Fbox3;
using Fbox = Fbox3;
struct vox_collider;

#pragma pack(push, 8)
namespace CDB
{
// Triangle
class TRI //*** 16 bytes total (was 32 :)
{
public:
    u32 verts[3]; // 3*4 = 12b
    union
    {
        u32 dummy; // 4b
        struct
        {
            u32 material : 14; //
            u32 suppress_shadows : 1; //
            u32 suppress_wm : 1; //
            u32 sector : 16; //
        };
    };

public:
    [[nodiscard]]
    auto IDvert(const size_t ID) const { return verts[ID]; }
};

static_assert(std::is_trivial_v<TRI> && std::is_standard_layout_v<TRI>);
static_assert(sizeof(TRI) == 16, "TRI always should be 16 bytes on any architecture.");

// Build callback
using build_callback = void(Fvector* V, u32 Vcnt, TRI* T, u32 Tcnt, void* params);
using remapping_materials_callback = void(TRI* T, u32 Tcnt, xr_map<u16, shared_str>& gameMtls);

// A triangle a ray meets, as ray_visit hands it over.
struct RAY_HIT
{
    Fvector verts[3];
    u32 id;
    u32 material;
    float range;
};
// False: enough, the query ends.
using ray_visitor = bool(void* context, const RAY_HIT& hit);
// False: the ray goes through a triangle of this material.
using ray_filter = bool(const void* context, u32 material);

// Model definition
class MODEL : Noncopyable
{
    friend class COLLIDER;
    friend void ray_visit(u32, const MODEL&, const Fvector&, const Fvector&, float, ray_visitor*, void*);
    friend bool ray_nearest(
        u32, const MODEL&, const Fvector&, const Fvector&, float, ray_filter*, const void*, RAY_HIT&);

    Tree tree;

    // tris
    u32 tris_count{};
    u32 verts_count{};
    TRI* tris{};
    Fvector* verts{};

    vox_collider* terrain{};

public:
    MODEL() = default;
    ~MODEL() { clear(); }

    [[nodiscard]]
    auto get_verts_count() const { return verts_count; }
    [[nodiscard]]
    auto get_tris_count() const { return tris_count; }

    [[nodiscard]]
    const auto* get_verts() const { return verts; }
    [[nodiscard]]
    auto get_verts() { return verts; }
    [[nodiscard]]
    const auto* get_tris() const { return tris; }
    [[nodiscard]]
    auto get_tris() { return tris; }

    // Takes copies; the callback changes them before the tree is made over them.
    void build(const Fvector* V, u32 Vcnt, const TRI* T, u32 Tcnt, build_callback* bc = nullptr, void* bcp = nullptr);
    // The arrays themselves, of xr_alloc: the model's from here on.
    void adopt(Fvector* V, u32 Vcnt, TRI* T, u32 Tcnt);
    // Lets the arrays and the tree go: the model is to be built again.
    void clear();

    // A voxel terrain beside the tree (docs/dead-air/VOXEL_TERRAIN.md, "Collision"): every ray and box query goes on into
    // it. The arrays move into the collider's, the model's own triangles in front, so an index a query answers reads the
    // same arrays whichever it is; get_tris_count stays the count of the model's own. Null takes it off again.
    void attach_terrain(vox_collider* collider);
    [[nodiscard]]
    vox_collider* get_terrain() const { return terrain; }
    // What the terrain's triangles kept from an earlier query are good for: 0 without a terrain, else its serial.
    u32 terrain_serial() const;

    [[nodiscard]]
    size_t memory() const;
};

// Collider result
struct RESULT
{
    Fvector verts[3];
    union
    {
        u32 dummy; // 4b
        struct
        {
            u32 material : 14; //
            u32 suppress_shadows : 1; //
            u32 suppress_wm : 1; //
            u32 sector : 16; //
        };
    };
    int id;
    float range;
    float u, v;
};

// Collider Options
enum
{
    OPT_CULL = (1 << 0),
    OPT_ONLYFIRST = (1 << 1),
    OPT_ONLYNEAREST = (1 << 2),
    OPT_FULL_TEST = (1 << 3) // for box & frustum queries - enable class III test(s)
};

// Collider itself
class COLLIDER
{
    // Result management
    xr_vector<RESULT> rd;

public:
    ~COLLIDER();

    void ray_query(u32 ray_mode, const MODEL* m_def, const Fvector& r_start, const Fvector& r_dir, float r_range = 10000.f);
    void box_query(u32 box_mode, const MODEL* m_def, const Fvector& b_center, const Fvector& b_dim);
    void frustum_query(u32 frustum_mode, const MODEL* m_def, const CFrustum& F);

    ICF RESULT* r_begin() { return &*rd.begin(); };
    ICF xr_vector<RESULT>* r_get() { return &rd; };
    RESULT& r_add();
    void r_free();
    ICF size_t r_count() { return rd.size(); };
    ICF void r_clear() { rd.clear(); };
    ICF void r_clear_compact() { rd.clear(); };
};

// Every triangle the ray meets, in no order: for a question that can be answered before the last of them. Keeps nothing
// and allocates nothing. Of the modes OPT_CULL counts.
void ray_visit(u32 ray_mode, const MODEL& model, const Fvector& start, const Fvector& dir, float range, ray_visitor* visitor,
    void* context);
// The nearest triangle of those the filter takes, or of all without one, and of two at one distance the one with the lower
// number; false when there is none. Nothing behind what it has found is looked at. Otherwise like ray_visit.
[[nodiscard]] bool ray_nearest(u32 ray_mode, const MODEL& model, const Fvector& start, const Fvector& dir, float range,
    ray_filter* takes, const void* context, RAY_HIT& hit);

//
class Collector
{
    xr_vector<Fvector> verts;
    xr_vector<TRI> faces;

    u32 VPack(const Fvector& V, float eps);

public:
    void add_face_packed_D(const Fvector& v0, const Fvector& v1, const Fvector& v2, u32 dummy, float eps = EPS);
    void calc_adjacency(xr_vector<u32>& dest) const;

    [[nodiscard]]
    auto getVS() const { return verts.size(); }
    [[nodiscard]]
    auto getTS() const { return faces.size(); }

    [[nodiscard]]
    auto getV() const { return &verts.front(); }
    [[nodiscard]]
    auto getT() const { return &faces.front(); }

    [[nodiscard]]
    auto getV() { return &verts.front(); }
    [[nodiscard]]
    auto getT() { return &faces.front(); }

    void clear()
    {
        verts.clear();
        faces.clear();
    }
};
} // namespace CDB
#pragma pack(pop)
