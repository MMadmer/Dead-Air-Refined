#include "StdAfx.h"

#include "item/ActorEffector.h"
#include "player/PostprocessAnimator.h"
#include "xrEngine/EffectorPP.h"
#include "xrEngine/ObjectAnimator.h"
#include "Common/object_broker.h"
#include "player/Actor.h"
#include "item/CameraEffector.h"
#include "xrCore/Animation/PostProcess.hpp"

void AddEffector(CameraRig& cameras, int type, const shared_str& sect_name)
{
    if (pSettings->line_exist(sect_name, "pp_eff_name"))
    {
        CPostprocessAnimator* pp_anm = xr_new<CPostprocessAnimator>();

        bool bCyclic = pSettings->r_bool(sect_name, "pp_eff_cyclic");

        pp_anm->bOverlap = pSettings->read_if_exists<bool>(sect_name, "pp_eff_overlap", false);

        pp_anm->SetType((EEffectorPPType)type);
        pp_anm->SetCyclic(bCyclic);

        LPCSTR fn = pSettings->r_string(sect_name, "pp_eff_name");
        pp_anm->Load(fn);
        cameras.AddPPEffector(pp_anm);
    }
    if (pSettings->line_exist(sect_name, "cam_eff_name"))
    {
        bool bCyclic = !!pSettings->r_bool(sect_name, "cam_eff_cyclic");
        CAnimatorCamEffector* cam_anm = xr_new<CAnimatorCamEffector>();
        cam_anm->SetType((ECamEffectorType)type);
        cam_anm->SetCyclic(bCyclic);

        if (pSettings->line_exist(sect_name, "cam_eff_hud_affect"))
        {
            bool b_hud_affect = !!pSettings->r_bool(sect_name, "cam_eff_hud_affect");
            cam_anm->SetHudAffect(b_hud_affect);
        }

        LPCSTR fn = pSettings->r_string(sect_name, "cam_eff_name");
        cam_anm->Start(fn);
        cameras.AddCamEffector(cam_anm);
    }
}

void AddEffector(CameraRig& cameras, int type, const shared_str& sect_name, CEffectorController* ec)
{
    if (pSettings->line_exist(sect_name, "pp_eff_name"))
    {
        bool bCyclic = !!pSettings->r_bool(sect_name, "pp_eff_cyclic");
        CPostprocessAnimatorControlled* pp_anm = xr_new<CPostprocessAnimatorControlled>(ec);
        pp_anm->SetType((EEffectorPPType)type);
        pp_anm->SetCyclic(bCyclic);
        pp_anm->bOverlap = pSettings->read_if_exists<bool>(sect_name, "pp_eff_overlap", false);
        LPCSTR fn = pSettings->r_string(sect_name, "pp_eff_name");
        pp_anm->Load(fn);
        cameras.AddPPEffector(pp_anm);
    }
    if (pSettings->line_exist(sect_name, "cam_eff_name"))
    {
        bool bCyclic = !!pSettings->r_bool(sect_name, "cam_eff_cyclic");
        CCameraEffectorControlled* cam_anm = xr_new<CCameraEffectorControlled>(ec);
        cam_anm->SetType((ECamEffectorType)type);
        cam_anm->SetCyclic(bCyclic);

        if (pSettings->line_exist(sect_name, "cam_eff_hud_affect"))
        {
            bool b_hud_affect = !!pSettings->r_bool(sect_name, "cam_eff_hud_affect");
            cam_anm->SetHudAffect(b_hud_affect);
        }

        LPCSTR fn = pSettings->r_string(sect_name, "cam_eff_name");
        cam_anm->Start(fn);
        cameras.AddCamEffector(cam_anm);
    }
}

void AddEffector(CameraRig& cameras, int type, const shared_str& sect_name, GET_KOEFF_FUNC k_func)
{
    if (pSettings->line_exist(sect_name, "pp_eff_name"))
    {
        bool bCyclic = !!pSettings->r_bool(sect_name, "pp_eff_cyclic");
        CPostprocessAnimatorLerp* pp_anm = xr_new<CPostprocessAnimatorLerp>();
        pp_anm->SetType((EEffectorPPType)type);
        pp_anm->SetCyclic(bCyclic);
        pp_anm->bOverlap = pSettings->read_if_exists<bool>(sect_name, "pp_eff_overlap", false);
        LPCSTR fn = pSettings->r_string(sect_name, "pp_eff_name");
        pp_anm->SetFactorFunc(k_func);
        pp_anm->Load(fn);
        cameras.AddPPEffector(pp_anm);
    }
    if (pSettings->line_exist(sect_name, "cam_eff_name"))
    {
        bool bCyclic = !!pSettings->r_bool(sect_name, "cam_eff_cyclic");
        CAnimatorCamLerpEffector* cam_anm = xr_new<CAnimatorCamLerpEffector>();
        cam_anm->SetFactorFunc(k_func);
        cam_anm->SetType((ECamEffectorType)type);
        cam_anm->SetCyclic(bCyclic);

        if (pSettings->line_exist(sect_name, "cam_eff_hud_affect"))
        {
            bool b_hud_affect = !!pSettings->r_bool(sect_name, "cam_eff_hud_affect");
            cam_anm->SetHudAffect(b_hud_affect);
        }

        LPCSTR fn = pSettings->r_string(sect_name, "cam_eff_name");
        cam_anm->Start(fn);
        cameras.AddCamEffector(cam_anm);
    }
};

