////////////////////////////////////////////////////////////////////////////
//	Module 		: space_restrictor.cpp
//	Created 	: 17.08.2004
//  Modified 	: 17.08.2004
//	Author		: Dmitriy Iassenev
//	Description : Space restrictor
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "object/space_restrictor.h"
#include "alife/xrServer_Objects_ALife.h"
#include "object/Level.h"
#include "level/space_restriction_manager.h"
#include "base/ai_space.h"
#include "place/CustomZone.h"
#include "xrEngine/xr_collide_form.h"
#include "xrScriptEngine/Functor.hpp"
#include "xrEngine/GameFont.h"
#include "base/ShapeData.h"
#include "alife/xrServer_Object_Base.h"
#include "xrCDB/ICollisionForm.h"

//Alundaio
BOOL g_ai_die_in_anomaly = 0;
//-Alundaio

CSpaceRestrictor::~CSpaceRestrictor() {}
void CSpaceRestrictor::Center(Fvector& C) const { XFORM().transform_tiny(C, GetCForm()->getSphere().P); }
float CSpaceRestrictor::Radius() const { return (GetCForm()->getRadius()); }
bool CSpaceRestrictor::net_Spawn(CSE_Abstract* data)
{
    CSE_Abstract* abstract = (CSE_Abstract*)data;
    CSE_ALifeSpaceRestrictor* se_shape = smart_cast<CSE_ALifeSpaceRestrictor*>(abstract);
    R_ASSERT(se_shape);

    m_space_restrictor_type = se_shape->m_space_restrictor_type;
    if (m_space_restrictor_type > RestrictionSpace::eRestrictorTypeNone)
        m_space_restrictor_type = RestrictionSpace::eRestrictorTypeNone;

    SetCForm(xr_new<CCF_Shape>(this, se_shape->volume()));

    BOOL result = inherited::net_Spawn(data);

    if (!result)
        return (FALSE);

    //Alundaio: zone visible for ai if g_ai_die_in_anomaly = 1 unless it's Radioactive Zone or Campfire
    const CCustomZone* zone = cast_custom_zone();
    if (g_ai_die_in_anomaly == 0 || !zone || !zone->FeltByCreatures())
        spatial.type &= ~STYPE_VISIBLEFORAI;

    setEnabled(FALSE);
    setVisible(FALSE);

    if (!ai().get_level_graph() || (RestrictionSpace::ERestrictorTypes(m_space_restrictor_type) ==
                                       RestrictionSpace::eRestrictorTypeNone))
        return (TRUE);

    Level().space_restriction_manager().register_restrictor(
        this, RestrictionSpace::ERestrictorTypes(m_space_restrictor_type));

    return (TRUE);
}

void CSpaceRestrictor::net_Destroy()
{
    // Those who mind it read its form until they have let go of it.
    if (ai().get_level_graph() && m_space_restrictor_type != RestrictionSpace::eRestrictorTypeNone)
        Level().space_restriction_manager().unregister_restrictor(this);

    inherited::net_Destroy();
}

bool CSpaceRestrictor::inside(const Fsphere& sphere) const
{
    return static_cast<const CCF_Shape*>(GetCForm())->touches(sphere);
}

bool CSpaceRestrictor::UsedAI_Locations() { return (FALSE); }
