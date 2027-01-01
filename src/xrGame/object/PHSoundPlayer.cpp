#include "StdAfx.h"

#include "object/PHSoundPlayer.h"
#include "object/PhysicsShellHolder.h"
#include "object/struck_things.h"
#include "xrSound/MaterialSounds.h"
#include "xrMaterialSystem/GameMtlLib.h"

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
    if (vel.square_magnitude() <= g_struck_things->sounds_from)
        return;
    PairSounds& sounds = material_sounds.of(pair);
    m_sound.clone(sounds.next_collision(), st_Effect, sg_SourceType);
    m_sound.play_at_pos(m_object, pos);
    m_sound.set_volume(volume);
}
