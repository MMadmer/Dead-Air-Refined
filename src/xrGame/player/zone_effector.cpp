#include "StdAfx.h"
#include "player/zone_effector.h"
#include "object/Level.h"
#include "xrEngine/xr_object.h"
#include "xrEngine/camera/CameraRig.h"
#include "player/Actor.h"
#include "item/ActorHelmet.h"
#include "player/PostprocessAnimator.h"
#include "item/CustomOutfit.h"
#include "object/Entity.h"
#include "item/Inventory.h"
#include "item/InventoryOwner.h"
#include "xrCore/Animation/PostProcess.hpp"
#include "xrEngine/EffectorPP.h"
#include "xrEngine/IGame_Level.h"
#include "base/inventory_space.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\player_condition.ltx
struct PlayerZoneEffectData
{
    float at_first, least;

    void Read(const Tuning::Section& in)
    {
        in(at_first, "at_first");
        in(least, "least", 0.f, 1.f);
    }
};
const Tuning::Table<PlayerZoneEffectData> g_player_zone_effect{"engine_player_zone_effect"};
} // namespace

static EEffectorPPType next_effector_type()
{
    constexpr u32 first = 0x7a000000, count = 0x01000000;
    static u32 given = 0;
    return EEffectorPPType(first + given++ % count);
}

CZoneEffector::CZoneEffector() : m_effector_type(next_effector_type())
{
    m_pp_effector = nullptr;
    m_pActor = nullptr;
    m_factor = g_player_zone_effect->at_first;
}

CZoneEffector::~CZoneEffector() { Stop(); }
void CZoneEffector::Load(LPCSTR section)
{
    if (pSettings->line_exist(section, "pp_eff_name"))
        m_pp_fname = pSettings->r_string(section, "pp_eff_name");
    else if (pSettings->line_exist(section, "ppe_file"))
        m_pp_fname = pSettings->r_string(section, "ppe_file");
    else
        VERIFY2(pSettings->line_exist(section, "pp_eff_name"), section);

    r_min_perc = pSettings->r_float(section, "radius_min");
    r_max_perc = pSettings->r_float(section, "radius_max");
    VERIFY(r_min_perc <= r_max_perc);
}

void CZoneEffector::Activate()
{
    m_pActor = smart_cast<CActor*>(Level().CurrentEntity());
    if (!m_pActor)
        return;
    m_pp_effector = xr_new<CPostprocessAnimatorLerp>();
    m_pp_effector->SetType(m_effector_type);
    m_pp_effector->SetCyclic(true);
    m_pp_effector->SetFactorFunc(MakeDelegate<&CZoneEffector::GetFactor>(this));
    m_pp_effector->Load(m_pp_fname.c_str());
    m_pActor->Cameras().AddPPEffector(m_pp_effector);
    m_actor_gone.set(m_pActor, MakeDelegate<&CZoneEffector::ActorGone>(this));
}

void CZoneEffector::Stop()
{
    if (!m_pp_effector)
        return;

    m_pActor->Cameras().RemovePPEffector(m_effector_type);
    m_pp_effector = nullptr;
    m_pActor = nullptr;
    m_actor_gone.clear();
};

void CZoneEffector::Update(float dist, float r, ALife::EHitType hit_type)
{
    float min_r = r * r_min_perc;
    float max_r = r * r_max_perc;

    bool camera_on_actor = (Level().CurrentEntity() && smart_cast<CActor*>(Level().CurrentEntity()));

    if (m_pp_effector)
    {
        if ((dist > max_r) || !camera_on_actor || (m_pActor && !m_pActor->g_Alive()))
            Stop();
    }
    else
    {
        if ((dist < max_r) && camera_on_actor)
            Activate();
    }

    float protection = 0.f;
    if (m_pActor)
    {
        const CCustomOutfit* outfit = m_pActor->GetOutfit();
        if (outfit)
            protection += outfit->GetDefHitTypeProtection(hit_type);

        const CHelmet* helmet = smart_cast<const CHelmet*>(m_pActor->inventory().ItemFromSlot(HELMET_SLOT));
        if (helmet)
            protection += helmet->GetDefHitTypeProtection(hit_type);
    }
    if (m_pp_effector)
    {
        m_factor = ((max_r - dist) / (max_r - min_r)) - protection;
        clamp(m_factor, g_player_zone_effect->least, 1.0f);
    }
}

float CZoneEffector::GetFactor() { return m_factor; }
