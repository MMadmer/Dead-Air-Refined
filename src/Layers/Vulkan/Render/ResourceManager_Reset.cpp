#include "stdafx.h"
#pragma hdrstop

#include "xrCore/buffer_vector.h"

#include "ResourceManager.h"
#include "Layers/Vulkan/Deferred/da_texload.h"

namespace xray::render
{
namespace texture_residency
{
void clear();
}

void CResourceManager::reset_begin()
{
    // destroy state-blocks
    for (SState* sstate : v_states)
        _RELEASE(sstate->state);

    // destroy RTs
    for (auto& rt_pair : m_rtargets)
        rt_pair.second->reset_begin();

    // destroy DStreams
    RImplementation.old_QuadIB = RImplementation.QuadIB;
    RImplementation.QuadIB.Release();

    RImplementation.Index.reset_begin();
    RImplementation.Vertex.reset_begin();
}

bool cmp_rt(const CRT* A, const CRT* B) { return A->_order < B->_order; }

void CResourceManager::reset_end()
{
    // create RDStreams
    RImplementation.Vertex.reset_end();
    RImplementation.Index.reset_end();
    RImplementation.CreateQuadIB();

    // remark geom's which point to dynamic VB/IB
    RemarkGeoms();

    // create RTs in the same order as them was first created
    {
        // RT
        const size_t buffer_size = m_rtargets.size() * sizeof(CRT*);
        buffer_vector<CRT*> sorted_rts(xr_alloca(buffer_size), m_rtargets.size());
        for (auto& rt_pair : m_rtargets)
            sorted_rts.push_back(rt_pair.second);

        std::sort(sorted_rts.begin(), sorted_rts.end(), cmp_rt);

        for (CRT* rt : sorted_rts)
            rt->reset_end();
    }

    // create state-blocks
    for (SState* sstate : v_states)
    {
        sstate->state_code.record(sstate->state);
    }
}

template <class C>
void mdump(C c)
{
    if (0 == c.size())
        return;
    for (auto I = c.begin(); I != c.end(); ++I)
        Msg("*        : %3d: %s", I->second->ref_count.load() , I->second->cName.c_str());
}

CResourceManager::~CResourceManager()
{
    da_texload_game_end();
    texture_residency::clear();
    DestroyNecessaryTextures();
    Dump(false);
}

void CResourceManager::Dump(bool bBrief)
{
    Msg("* RM_Dump: textures  : %d", m_textures.size());
    if (!bBrief)
        mdump(m_textures);
    Msg("* RM_Dump: rtargets  : %d", m_rtargets.size());
    if (!bBrief)
        mdump(m_rtargets);
    Msg("* RM_Dump: vs        : %d", m_vs.size());
    if (!bBrief)
        mdump(m_vs);
    Msg("* RM_Dump: ps        : %d", m_ps.size());
    if (!bBrief)
        mdump(m_ps);
    Msg("* RM_Dump: gs        : %d", m_gs.size());
    if (!bBrief)
        mdump(m_gs);
    Msg("* RM_Dump: cs        : %d", m_cs.size());
    if (!bBrief)
        mdump(m_cs);
    Msg("* RM_Dump: hs        : %d", m_hs.size());
    if (!bBrief)
        mdump(m_hs);
    Msg("* RM_Dump: ds        : %d", m_ds.size());
    if (!bBrief)
        mdump(m_ds);
    Msg("* RM_Dump: dcl       : %d", v_declarations.size());
    Msg("* RM_Dump: states    : %d", v_states.size());
    Msg("* RM_Dump: tex_list  : %d", lst_textures.size());
    Msg("* RM_Dump: v_programs: %d", v_programs.size());
    Msg("* RM_Dump: v_passes  : %d", v_passes.size());
    Msg("* RM_Dump: v_elements: %d", v_elements.size());
    Msg("* RM_Dump: v_shaders : %d", v_shaders.size());
}
} // namespace xray::render