void AddEffector(CameraRig& cameras, int type, const shared_str& sect_name, float factor)
{
    clamp(factor, 0.001f, 1.5f);
    if (pSettings->line_exist(sect_name, "pp_eff_name"))
    {
        bool bCyclic = !!pSettings->r_bool(sect_name, "pp_eff_cyclic");
        CPostprocessAnimatorLerpConst* pp_anm = xr_new<CPostprocessAnimatorLerpConst>();
        pp_anm->SetType((EEffectorPPType)type);
        pp_anm->SetCyclic(bCyclic);
        pp_anm->SetPower(factor);
        pp_anm->bOverlap = pSettings->read_if_exists<bool>(sect_name, "pp_eff_overlap", false);
        LPCSTR fn = pSettings->r_string(sect_name, "pp_eff_name");
        pp_anm->Load(fn);
        cameras.AddPPEffector(pp_anm);
    }
    if (pSettings->line_exist(sect_name, "cam_eff_name"))
    {
        bool bCyclic = !!pSettings->r_bool(sect_name, "cam_eff_cyclic");
        CAnimatorCamLerpEffectorConst* cam_anm = xr_new<CAnimatorCamLerpEffectorConst>();
        cam_anm->SetFactor(factor);
        cam_anm->SetType((ECamEffectorType)type);
        cam_anm->SetCyclic(bCyclic);

        if (pSettings->line_exist(sect_name, "cam_eff_hud_affect"))
        {
            bool b_hud_affect = !!pSettings->r_bool(sect_name, "cam_eff_hud_affect");
            cam_anm->SetHudAffect(b_hud_affect);
        }

        LPCSTR fn = pSettings->r_string(sect_name, "cam_eff_name");
        cam_anm->Start(fn);
        cameras.AddCamEffector(cam_anm);
    }
};

void RemoveEffector(CameraRig& cameras, int type)
{
    cameras.RemoveCamEffector((ECamEffectorType)type);
    cameras.RemovePPEffector((EEffectorPPType)type);
}

CEffectorController::~CEffectorController() { R_ASSERT(!m_ce && !m_pe); }
CAnimatorCamEffector::CAnimatorCamEffector()
{
    m_bCyclic = true;
    m_objectAnimator = xr_new<CObjectAnimator>();
    m_bAbsolutePositioning = false;
    m_fov = -1.0f;
}

CAnimatorCamEffector::~CAnimatorCamEffector() { delete_data(m_objectAnimator); }
void CAnimatorCamEffector::Start(LPCSTR fn)
{
    m_objectAnimator->Load(fn);
    m_objectAnimator->Play(Cyclic());
    fLifeTime = m_objectAnimator->GetLength();
}

bool CAnimatorCamEffector::Valid()
{
    if (Cyclic())
        return TRUE;
    return inherited::Valid();
}

bool CAnimatorCamEffector::ProcessCam(CameraPose& view)
{
    if (!inherited::ProcessCam(view))
        return FALSE;

    const Fmatrix& m = m_objectAnimator->XFORM();
    m_objectAnimator->Update(Device.fTimeDelta);

    if (m_bAbsolutePositioning)
        view.place(m);
    else
        view.step(m);
    if (m_fov > 0.0f)
        view.fov = m_fov;

    return TRUE;
}

bool CAnimatorCamLerpEffector::ProcessCam(CameraPose& view)
{
    if (!CEffectorCam::ProcessCam(view))
        return FALSE;

    const Fmatrix& m = m_objectAnimator->XFORM();
    m_objectAnimator->Update(Device.fTimeDelta);

    view.step(m, clampr(m_func(), 0.0f, 1.0f));
    if (m_fov > 0.0f)
        view.fov = m_fov;

    return TRUE;
}

CAnimatorCamLerpEffectorConst::CAnimatorCamLerpEffectorConst() : m_factor(0.0f)
{
    SetFactorFunc(MakeDelegate<&CAnimatorCamLerpEffectorConst::GetFactor>(this));
}

CCameraEffectorControlled::CCameraEffectorControlled(CEffectorController* c) : m_controller(c)
{
    m_controller->SetCam(this);
    SetFactorFunc(MakeDelegate<&CEffectorController::GetFactor>(m_controller));
}

