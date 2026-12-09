#pragma once

#   define FVF_COLOR(c) ((c & 0xff00ff00) | ((c >> 16) & 0xff) | ((c & 0xff) << 16u))

namespace xray::render::RENDER_NAMESPACE
{
namespace FVF
{
#pragma pack(push, 4)
struct L
{
    Fvector p;
    u32 color;
    void set(const L& src) { *this = src; };

    void set(float x, float y, float z, u32 C)
    {
        p.set(x, y, z);
        color = C;
    }

    void set(float x, float y, u32 C)
    {
        p.set(x, y, 1.0f);
        color = FVF_COLOR(C);
    }

    void set(const Fvector& _p, u32 C)
    {
        p.set(_p);
        color = C;
    }
};
const u32 F_L = gvk::FVF_XYZ | gvk::FVF_DIFFUSE;

struct V
{
    Fvector p;
    Fvector2 t;
    void set(const V& src) { *this = src; };

    void set(float x, float y, float z, float u, float v)
    {
        p.set(x, y, z);
        t.set(u, v);
    }

    void set(const Fvector& _p, float u, float v)
    {
        p.set(_p);
        t.set(u, v);
    }
};
const u32 F_V = gvk::FVF_XYZ | gvk::FVF_TEX1;

struct LIT
{
    Fvector p;
    u32 color;
    Fvector2 t;
    void set(const LIT& src) { *this = src; };

    void set(float x, float y, float z, u32 C, float u, float v)
    {
        p.set(x, y, z);
        color = C;
        t.set(u, v);
    }

    void set(const Fvector& _p, u32 C, float u, float v)
    {
        p.set(_p);
        color = C;
        t.set(u, v);
    }
};
const u32 F_LIT = gvk::FVF_XYZ | gvk::FVF_DIFFUSE | gvk::FVF_TEX1;

// A particle's vertex: LIT and its flipbook's next frame, t2.xy the same corner in that frame, t2.z the blend toward
// it (ParticleEffect.cpp).
struct LIT_FLIP
{
    Fvector p;
    u32 color;
    Fvector2 t;
    Fvector t2;

    void set(float x, float y, float z, u32 C, float u, float v)
    {
        p.set(x, y, z);
        color = C;
        t.set(u, v);
    }
};
const u32 F_LIT_FLIP = gvk::FVF_XYZ | gvk::FVF_DIFFUSE | gvk::FVF_TEX2 | gvk::FVF_TEXCOORDSIZE2(0) | gvk::FVF_TEXCOORDSIZE3(1);

struct TL
{
    Fvector4 p;
    u32 color;
    Fvector2 uv;
    void set(const TL& src) { *this = src; };
    void set(float x, float y, u32 c, Fvector2& t) { set(x, y, .0001f, .9999f, c, t.x, t.y); };
    void set(float x, float y, u32 c, float u, float v) { set(x, y, .0001f, .9999f, c, u, v); };
    void set(int x, int y, u32 c, float u, float v) { set(float(x), float(y), .0001f, .9999f, c, u, v); };

    void set(float x, float y, float z, float w, u32 c, float u, float v)
    {
        p.set(x, y, z, w);
        color = c;
        uv.x = u;
        uv.y = v;
    };

    void transform(const Fvector& v, const Fmatrix& matSet)
    {
        // Transform it through the matrix set. Takes in mean projection.
        // Finally, scale the vertices to screen coords.
        // Note 1: device coords range from -1 to +1 in the viewport.
        // Note 2: the p.z-coordinate will be used in the z-buffer.
        p.w = matSet._14 * v.x + matSet._24 * v.y + matSet._34 * v.z + matSet._44;
        p.x = (matSet._11 * v.x + matSet._21 * v.y + matSet._31 * v.z + matSet._41) / p.w;
        p.y = -(matSet._12 * v.x + matSet._22 * v.y + matSet._32 * v.z + matSet._42) / p.w;
        p.z = (matSet._13 * v.x + matSet._23 * v.y + matSet._33 * v.z + matSet._43) / p.w;
    };
};
const u32 F_TL = gvk::FVF_XYZRHW | gvk::FVF_DIFFUSE | gvk::FVF_TEX1;

struct TL2uv
{
    Fvector4 p;
    u32 color;
    Fvector2 uv[2];
    void set(const TL2uv& src) { *this = src; };

