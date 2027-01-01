#include "StdAfx.h"
#include "player/EffectorBobbing.h"

#include "base/actor_defs.h"
#include "item/CameraEffector.h"
#include "player/PlayerMovement.h"
#include "xrCore/Tuning.h"

#define BOBBING_SECT "bobbing_effector"

namespace
{
// configs\engine\player_view.ltx
struct PlayerBobbingData
{
    float crouched, comes_in, smooth_time;

    void Read(const Tuning::Section& in)
    {
        in(crouched, "crouched");
        in(comes_in, "comes_in");
        in(smooth_time, "smooth_time");
    }
};
const Tuning::Table<PlayerBobbingData> g_player_bobbing{"engine_player_bobbing"};
} // namespace

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CEffectorBobbing::CEffectorBobbing()
    : CEffectorCam(eCEBobbing, 10000.f), dwMState(0), m_bZoomMode(false)
{
    fTime = 0;
    fReminderFactor = 0;
    is_limping = false;

    m_fAmplitudeRun = pSettings->r_float(BOBBING_SECT, "run_amplitude");
    m_fAmplitudeWalk = pSettings->r_float(BOBBING_SECT, "walk_amplitude");
    m_fAmplitudeLimp = pSettings->r_float(BOBBING_SECT, "limp_amplitude");

    m_fSpeedRun = pSettings->r_float(BOBBING_SECT, "run_speed");
    m_fSpeedWalk = pSettings->r_float(BOBBING_SECT, "walk_speed");
    m_fSpeedLimp = pSettings->r_float(BOBBING_SECT, "limp_speed");
    m_amplitude_smooth_time = pSettings->read_if_exists<float>(BOBBING_SECT, "amplitude_smooth_time", g_player_bobbing->smooth_time);
}

CEffectorBobbing::~CEffectorBobbing() {}
void CEffectorBobbing::SetState(u32 mstate, bool limping, bool ZoomMode)
{
    dwMState = mstate;
    is_limping = limping;
    m_bZoomMode = ZoomMode;
}

bool CEffectorBobbing::ProcessCam(CameraPose& view)
{
    fTime += Device.fTimeDelta;
    const float way = g_player_bobbing->comes_in * Device.fTimeDelta;
    fReminderFactor = clampr(fReminderFactor + ((dwMState & ACTOR_DEFS::mcAnyMove) ? way : -way), 0.f, 1.f);
    if (!fsimilar(fReminderFactor, 0))
    {
        // apply footstep bobbing effect
        float k = ((dwMState & ACTOR_DEFS::mcCrouch) ? g_player_bobbing->crouched : 1.f);

        float A, pace;

        if (isActorAccelerated(dwMState, m_bZoomMode))
        {
            A = m_fAmplitudeRun * k;
            pace = m_fSpeedRun * k;
        }
        else if (is_limping)
        {
            A = m_fAmplitudeLimp * k;
            pace = m_fSpeedLimp * k;
        }
        else
        {
            A = m_fAmplitudeWalk * k;
            pace = m_fSpeedWalk * k;
        }
        m_phase = std::fmod(m_phase + pace * Device.fTimeDelta, PI_MUL_2);
        const float ST = m_phase;
        if (m_amplitude_smooth_time > EPS_S)
            m_amplitude += (A - m_amplitude) * (1.f - std::exp(-Device.fTimeDelta / m_amplitude_smooth_time));
        else
            m_amplitude = A;
        A = m_amplitude;

        float _sinA = _abs(_sin(ST) * A) * fReminderFactor;
        float _cosA = _cos(ST) * A * fReminderFactor;

        view.lift(_sinA);
        view.turn(_cosA, _sinA, _cosA);
    }
    return TRUE;
}
