#include "stdafx.h"

#include "xrCDB.h"

#include <limits>

namespace CDB
{
namespace
{
constexpr u32 none = u32(-1);

template <bool bCull>
class ray_triangles
{
protected:
    const TRI* const tris;
    const Fvector* const verts;

    const Fvector pos;
    const Fvector dir;
    Fvector inverse;
    float range;

    ray_triangles(const Fvector* verts, const TRI* tris, const Fvector& start, const Fvector& dir, float range)
        : tris(tris), verts(verts), pos(start), dir(dir), range(range)
    {
        // (A ray along the sides of a box: no division by zero, and none of its NaNs.)
        for (int axis = 0; axis < 3; ++axis)
            inverse[axis] = 1.f / (std::abs(dir[axis]) < 1e-18f ? std::copysign(1e-18f, dir[axis]) : dir[axis]);
    }

    ICF bool hits(const u32* p, float& u, float& v, float& r) const
    {
        const Fvector& p0 = verts[p[0]];
        const Fvector& p1 = verts[p[1]];
        const Fvector& p2 = verts[p[2]];
        Fvector edge1, edge2, tvec, pvec, qvec;
        edge1.sub(p1, p0);
        edge2.sub(p2, p0);
        // The determinant, near zero for a ray in the triangle's plane.
        pvec.crossproduct(dir, edge2);
        const float det = edge1.dotproduct(pvec);
        if constexpr (bCull)
        {
            if (det < EPS)
                return false;
            tvec.sub(pos, p0);
            u = tvec.dotproduct(pvec);
            if (u < 0.f || u > det)
                return false;
            qvec.crossproduct(tvec, edge1);
            v = dir.dotproduct(qvec);
            if (v < 0.f || u + v > det)
                return false;
            const float inv_det = 1.0f / det;
            r = edge2.dotproduct(qvec) * inv_det;
            u *= inv_det;
            v *= inv_det;
        }
        else
        {
            if (det > -EPS && det < EPS)
                return false;
            const float inv_det = 1.0f / det;
            tvec.sub(pos, p0);
            u = tvec.dotproduct(pvec) * inv_det;
            if (u < 0.0f || u > 1.0f)
                return false;
            qvec.crossproduct(tvec, edge1);
            v = dir.dotproduct(qvec) * inv_det;
            if (v < 0.0f || u + v > 1.0f)
                return false;
            r = edge2.dotproduct(qvec) * inv_det;
        }
        return true;
    }

    [[nodiscard]] ICF RAY_HIT met(u32 number, float r) const
    {
        const TRI& T = tris[number];
        return {{verts[T.verts[0]], verts[T.verts[1]], verts[T.verts[2]]}, number, T.face.material, r};
    }

    // Everything whose box the ray meets, in the order of the tree: `query.triangle(number)` takes a triangle and
    // `query.done()` ends it.
    template <typename Query>
    ICF void walk(const Node* nodes, u32 together, Query& query) const
    {
        const auto take = [](void* taker, const u32* numbers, u32 count) {
            Query& query = *static_cast<Query*>(taker);
            const ray_triangles& ray = query;
            fetch_corners(ray.verts, ray.tris, numbers, count);
            for (u32 i = 0; i < count; ++i)
            {
                query.triangle(numbers[i]);
                if (query.done())
                    return false;
            }
            return true;
        };
        simd::tree_walk->ray(nodes, numbers_of(tris), &pos.x, &inverse.x, range, together, &query, take);
    }

    // The closest box first: those behind the nearest hit are never opened. `query.triangle(number)` narrows the range.
    template <typename Query>
    ICF void walk_nearest(const Node* nodes, Query& query) const
    {
        simd::tree_walk->nearest(nodes, numbers_of(tris), &pos.x, &inverse.x, range, &query, [](void* taker, u32 number) {
            Query& query = *static_cast<Query*>(taker);
            query.triangle(number);
            const ray_triangles& ray = query;
            return ray.range;
        });
    }
};

template <bool bCull, bool bFirst, bool bNearest>
class ray_collider : public ray_triangles<bCull>
{
    using base = ray_triangles<bCull>;
    using base::tris, base::verts, base::range, base::hits;

    COLLIDER& dest;

    // The nearest hit so far, written out once the walk is over.
    u32 best = none;
    float best_u = 0.f, best_v = 0.f;
    bool any_hit = false;