    void set(float x, float y, u32 c, Fvector2& t0, Fvector2& t1)
    {
        set(x, y, .0001f, .9999f, c, t0.x, t0.y, t1.x, t1.y);
    };

    void set(float x, float y, float z, float w, u32 c, Fvector2& t0, Fvector2& t1)
    {
        set(x, y, z, w, c, t0.x, t0.y, t1.x, t1.y);
    };

    void set(float x, float y, u32 c, float u, float v, float u2, float v2)
    {
        set(x, y, .0001f, .9999f, c, u, v, u2, v2);
    };

    void set(int x, int y, u32 c, float u, float v, float u2, float v2)
    {
        set(float(x), float(y), .0001f, .9999f, c, u, v, u2, v2);
    };

    void set(float x, float y, float z, float w, u32 c, float u, float v, float u2, float v2)
    {
        p.set(x, y, z, w);
        color = c;
        uv[0].x = u;
        uv[0].y = v;
        uv[1].x = u2;
        uv[1].y = v2;
    };

    void transform(const Fvector& v, const Fmatrix& matSet)
    {
        // Transform it through the matrix set. Takes in mean projection.
        // Finally, scale the vertices to screen coords.
        // Note 1: device coords range from -1 to +1 in the viewport.
        // Note 2: the p.z-coordinate will be used in the z-buffer.
        p.w = matSet._14 * v.x + matSet._24 * v.y + matSet._34 * v.z + matSet._44;
        p.x = (matSet._11 * v.x + matSet._21 * v.y + matSet._31 * v.z + matSet._41) / p.w;
        p.y = -(matSet._12 * v.x + matSet._22 * v.y + matSet._32 * v.z + matSet._42) / p.w;
        p.z = (matSet._13 * v.x + matSet._23 * v.y + matSet._33 * v.z + matSet._43) / p.w;
    };
};
const u32 F_TL2uv = gvk::FVF_XYZRHW | gvk::FVF_DIFFUSE | gvk::FVF_TEX2;

struct TL4uv
{
    Fvector4 p;
    u32 color;
    Fvector2 uv[4];
    void set(const TL4uv& src) { *this = src; };

    void set(float x, float y, u32 c, Fvector2& t0, Fvector2& t1)
    {
        set(x, y, .0001f, .9999f, c, t0.x, t0.y, t1.x, t1.y);
    };

    void set(float x, float y, float z, float w, u32 c, Fvector2& t0, Fvector2& t1)
    {
        set(x, y, z, w, c, t0.x, t0.y, t1.x, t1.y);
    };

    void set(float x, float y, u32 c, float u, float v, float u2, float v2)
    {
        set(x, y, .0001f, .9999f, c, u, v, u2, v2);
    };

    void set(int x, int y, u32 c, float u, float v, float u2, float v2)
    {
        set(float(x), float(y), .0001f, .9999f, c, u, v, u2, v2);
    };

    void set(float x, float y, float z, float w, u32 c, float u, float v, float u2, float v2)
    {
        p.set(x, y, z, w);
        color = c;
        uv[0].x = u;
        uv[0].y = v;
        uv[1].x = u2;
        uv[1].y = v2;
    };
};
const u32 F_TL4uv = gvk::FVF_XYZRHW | gvk::FVF_DIFFUSE | gvk::FVF_TEX4;
#pragma pack(pop)
} // namespace FVF
} // namespace xray::render::RENDER_NAMESPACE
