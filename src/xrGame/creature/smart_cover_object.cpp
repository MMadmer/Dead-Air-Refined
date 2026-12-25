////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_object.cpp
//	Created 	: 28.08.2007
//  Modified 	: 28.08.2007
//	Author		: Dmitriy Iassenev
//	Description : smart cover object class
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"

#include "creature/smart_cover_object.h"
#include "alife/xrServer_Objects_Alife_Smartcovers.h"
#include "base/ai_space.h"
#include "creature/cover_manager.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "creature/smart_cover.h"
#include "xrEngine/xr_collide_form.h"
#include "base/ShapeData.h"
#include "alife/xrServer_Object_Base.h"
#include "xrCDB/ICollisionForm.h"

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

} // namespace smart_cover