    ICF void store(u32 number, float r, float u, float v)
    {
        const TRI& T = tris[number];
        RESULT& R = dest.r_add();
        R.id = int(number);
        R.range = r;
        R.u = u;
        R.v = v;
        R.verts[0] = verts[T.verts[0]];
        R.verts[1] = verts[T.verts[1]];
        R.verts[2] = verts[T.verts[2]];
        R.dummy = T.dummy;
    }

public:
    ray_collider(COLLIDER& dest, const Fvector* verts, const TRI* tris, const Fvector& start, const Fvector& dir, float range)
        : base(verts, tris, start, dir, range), dest(dest)
    {
    }

    ICF bool done() const { return bFirst && any_hit; }

    ICF void triangle(u32 number)
    {
        float u, v, r;
        if (!hits(tris[number].verts, u, v, r) || r <= 0 || r > range)
            return;
        if constexpr (bNearest)
        {
            // Of two triangles at one distance the one with the lower number, whichever the walk came to first.
            if (any_hit && r == range && number > best)
                return;
            best = number;
            best_u = u;
            best_v = v;
            range = r;
        }
        else
            store(number, r, u, v);
        any_hit = true;
    }

    void run(const Node* nodes)
    {
        if constexpr (bNearest && !bFirst)
            this->walk_nearest(nodes, *this);
        else
            this->walk(nodes, bFirst ? 1 : TreeWalkKernels::HELD, *this);
        if constexpr (bNearest)
        {
            if (any_hit)
                store(best, range, best_u, best_v);
        }
    }
};

// Hands every triangle the ray meets to a visitor, until it has enough.
template <bool bCull>
class ray_teller : public ray_triangles<bCull>
{
    using base = ray_triangles<bCull>;
    using base::tris, base::range, base::hits, base::met;

    ray_visitor* const visitor;
    void* const context;
    bool ended = false;

public:
    ray_teller(const Fvector* verts, const TRI* tris, const Fvector& start, const Fvector& dir, float range,
        ray_visitor* visitor, void* context)
        : base(verts, tris, start, dir, range), visitor(visitor), context(context)
    {
    }

    ICF bool done() const { return ended; }

    ICF void triangle(u32 number)
    {
        float u, v, r;
        if (hits(tris[number].verts, u, v, r) && r > 0 && r <= range)
            ended = !visitor(context, met(number, r));
    }

    // Whether the visitor has had enough.
    bool run(const Node* nodes)
    {
        this->walk(nodes, 8, *this);
        return ended;
    }
};

// Finds the nearest of the triangles a filter takes.
template <bool bCull>
class ray_finder : public ray_triangles<bCull>
{
    using base = ray_triangles<bCull>;
    using base::tris, base::range, base::hits, base::met;

    ray_filter* const takes;
    const void* const context;
    u32 best = none;

public:
    ray_finder(const Fvector* verts, const TRI* tris, const Fvector& start, const Fvector& dir, float range,
        ray_filter* takes, const void* context)
        : base(verts, tris, start, dir, range), takes(takes), context(context)
    {
    }

    ICF void triangle(u32 number)
    {
        const TRI& T = tris[number];
        float u, v, r;
        if (!hits(T.verts, u, v, r) || r <= 0 || r > range || (best != none && r == range && number > best) ||
            (takes && !takes(context, T.face.material)))
            return;
        best = number;
        range = r;
    }

