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

#ifdef DEBUG
#include "object/debug_renderer.h"
#endif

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
#ifdef DEBUG

#include "place/CustomZone.h"
#include "xrUICore/ui_base.h"

extern Flags32 dbg_net_Draw_Flags;

void CSpaceRestrictor::OnRender()
{
    if (!bDebug)
        return;
    if (!(dbg_net_Draw_Flags.is_any(dbg_draw_customzone)))
        return;
    GEnv.DRender->OnFrameEnd();
    u32 Color = 0;
    CCustomZone* custom_zone = smart_cast<CCustomZone*>(this);
    if (custom_zone && custom_zone->IsEnabled())
        Color = color_xrgb(0, 255, 255);
    else
        Color = color_xrgb(255, 0, 0);

    Level().debug_renderer().draw_volume(XFORM(), static_cast<const CCF_Shape*>(GetCForm())->volume(), Color);

    if (Level().CurrentViewEntity()->Position().distance_to(XFORM().c) < 100.0f)
    {
        // DRAW name

        Fmatrix res;
        res.mul(Device.mFullTransform, XFORM());

        Fvector4 v_res;

        float delta_height = 0.f;

        // get up on 2 meters
        Fvector shift;
        static float gx = 0.0f;
        static float gy = 2.0f;
        static float gz = 0.0f;
        shift.set(gx, gy, gz);
        res.transform(v_res, shift);

        // check if the object in sight
        if (v_res.z < 0 || v_res.w < 0)
            return;
        if (v_res.x < -1.f || v_res.x > 1.f || v_res.y < -1.f || v_res.y > 1.f)
            return;

        // get real (x,y)
        float x = (1.f + v_res.x) / 2.f * (Device.dwWidth);
        float y = (1.f - v_res.y) / 2.f * (Device.dwHeight) - delta_height;

        UI().Font().pFontMedium->SetColor(0xffff0000);
        UI().Font().pFontMedium->OutSet(x, y -= delta_height);
        UI().Font().pFontMedium->OutNext(Name());
        if (const CCustomZone* zone = cast_custom_zone())
            UI().Font().pFontMedium->OutNext(name_of(zone->Life().phase()));
    }
}
#endif
