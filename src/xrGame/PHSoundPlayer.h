#pragma once
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrEngine/Feel_Touch.h"

class CPhysicsShellHolder;

class CPHSoundPlayer
{
    ref_sound m_sound;
    CPhysicsShellHolder* m_object;

public:
    void Play(SGameMtlPair& pair, const Fvector& pos, float volume);
    CPHSoundPlayer(CPhysicsShellHolder* m_object);
    virtual ~CPHSoundPlayer();

private:
};
