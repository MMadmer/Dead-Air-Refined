#include "stdafx.h"
#pragma hdrstop

#include "Frustum.h"

//////////////////////////////////////////////////////////////////////
void CFrustum::set(const size_t index, const Fplane& plane)
{
    planes[index] = plane;
    PlaneGroup& group = groups[index / 4];
    const size_t lane = index % 4;
    group.x[lane] = plane.n.x;
    group.y[lane] = plane.n.y;
    group.z[lane] = plane.n.z;
    group.d[lane] = plane.d;
}

void CFrustum::_add(Fplane& P)
{
    VERIFY(p_count < FRUSTUM_MAXPLANES);
    set(p_count++, P);
}

void CFrustum::_add(const Fvector& P1, const Fvector& P2, const Fvector& P3)
{
    Fplane plane;
    plane.build_precise(P1, P2, P3);
    _add(plane);
}

//////////////////////////////////////////////////////////////////////
bool CFrustum::testPolyInside_dirty(Fvector* p, size_t count) const
{
    Fvector* e = p + count;
    for (u32 i = 0; i < p_count; i++)
    {
        const Fplane& P = planes[i];
        for (Fvector* I = p; I != e; I++)
            if (P.classify(*I) > 0)
                return false;
    }
    return true;
}

//////////////////////////////////////////////////////////////////////
void CFrustum::CreateFromPoints(const Fvector* p, size_t count, const Fvector& COP)
{
    VERIFY(count < FRUSTUM_MAXPLANES);
    VERIFY(count >= 3);

    _clear();
    for (size_t i = 1; i < count; i++)
        _add(COP, p[i - 1], p[i]);
    _add(COP, p[count - 1], p[0]);
}

void CFrustum::CreateFromPlanes(Fplane* p, size_t count)
{
    p_count = 0;
    for (size_t i = 0; i < count; i++)
    {
        const float denom = 1.0f / p[i].n.magnitude();
        Fplane plane;
        plane.n.set(p[i].n.x * denom, p[i].n.y * denom, p[i].n.z * denom);
        plane.d = p[i].d * denom;
        _add(plane);
    }
}

void CFrustum::CreateFromPortal(sPoly* poly, const Fvector& vBase, const Fmatrix& view)
{
    Fplane P;
    P.build_precise((*poly)[0], (*poly)[1], (*poly)[2]);

    if (poly->size() > 6)
    {
        SimplifyPoly_AABB(poly, P);
        P.build_precise((*poly)[0], (*poly)[1], (*poly)[2]);
    }

    // Check plane orientation relative to viewer
    // and reverse if needed
    if (P.classify(vBase) < 0)
    {
        std::reverse(poly->begin(), poly->end());
        P.build_precise((*poly)[0], (*poly)[1], (*poly)[2]);
    }

    // Base creation
    CreateFromPoints(poly->begin(), poly->size(), vBase);

    // The portal's own plane is no near plane: what belongs to the sector behind may stick out through the opening.

    // Far clipping plane
    const Fmatrix& M = view;
    P.n.x = -(M._14_ - M.i.z);
    P.n.y = -(M._24_ - M.j.z);
    P.n.z = -(M._34_ - M.k.z);
    P.d = -(M._44_ - M.c.z);
    float denom = 1.0f / P.n.magnitude();
    P.n.x *= denom;
    P.n.y *= denom;
    P.n.z *= denom;
    P.d *= denom;
    _add(P);
}

void CFrustum::SimplifyPoly_AABB(sPoly* poly, Fplane& plane)
{
    Fmatrix mView, mInv;
    Fvector from, up, right, y;
    from.set((*poly)[0]);
    y.set(0, 1, 0);
    if (_abs(plane.n.y) > 0.99f)
        y.set(1, 0, 0);
    right.crossproduct(y, plane.n);
    up.crossproduct(plane.n, right);
    mView.build_camera_dir(from, plane.n, up);

    // Project and find extents
    Fvector2 min, max;
    min.set(flt_max, flt_max);
    max.set(flt_min, flt_min);
    for (auto& v : *poly)
    {
        Fvector2 tmp;
        mView.transform_tiny32(tmp, v);
        min.min(tmp.x, tmp.y);
        max.max(tmp.x, tmp.y);
    }

    // Build other 2 points and inverse project
    Fvector2 p1, p2;
    p1.set(min.x, max.y);
    p2.set(max.x, min.y);
    mInv.invert(mView);
    poly->clear();

    mInv.transform_tiny23(poly->last(), min);
    poly->inc();
    mInv.transform_tiny23(poly->last(), p1);
    poly->inc();
    mInv.transform_tiny23(poly->last(), max);
    poly->inc();
    mInv.transform_tiny23(poly->last(), p2);
    poly->inc();
}

