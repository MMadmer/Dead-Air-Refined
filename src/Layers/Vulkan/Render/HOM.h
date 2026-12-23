// HOM.h: interface for the CHOM class.
//
//////////////////////////////////////////////////////////////////////
#pragma once

#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Render.h"

namespace xray::render
{
class occTri;

class CHOM
#ifdef DEBUG
    : public pureRender
#endif
{
private:
    struct HOMStatistics
    {
        CStatTimer Total;
        Lock TotalTimerLock;
        u32 FrustumTriangleCount;
        u32 VisibleTriangleCount;

        HOMStatistics() { FrameStart(); }
        void FrameStart()
        {
            Total.FrameStart();
            FrustumTriangleCount = 0;
            VisibleTriangleCount = 0;
        }

        void FrameEnd() { Total.FrameEnd(); }
    };

    xrXRC xrc;
    CDB::MODEL* m_pModel;
    occTri* m_pTris;
    BOOL bEnabled;
    Fmatrix m_xform;
    Fmatrix m_xform_01;
    xr_vector<std::pair<float, u32>> m_sortedTriangles;

    mutable HOMStatistics stats;

    void Render(CFrustum& base);
    void Render_DB(CFrustum& base);

public:
    void Load();
    void Unload();

    void Disable();
    void Enable();

    Task& DispatchMTRender();

    BOOL visible(vis_data& vis) const;
    BOOL visible(const Fbox& box, u32& next_test) const;
    BOOL visible(const Fbox3& B) const;
    BOOL visible(const sPoly& P) const;
    BOOL visible(const Fbox2& B, float depth) const; // viewport-space (0..1)
    // An opening may be narrower than a cell of the raster: it is asked for with half a cell around it.
    BOOL visible_opening(const Fbox2& B, float depth) const;

    CHOM();
    ~CHOM();

    void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert);
#ifdef DEBUG
    virtual void OnRender();
#endif
};
} // namespace xray::render