CCameraEffectorControlled::~CCameraEffectorControlled() { m_controller->SetCam(nullptr); }
bool CCameraEffectorControlled::Valid() { return m_controller->Valid(); }
#define SND_MIN_VOLUME_FACTOR (0.1f)

SndShockEffector::SndShockEffector() : m_end_time(0), m_life_time(0)
{
    m_snd_length = 0.0f;
    m_cur_length = 0.0f;
    m_stored_volume = -1.0f;
    m_actor = nullptr;
}

SndShockEffector::~SndShockEffector()
{
    set_share(0.f);
    if (m_actor && (m_ce || m_pe))
        RemoveEffector(m_actor->Cameras(), effHit);

    R_ASSERT(!m_ce && !m_pe);
}

BOOL SndShockEffector::Valid() { return (m_cur_length <= m_snd_length); }
BOOL SndShockEffector::InWork() { return inherited::Valid(); }
float SndShockEffector::GetFactor()
{
    float f = (m_end_time - Device.fTimeGlobal) / m_life_time;

    float ff = f * m_life_time / 8.0f;
    return clampr(ff, 0.0f, 1.0f);
}

void SndShockEffector::Start(CActor* A, float snd_length, float power)
{
    clamp(power, 0.1f, 1.5f);
    m_actor = A;
    m_snd_length = snd_length;

    if (m_stored_volume < 0.0f)
        m_stored_volume = psSoundVFactor;

    m_cur_length = 0;
    set_share(1.f);

    static float xxx = 6.0f / 1.50f; // 6sec on max power(1.5)

    m_life_time = power * xxx;
    m_end_time = Device.fTimeGlobal + m_life_time;

    AddEffector(A->Cameras(), effHit, "snd_shock_effector", this);
}

void SndShockEffector::Update()
{
    m_cur_length += Device.dwTimeDelta;
    float x = float(m_cur_length) / m_snd_length;
    float y = 2.f * x - 1;
    if (y > 0.f)
        set_share(1.f - y);
}

void SndShockEffector::set_share(float share)
{
    if (GEnv.Sound->has_state(SoundStates::STUNNED))
        GEnv.Sound->set_state(SoundStates::STUNNED, "shock", share);
    // A mix that says nothing of it is as quiet all through.
    else if (m_stored_volume >= 0.f)
        psSoundVFactor = m_stored_volume * (1.f - share * (1.f - SND_MIN_VOLUME_FACTOR));
}

//////////////////////////////////////////////////////////////////////////

CControllerPsyHitCamEffector::CControllerPsyHitCamEffector(ECamEffectorType type, const Fvector& src_pos,
    const Fvector& target_pos, float time, float base_fov, float dest_fov)
    : inherited(eCEControllerPsyHit, flt_max)
{
    m_base_fov = base_fov;
    m_dest_fov = dest_fov;
    m_time_total = time;
    m_time_current = 0;
    m_dangle_target.set(angle_normalize(Random.randFs(DELTA_ANGLE_X)), angle_normalize(Random.randFs(DELTA_ANGLE_Y)),
        angle_normalize(Random.randFs(DELTA_ANGLE_Z)));

    m_dangle_current.set(0.f, 0.f, 0.f);
    m_position_source = src_pos;
    m_direction.sub(target_pos, src_pos);
    m_distance = m_direction.magnitude();
    m_direction.normalize();
}

bool CControllerPsyHitCamEffector::ProcessCam(CameraPose& view)
{
    if (angle_lerp(m_dangle_current.x, m_dangle_target.x, ANGLE_SPEED, Device.fTimeDelta))
    {
        m_dangle_target.x = angle_normalize(Random.randFs(DELTA_ANGLE_X));
    }

    if (angle_lerp(m_dangle_current.y, m_dangle_target.y, ANGLE_SPEED, Device.fTimeDelta))
    {
        m_dangle_target.y = angle_normalize(Random.randFs(DELTA_ANGLE_Y));
    }

    if (angle_lerp(m_dangle_current.z, m_dangle_target.z, ANGLE_SPEED, Device.fTimeDelta))
    {
        m_dangle_target.z = angle_normalize(Random.randFs(DELTA_ANGLE_Z));
    }

    //////////////////////////////////////////////////////////////////////////

    if (m_time_current > m_time_total)
        m_time_current = m_time_total;

    float perc_past = m_time_current / m_time_total;
    float cur_dist = m_distance * perc_past;

    view.look(m_direction, view.up());
    view.position.mad(m_position_source, m_direction, cur_dist);
    view.fov = m_base_fov + (m_dest_fov - m_base_fov) * perc_past;

    m_time_current += Device.fTimeDelta;

    //////////////////////////////////////////////////////////////////////////

    // Установить углы смещения
    if (m_time_current <= m_time_total)
        view.turn(m_dangle_current.x, m_dangle_current.y, m_dangle_current.z);

    return TRUE;
}
