#include "StdAfx.h"

#include "PHSoundPlayer.h"
#include "PhysicsShellHolder.h"
CPHSoundPlayer::CPHSoundPlayer(CPhysicsShellHolder* obj) { m_object = obj; }
CPHSoundPlayer::~CPHSoundPlayer()
{
    m_sound.stop();
    m_object = nullptr;
}

void CPHSoundPlayer::Play(SGameMtlPair& pair, const Fvector& pos, const float volume)
{
    if (m_sound._feedback())
        return;
    Fvector vel;
    m_object->PHGetLinearVell(vel);
    if (vel.square_magnitude() <= 0.01f)
        return;
    VERIFY2(!pair.CollideSounds.empty(), pair.dbg_Name());
    m_sound.clone(pair.next_collide_sound(), st_Effect, sg_SourceType);
    m_sound.play_at_pos(m_object, pos);
    m_sound.set_volume(volume);
}
