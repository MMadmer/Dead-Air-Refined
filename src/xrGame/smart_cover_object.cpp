////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_object.cpp
//	Created 	: 28.08.2007
//  Modified 	: 28.08.2007
//	Author		: Dmitriy Iassenev
//	Description : smart cover object class
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"

#include "smart_cover_object.h"
#include "xrServerEntities/xrServer_Objects_Alife_Smartcovers.h"
#include "Level.h"
#include "debug_renderer.h"
#include "ai_space.h"
#include "cover_manager.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "smart_cover.h"
#include "smart_cover_description.h"
#include "smart_cover_loophole.h"
#include "xrEngine/xr_collide_form.h"

#ifdef DEBUG
void dbg_draw_frustum(float FOV, float _FAR, float A, Fvector& P, Fvector& D, Fvector& U);
#endif

namespace smart_cover
{
bool object::net_Spawn(CSE_Abstract* server_entity)
{
    CSE_SmartCover* smart_cover = smart_cast<CSE_SmartCover*>(server_entity);
    VERIFY(smart_cover);

    if (!smart_cover->m_description.size())
        Msg("! smart cover %s has no description", smart_cover->name_replace());

    SetCForm(xr_new<CCF_Shape>(this, smart_cover->volume()));

    if (!inherited::net_Spawn(server_entity))
        return (FALSE);

    spatial.type &= ~STYPE_VISIBLEFORAI;

    m_enter_min_enemy_distance = smart_cover->m_enter_min_enemy_distance;
    m_exit_min_enemy_distance = smart_cover->m_exit_min_enemy_distance;

    if (ai().get_alife() && smart_cover->m_description.size())
        m_cover = ai().covers_to_change().add_smart_cover(smart_cover->m_description.c_str(), *this,
            smart_cover->m_is_combat_cover ? true : false, smart_cover->m_can_fire ? true : false,
            smart_cover->m_available_loopholes);
    else
        m_cover = nullptr;

    processing_deactivate();

    setEnabled(FALSE);
    setVisible(FALSE);

    return (TRUE);
}

void object::Center(Fvector& result) const { XFORM().transform_tiny(result, GetCForm()->getSphere().P); }

float object::Radius() const { return (GetCForm()->getRadius()); }

void object::UpdateCL() { NODEFAULT; }

void object::shedule_Update(u32 dt) { NODEFAULT; }

#ifdef DEBUG
void object::OnRender()
{
    GEnv.DRender->OnFrameEnd();
    Level().debug_renderer().draw_volume(XFORM(),
        static_cast<const CCF_Shape*>(GetCForm())->volume(), color_xrgb(0, 255, 0));

    if (!m_cover)
        return;

    using const_iterator = smart_cover::description::Loopholes::const_iterator;
    const_iterator I = m_cover->loopholes().begin();
    const_iterator E = m_cover->loopholes().end();
    for (; I != E; ++I)
    {
        smart_cover::loophole* loophole = *I;
        Fvector position = m_cover->fov_position(*loophole);
        Fvector direction = m_cover->fov_direction(*loophole);
        Fvector up = XFORM().j;
        dbg_draw_frustum(loophole->fov() * 180.f / PI, loophole->range(), 1.f, position, direction, up);
    }
}
#endif // DEBUG

} // namespace smart_cover