void CFrustum::CreateOccluder(Fvector* p, size_t count, Fvector& vBase, CFrustum& clip)
{
    VERIFY(count < FRUSTUM_SAFE);
    VERIFY(count >= 3);

    bool edge[FRUSTUM_SAFE];
    float cls[FRUSTUM_SAFE];
    std::memset(edge, 0, sizeof(edge));
    for (size_t i = 0; i < clip.p_count; i++)
    {
        // classify all points relative to plane #i
        const Fplane& P = clip.planes[i];
        for (size_t j = 0; j < count; j++)
            cls[j] = _abs(P.classify(p[j]));

        // test edges to see which lies directly on plane
        for (size_t j = 0; j < count; j++)
        {
            if (cls[j] < EPS_L)
            {
                size_t next = j + 1;
                if (next >= count)
                    next = 0;
                if (cls[next] < EPS_L)
                {
                    // both points lies on plane - mark as 'open'
                    edge[j] = true;
                }
            }
        }
    }

    // here we have all edges marked accordenly to 'open' / 'closed' classification
    _clear();
    _add(p[0], p[1], p[2]); // main plane
    for (size_t i = 0; i < count; i++)
    {
        if (!edge[i])
        {
            size_t next = i + 1;
            if (next >= count)
                next = 0;
            _add(vBase, p[i], p[next]);
        }
    }
}

sPoly* CFrustum::ClipPoly(sPoly& S, sPoly& D) const
{
    sPoly* src = &D;
    sPoly* dest = &S;
    for (u32 i = 0; i < p_count; i++)
    {
        // cache plane and swap lists
        const Fplane& P = planes[i];
        std::swap(src, dest);
        dest->clear();

        // classify all points relative to plane #i
        float cls[FRUSTUM_SAFE];
        for (u32 j = 0; j < src->size(); j++)
            cls[j] = P.classify((*src)[j]);

        // clip everything to this plane
        cls[src->size()] = cls[0];
        src->push_back((*src)[0]);
        Fvector D2;
        float denum, t;
        for (u32 j = 0; j < src->size() - 1; j++)
        {
            if ((*src)[j].similar((*src)[j + 1], EPS_S))
                continue;

            if (negative(cls[j]))
            {
                dest->push_back((*src)[j]);
                if (positive(cls[j + 1]))
                {
                    // segment intersects plane
                    D2.sub((*src)[j + 1], (*src)[j]);
                    denum = P.n.dotproduct(D2);
                    if (denum != 0)
                    {
                        t = -cls[j] / denum; // VERIFY(t<=1.f && t>=0);
                        dest->last().mad((*src)[j], D2, t);
                        dest->inc();
                    }
                }
            }
            else
            {
                // J - outside
                if (negative(cls[j + 1]))
                {
                    // J+1  - inside
                    // segment intersects plane
                    D2.sub((*src)[j + 1], (*src)[j]);
                    denum = P.n.dotproduct(D2);
                    if (denum != 0)
                    {
                        t = -cls[j] / denum; // VERIFY(t<=1.f && t>=0);
                        dest->last().mad((*src)[j], D2, t);
                        dest->inc();
                    }
                }
            }
        }

        // here we end up with complete polygon in 'dest' which is inside plane #i
        if (dest->size() < 3)
            return nullptr;
    }
    return dest;
}

bool CFrustum::CreateFromClipPoly(Fvector* p, size_t count, Fvector& vBase, CFrustum& clip)
{
    VERIFY(count < FRUSTUM_MAXPLANES);
    VERIFY(count >= 3);

    sPoly poly1(p, count);
    sPoly poly2;
    sPoly* dest = clip.ClipPoly(poly1, poly2);

    // here we end up with complete frustum-polygon in 'dest'
    if (!dest)
        return false;

    CreateFromPoints(dest->begin(), dest->size(), vBase);
    return true;
}

void CFrustum::CreateFromMatrix(Fmatrix& M, u32 mask)
{
    VERIFY(_valid(M));
    p_count = 0;

    const Fvector4 w{ M._14_, M._24_, M._34_, M._44_ };
    const auto add = [this](const float x, const float y, const float z, const float d) {
        const float denom = 1.0f / Fvector{ x, y, z }.magnitude();
        Fplane plane;
        plane.n.set(x * denom, y * denom, z * denom);
        plane.d = d * denom;
        _add(plane);
    };
    if (mask & FRUSTUM_P_LEFT)
        add(-(w.x + M.i.x), -(w.y + M.j.x), -(w.z + M.k.x), -(w.w + M.c.x));
    if (mask & FRUSTUM_P_RIGHT)
        add(-(w.x - M.i.x), -(w.y - M.j.x), -(w.z - M.k.x), -(w.w - M.c.x));
    if (mask & FRUSTUM_P_TOP)
        add(-(w.x - M.i.y), -(w.y - M.j.y), -(w.z - M.k.y), -(w.w - M.c.y));
    if (mask & FRUSTUM_P_BOTTOM)
        add(-(w.x + M.i.y), -(w.y + M.j.y), -(w.z + M.k.y), -(w.w + M.c.y));
    if (mask & FRUSTUM_P_FAR)
        add(-(w.x - M.i.z), -(w.y - M.j.z), -(w.z - M.k.z), -(w.w - M.c.z));
    if (mask & FRUSTUM_P_NEAR)
        add(-(w.x + M.i.z), -(w.y + M.j.z), -(w.z + M.k.z), -(w.w + M.c.z));
}
