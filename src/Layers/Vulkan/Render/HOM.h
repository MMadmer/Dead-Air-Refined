// HOM.h: interface for the CHOM class.
//
//////////////////////////////////////////////////////////////////////
#pragma once

#include "OcclusionBuffer.h"

#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Render.h"

namespace xray::render
{
class CHOM
#ifdef DEBUG
    : public pureRender
#endif
{
private:
    OcclusionMesh m_occluders;
    OcclusionBuffer m_buffer;
    Fmatrix m_xform_01{};
    CStatTimer m_time;
    bool m_enabled{};

#ifdef DEBUG
    struct Plate
    {
        Fmatrix place;
        Fvector half;
        float depth;
    };
    xr_vector<Plate> m_plates;

    void draw_tiles();
#endif

    void Render();
    BOOL visible_box(const Fbox& B) const;

public:
    void Load();
    void Unload();

    // Draws the occluders as the camera sees them. The questions wait for it, and any thread may ask them.
    TaskHandle DispatchMTRender();

    BOOL visible(const Fbox& box, u32& next_test) const;
    BOOL visible(const Fbox3& B) const;
    BOOL visible(const sPoly& P) const;
    // An opening in viewport space (0..1). The occluders are rougher than the walls they stand for: it is asked for with a
    // little of the screen round it.
    BOOL visible_opening(const Fbox2& B, float depth) const;

    CHOM();
    ~CHOM();

    void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert);
#ifdef DEBUG
    virtual void OnRender();
#endif
};
} // namespace xray::render
