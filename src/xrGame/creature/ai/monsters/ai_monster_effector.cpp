#include "StdAfx.h"
#include "creature/ai/monsters/ai_monster_effector.h"
#include "item/CameraEffector.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\beast_hit_felt.ltx
struct HitPicture
{
    float comes_by, goes_from, least;

    void Read(const Tuning::Section& in)
    {
        in(comes_by, "comes_by", EPS_L, 1.f);
        in(goes_from, "goes_from", 0.f, 1.f - EPS_L);
        in(least, "least", 0.f, 1.f);
    }
};
const Tuning::Table<HitPicture> g_hit_picture{"engine_beast_hit_picture"};

struct HitShake
{
    std::array<float, 6> slower; // the least and the most of each angle
    void Read(const Tuning::Section& in) { in(slower, "slower", EPS_L, flt_max); }
};
const Tuning::Table<HitShake> g_hit_shake{"engine_beast_hit_shake"};
} // namespace

//////////////////////////////////////////////////////////////////////////
// CMonsterEffector
//////////////////////////////////////////////////////////////////////////
CMonsterEffector::CMonsterEffector(
    const SPPInfo& ppi, float life_time, float attack_time, float release_time, float spec_factor)
    : CEffectorPP(EEffectorPPType(eCEHit), life_time)
{
    state = ppi;
    m_total = life_time;

    m_attack = ((fis_zero(attack_time)) ? g_hit_picture->comes_by : attack_time);
    m_release = ((fis_zero(release_time)) ? g_hit_picture->goes_from : release_time);

    m_spec_factor = spec_factor;

    VERIFY(!fsimilar(m_release, 1.0f));
    VERIFY(!fis_zero(m_attack));
}

bool CMonsterEffector::Process(SPPInfo& pp)
{
    inherited::Process(pp);

    // amount of time passed in percents
    float time_past_perc = (m_total - fLifeTime) / m_total;

    float factor;
    if (time_past_perc < m_attack)
        factor = time_past_perc / m_attack;
    else if ((time_past_perc >= m_attack) && (time_past_perc <= m_release))
        factor = 1.0f;
    else
        factor = (1.0f - time_past_perc) / (1.0f - m_release);

    clamp(factor, g_hit_picture->least, 1.0f);

    pp.lerp(pp_identity, state, factor * m_spec_factor);
    return TRUE;
}

//////////////////////////////////////////////////////////////////////////
// CMonsterEffectorHit
//////////////////////////////////////////////////////////////////////////

CMonsterEffectorHit::CMonsterEffectorHit(float time, float amp, float periods, float power)
    : CEffectorCam(eCEMonsterHit, time)
{
    total = time;

    max_amp = amp * power;
    period_number = periods;
    this->power = power;

    const auto& slower = g_hit_shake->slower;
    offset.set(Random.randF(slower[0], slower[1]), Random.randF(slower[2], slower[3]),
        Random.randF(slower[4], slower[5]));
}

bool CMonsterEffectorHit::ProcessCam(CameraPose& view)
{
    fLifeTime -= Device.fTimeDelta;
    if (fLifeTime < 0)
        return FALSE;

    // процент оставшегося времени
    float time_left_perc = fLifeTime / total;

    float period_all = period_number * PI_MUL_2; // макс. значение цикла
    float cur_amp = max_amp * (PI / 180) * time_left_perc;

    Fvector dangle;
    dangle.x = cur_amp / offset.x * _sin(period_all / offset.x * (1.0f - time_left_perc));
    dangle.y = cur_amp / offset.y * _cos(period_all / offset.y * (1.0f - time_left_perc));
    dangle.z = cur_amp / offset.z * _sin(period_all / offset.z * (1.0f - time_left_perc));

    // Установить углы смещения
    view.turn(dangle.x, dangle.y, dangle.z);

    return TRUE;
}
