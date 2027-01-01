#include "StdAfx.h"

#include "object/ParticlesObject.h"
#include "xrEngine/defines.h"
#include "xrEngine/EffectStage.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrCore/Tuning.h"

const Fvector zero_vel = {0.f, 0.f, 0.f};

namespace
{
// An endless effect that is stopped and left alone is over when its last particle is. Those that would stay for good are
// taken away.
struct StoppedEffects
{
    s32 lives_out; // ms

    void Read(const Tuning::Section& in) { in(lives_out, "lives_out", 0); }
};
const Tuning::Table<StoppedEffects> g_stopped_effects{"engine_stopped_effects"};

EffectStage& stage() { return g_pGamePersistent->Effects(); }
} // namespace

CParticlesObject::CParticlesObject(LPCSTR p_name, BOOL bAutoRemove, bool destroy_on_game_load)
    : inherited(destroy_on_game_load), m_name(p_name ? p_name : "")
{
    m_bAutoRemove = bAutoRemove;
    m_frame.identity();
    // Of an effect of particles.xr it is known at once how long it plays, of another one when it is made.
    if (const auto seconds = stage().bank().limit(m_name.c_str()))
    {
        Judge(*seconds <= 0);
        if (!m_bLooped)
            m_iLifeTime = iFloor(*seconds * 1000.f);
    }
}

CParticlesObject::~CParticlesObject() { stage().player().remove(m_effect); }

void CParticlesObject::Judge(const bool endless)
{
    m_judged = true;
    m_bLooped = endless;
    if (!endless)
        return;
    m_iLifeTime = m_bStopping ? g_stopped_effects->lives_out : 0;
    if (m_bAutoRemove && !m_bStopping)
        Msg("! The effect [%s] never ends, nobody would stop it: it is not played", m_name.c_str());
}

bool CParticlesObject::IsLooped()
{
    if (!m_judged)
        Judge(stage().bank().is_endless(m_name.c_str()));
    return m_bLooped;
}

//----------------------------------------------------
void CParticlesObject::Move(const Fmatrix& m, const Fvector& vel, bool local)
{
    m_frame = m;
    m_velocity = vel;
    m_orders.move = true;
    m_orders.local = local;
    // It is made while the game goes on, whichever of the two it turns out to be.
    if (!m_begun)
        stage().bank().prepare(m_name.c_str(), local);
}

void CParticlesObject::SetXFORM(const Fmatrix& m) { Move(m, zero_vel, true); }
void CParticlesObject::UpdateParent(const Fmatrix& m, const Fvector& vel) { Move(m, vel, false); }

void CParticlesObject::Play(bool bHudMode)
{
    m_orders.hud |= bHudMode;
    m_orders.play = true;
    m_orders.stop = false;
    m_bStopping = false;
}

void CParticlesObject::play_at_pos(const Fvector& pos, BOOL xform)
{
    Fmatrix m;
    m.translate(pos);
    Move(m, zero_vel, xform);
    Play(false);
}

void CParticlesObject::Stop(BOOL bDefferedStop)
{
    if (bDefferedStop)
        m_orders.stop = true;
    else
    {
        m_orders.clear = true;
        m_orders.play = m_orders.stop = false;
    }
    m_bStopping = true;
    if (m_bLooped)
        m_iLifeTime = g_stopped_effects->lives_out;
}

// False while it is still being made.
bool CParticlesObject::Begin()
{
    effects::Bank& bank = stage().bank();
    effects::Player& player = stage().player();
    const bool local = m_orders.move ? m_orders.local : m_local;
    if (player.is_playing(m_effect) && local == m_local)
    {
        if (m_orders.move)
            player.place(m_effect, effects::Placement::of(m_frame), m_velocity);
        player.restart(m_effect);
        return true;
    }
    if (bank.prepare(m_name.c_str(), local) == effects::Making::Asked)
        return false;
    player.remove(std::exchange(m_effect, {}));
    m_begun = true;
    m_local = local;
    const auto effect = bank.find(m_name.c_str(), local);
    if (!m_judged)
        Judge(effect && !effect->ends);
    if (effect)
    {
        m_asks_body = effect->asks_body;
        m_effect = player.play(effect, {.place = effects::Placement::of(m_frame), .velocity = m_velocity, .in_hand = m_orders.hud, .body = m_body});
    }
    return true;
}

void CParticlesObject::Obey(u32)
{
    if (m_bDead)
        return;
    effects::Player& player = stage().player();
    if (std::exchange(m_orders.clear, false))
        player.remove(std::exchange(m_effect, {}));
    if (m_orders.play)
    {
        if (!Begin())
            return;
        m_orders.play = false;
        // Stopped at once, it still has its first step.
        m_orders.move = false;
        return;
    }
    if (std::exchange(m_orders.move, false))
        player.place(m_effect, effects::Placement::of(m_frame), m_velocity);
    if (std::exchange(m_orders.stop, false))
        player.stop(m_effect);
}

void CParticlesObject::Settle(u32 dt)
{
    if (m_bDead)
        return;
    if (m_begun && !m_orders.play && !stage().player().is_playing(m_effect))
        m_iLifeTime = 0;
    // One that never ends has no time of its own until it is stopped.
    if (m_bLooped && !m_bStopping)
        dt = 0;
    inherited::Settle(dt);
    if (m_bDead)
        stage().player().remove(std::exchange(m_effect, {}));
}

bool CParticlesObject::IsAutoRemove()
{
    if (m_bAutoRemove)
        return true;
    else
        return false;
}
void CParticlesObject::SetAutoRemove(bool auto_remove)
{
    VERIFY(m_bStopping || !IsLooped());
    m_bAutoRemove = auto_remove;
}

//играются ли партиклы, отличается от PSI_Alive, тем что после
//остановки Stop партиклы могут еще доигрывать анимацию IsPlaying = true
bool CParticlesObject::IsPlaying()
{
    return m_orders.play || (!m_orders.clear && stage().player().is_playing(m_effect));
}
