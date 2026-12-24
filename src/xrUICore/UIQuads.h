// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Include/xrAPI/xrAPI.h"
#include "xrUICore/ui_defs.h"
#include "xrCommon/xr_vector.h"

// The corners of one thing a window draws, put together in the order IUIRender::DrawQuads takes them. All of them
// share one buffer that keeps its room, so two of them never live at once.
class UIQuads
{
public:
    UIQuads()
    {
        VERIFY(!s_busy);
        s_busy = true;
        s_corners.clear();
    }
    ~UIQuads() { s_busy = false; }
    UIQuads(const UIQuads&) = delete;
    UIQuads& operator=(const UIQuads&) = delete;

    void Quad(const UIVertex& lb, const UIVertex& lt, const UIVertex& rb, const UIVertex& rt)
    {
        s_corners.insert(s_corners.end(), {lb, lt, rb, rt});
    }

    void Triangle(const UIVertex& a, const UIVertex& b, const UIVertex& c) { Quad(a, b, c, c); }

    // The triangles (centre, ring[i], ring[i + 1]).
    void Fan(const UIVertex& centre, std::span<const UIVertex> ring)
    {
        size_t i = 0;
        for (; i + 2 < ring.size(); i += 2)
            Quad(ring[i], ring[i + 1], centre, ring[i + 2]);
        if (i + 1 < ring.size())
            Triangle(centre, ring[i], ring[i + 1]);
    }

    void Rect(const Fvector2& lt, const Fvector2& rb, const Fvector2& uv_lt, const Fvector2& uv_rb, u32 color)
    {
        Quad({lt.x, rb.y, 0.f, color, uv_lt.x, uv_rb.y}, {lt.x, lt.y, 0.f, color, uv_lt.x, uv_lt.y},
            {rb.x, rb.y, 0.f, color, uv_rb.x, uv_rb.y}, {rb.x, lt.y, 0.f, color, uv_rb.x, uv_lt.y});
    }

    // Convex: what C2DFrustum leaves of a rectangle.
    void Poly(const sPoly2D& poly, u32 color)
    {
        if (poly.size() < 3)
            return;
        UIVertex ring[UI_FRUSTUM_SAFE];
        for (u32 i = 0; i < poly.size(); ++i)
            ring[i] = {poly[i].pt.x, poly[i].pt.y, 0.f, color, poly[i].uv.x, poly[i].uv.y};
        Fan(ring[0], {ring + 1, poly.size() - 1});
    }

    // Draws what was put together so far and begins anew.
    void Draw(const ui_shader& shader, IUIRender::ePointType type)
    {
        GEnv.UIRender->DrawQuads(*shader, s_corners, type);
        s_corners.clear();
    }

private:
    static inline xr_vector<UIVertex> s_corners;
    static inline bool s_busy{};
};