    bool run(const Node* nodes, RAY_HIT& hit)
    {
        this->walk_nearest(nodes, *this);
        if (best == none)
            return false;
        hit = met(best, range);
        return true;
    }
};

static_assert(OPT_CULL == VOX_RAY_CULL && OPT_ONLYFIRST == VOX_RAY_FIRST && OPT_ONLYNEAREST == VOX_RAY_NEAREST);

// The voxel terrain after the tree: the nearest hit of both, or every hit.
void terrain_ray(u32 mode, COLLIDER& dest, vox_collider* terrain, const Fvector& start, const Fvector& dir, float range)
{
    const auto fill = [](RESULT& r, const vox_hit& h) {
        for (int i = 0; i < 3; ++i)
            r.verts[i].set(h.v[i][0], h.v[i][1], h.v[i][2]);
        r.dummy = h.dummy;
        r.id = int(h.id);
        r.range = h.range;
        r.u = h.u;
        r.v = h.v_;
    };
    mode &= OPT_CULL | OPT_ONLYFIRST | OPT_ONLYNEAREST;
    if (mode & (OPT_ONLYFIRST | OPT_ONLYNEAREST))
    {
        const bool known = dest.r_count() != 0;
        if (known && mode & OPT_ONLYFIRST)
            return;
        vox_hit hit;
        if (vox_ray(terrain, &start.x, &dir.x, known ? dest.r_begin()->range : range, mode, &hit))
            fill(known ? *dest.r_begin() : dest.r_add(), hit);
        return;
    }
    struct Context
    {
        COLLIDER& dest;
        decltype(fill)& put;
    } context{dest, fill};
    vox_ray_all(
        terrain, &start.x, &dir.x, range, mode,
        [](void* ctx, const vox_hit* hits, uint32_t count) {
            Context& c = *static_cast<Context*>(ctx);
            for (u32 i = 0; i < count; ++i)
                c.put(c.dest.r_add(), hits[i]);
        },
        &context);
}

RAY_HIT met_of(const vox_hit& h)
{
    TRI face;
    face.dummy = h.dummy;
    RAY_HIT hit{{}, h.id, face.face.material, h.range};
    for (int corner = 0; corner < 3; ++corner)
        hit.verts[corner].set(h.v[corner][0], h.v[corner][1], h.v[corner][2]);
    return hit;
}
} // namespace

void COLLIDER::ray_query(u32 ray_mode, const MODEL* model, const Fvector& start, const Fvector& dir, float range)
{
    r_clear();
    if (const Node* nodes = model->tree.root())
    {
        const auto run = [&]<bool Cull, bool First, bool Nearest>() {
            ray_collider<Cull, First, Nearest>(*this, model->verts, model->tris, start, dir, range).run(nodes);
        };
        switch (ray_mode & (OPT_CULL | OPT_ONLYFIRST | OPT_ONLYNEAREST))
        {
        case 0: run.operator()<false, false, false>(); break;
        case 1: run.operator()<true, false, false>(); break;
        case 2: run.operator()<false, true, false>(); break;
        case 3: run.operator()<true, true, false>(); break;
        case 4: run.operator()<false, false, true>(); break;
        case 5: run.operator()<true, false, true>(); break;
        case 6: run.operator()<false, true, true>(); break;
        default: run.operator()<true, true, true>(); break;
        }
    }
    if (model->terrain)
        terrain_ray(ray_mode, *this, model->terrain, start, dir, range);
}

void ray_visit(u32 ray_mode, const MODEL& model, const Fvector& start, const Fvector& dir, float range, ray_visitor* visitor,
    void* context)
{
    if (const Node* nodes = model.tree.root())
    {
        const auto run = [&]<bool Cull>() {
            ray_teller<Cull> teller(model.verts, model.tris, start, dir, range, visitor, context);
            return teller.run(nodes);
        };
        if (ray_mode & OPT_CULL ? run.operator()<true>() : run.operator()<false>())
            return;
    }
    if (!model.terrain)
        return;
    struct Terrain
    {
        ray_visitor* visitor;
        void* context;
        bool ended;
    } terrain{visitor, context, false};
    vox_ray_all(
        model.terrain, &start.x, &dir.x, range, ray_mode & OPT_CULL,
        [](void* ctx, const vox_hit* hits, uint32_t count) {
            Terrain& t = *static_cast<Terrain*>(ctx);
            for (u32 i = 0; i < count && !t.ended; ++i)
                t.ended = !t.visitor(t.context, met_of(hits[i]));
        },
        &terrain);
}

bool ray_nearest(u32 ray_mode, const MODEL& model, const Fvector& start, const Fvector& dir, float range,
    ray_filter* takes, const void* context, RAY_HIT& hit)
{
    bool found = false;
    if (const Node* nodes = model.tree.root())
    {
        const auto run = [&]<bool Cull>() {
            return ray_finder<Cull>(model.verts, model.tris, start, dir, range, takes, context).run(nodes, hit);
        };
        found = ray_mode & OPT_CULL ? run.operator()<true>() : run.operator()<false>();
    }
    vox_hit ground;
    if (!model.terrain ||
        !vox_ray(model.terrain, &start.x, &dir.x, found ? hit.range : range, (ray_mode & OPT_CULL) | OPT_ONLYNEAREST,
            &ground))
        return found;
    const RAY_HIT first = met_of(ground);
    if (!takes || takes(context, first.material))
    {
        hit = first;
        return true;
    }
    // Behind what the ray goes through there may be what it does not.
    struct Terrain
    {
        ray_filter* takes;
        const void* context;
        RAY_HIT& hit;
        bool found;
    } terrain{takes, context, hit, found};
    vox_ray_all(
        model.terrain, &start.x, &dir.x, found ? hit.range : range, ray_mode & OPT_CULL,
        [](void* ctx, const vox_hit* hits, uint32_t count) {
            Terrain& t = *static_cast<Terrain*>(ctx);
            for (u32 i = 0; i < count; ++i)
                if (const RAY_HIT met = met_of(hits[i]);
                    (!t.found || met.range < t.hit.range) && t.takes(t.context, met.material))
                {
                    t.hit = met;
                    t.found = true;
                }
        },
        &terrain);
    return terrain.found;
}
} // namespace CDB
