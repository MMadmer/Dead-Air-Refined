// Portal.h: interface for the CPortal class.
//
//////////////////////////////////////////////////////////////////////

#pragma once
#include "xrCore/_fbox2.h"

namespace xray::render
{
class CPortal;
class CSector;

struct _scissor : public Fbox2
{
    float depth;
};

// Connector
class CPortal : public IRender_Portal
#ifdef DEBUG
                ,
                public pureRender
#endif
{
public:
    using Poly = svector<Fvector, 6>;
    struct level_portal_data_t
    {
        u16 sector_front;
        u16 sector_back;
        Poly vertices;
    };

private:
    Poly poly;
    CSector *pFace, *pBack;

public:
    Fplane P;
    Fsphere S;
    // Parallel graph builds (sun cascades, shadowed lights) traverse portals concurrently;
    // shared marks would let one context abort another's walk, so each context owns a slot.
    static constexpr u32 MaxVisits = 8;
    struct Walk
    {
        u32 marker{0xffffffff};
        u32 visits{};
        bool on_path{};
    };
    Walk walk[R__NUM_CONTEXTS];
    u32 fade_marker[R__NUM_CONTEXTS];

    void setup(const level_portal_data_t& data, const xr_vector<CSector*>& portals);

    Poly& getPoly() { return poly; }
    CSector* Back() { return pBack; }
    CSector* Front() { return pFace; }
    CSector* getSector(CSector* pFrom) { return pFrom == pFace ? pBack : pFace; }
    CSector* getSectorFacing(const Fvector& V)
    {
        if (P.classify(V) > 0)
            return pFace;
        else
            return pBack;
    }
    CSector* getSectorBack(const Fvector& V)
    {
        if (P.classify(V) > 0)
            return pBack;
        else
            return pFace;
    }
    float distance(const Fvector& V) { return _abs(P.classify(V)); }
    CPortal();
    virtual ~CPortal();

#ifdef DEBUG
    virtual void OnRender();
#endif
};

class dxRender_Visual;

// Main 'Sector' class
class CSector : public IRender_Sector
{
public:
    struct level_sector_data_t
    {
        xr_vector<u32> portals_id;
        u32 root_id;
    };

protected:
    dxRender_Visual* m_root; // whole geometry of that sector

public:
    xr_vector<CPortal*> m_portals;
    // Traversal results are written during parallel graph builds; per-context slots keep
    // one light's sector/frustum list from being clobbered by another running in a task.
    xr_vector<CFrustum> r_frustums[R__NUM_CONTEXTS];
    xr_vector<_scissor> r_scissors[R__NUM_CONTEXTS];
    _scissor r_scissor_merged[R__NUM_CONTEXTS];
    u32 r_marker[R__NUM_CONTEXTS];

public:
    // Main interface
    dxRender_Visual* root() { return m_root; }
    void setup(const level_sector_data_t& data, const xr_vector<CPortal*>& portals);

    CSector()
    {
        m_root = nullptr;
        std::fill(std::begin(r_marker), std::end(r_marker), 0xffffffff);
    }
    virtual ~CSector() = default;
};

class CPortalTraverser
{
public:
    enum
    {
        VQ_HOM = (1 << 0),
        VQ_SSA = (1 << 1),
        VQ_SCISSOR = (1 << 2),
        VQ_FADE = (1 << 3), // requires SSA to work
    };

public:
    u32 i_marker; // input
    u32 i_context{R__NUM_PARALLEL_CONTEXTS}; // input: context slot this traversal writes to
    u32 i_options; // input:	culling options
    Fvector i_vBase; // input:	"view" point
    Fmatrix i_mXFORM; // input:	4x4 xform
    Fmatrix i_mXFORM_01; //
    CSector* i_start; // input:	starting point
    float i_near; // portals closer to the view point are crossed without narrowing the view
    xr_vector<CSector*> r_sectors; // result
    xr_vector<std::pair<CPortal*, float>> f_portals; //

public:
    CPortalTraverser();
    void traverse(IRender_Sector* start, CFrustum& F, Fvector& vBase, Fmatrix& mXFORM, u32 options, u32 context_id);
    void traverse_sector(CSector *sector, CFrustum& F, _scissor& R);
    bool is_near(const CPortal& portal) const;
    void fade_portal(CPortal* _p, float ssa);
    void fade_render();
#ifdef DEBUG
    void dbg_draw();
#endif
};
} // namespace xray::render
