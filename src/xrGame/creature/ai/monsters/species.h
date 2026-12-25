// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The species that are a class for scripts and for the factory of objects alone: what each is made of is its rows
// (creature_rows.cpp).
#pragma once

#include "creature/ai/monsters/basemonster/base_monster.h"
#include "object/GameObject.h"

class CAI_Bloodsucker final : public CBaseMonster
{
public:
    CAI_Bloodsucker() : CBaseMonster("bloodsucker") {}

    void force_visibility_state(int state);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

class CAI_Boar final : public CBaseMonster
{
public:
    CAI_Boar() : CBaseMonster("boar") {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

class CBurer final : public CBaseMonster
{
public:
    CBurer() : CBaseMonster("burer") {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

class CCat final : public CBaseMonster
{
public:
    CCat() : CBaseMonster("cat") {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

class CChimera final : public CBaseMonster
{
public:
    CChimera() : CBaseMonster("chimera") {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

class CAI_Dog final : public CBaseMonster
{
public:
    CAI_Dog() : CBaseMonster("dog") {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

class CAI_Flesh final : public CBaseMonster
{
public:
    CAI_Flesh() : CBaseMonster("flesh") {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

class CFracture final : public CBaseMonster
{
public:
    CFracture() : CBaseMonster("fracture") {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

class CAI_PseudoDog : public CBaseMonster
{
public:
    explicit CAI_PseudoDog(pcstr species = "pseudodog") : CBaseMonster(species) {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

class CController final : public CBaseMonster
{
public:
    CController() : CBaseMonster("controller") {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

class CPoltergeist final : public CBaseMonster
{
public:
    CPoltergeist() : CBaseMonster("poltergeist") {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

class CPsyDog final : public CAI_PseudoDog
{
public:
    CPsyDog() : CAI_PseudoDog("psy_dog") {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CAI_PseudoDog);
};

class CPsyDogPhantom final : public CAI_PseudoDog
{
public:
    CPsyDogPhantom() : CAI_PseudoDog("psy_dog_phantom") {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CAI_PseudoDog);
};

class CPseudoGigant final : public CBaseMonster
{
public:
    CPseudoGigant() : CBaseMonster("pseudogigant") {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

class CSnork final : public CBaseMonster
{
public:
    CSnork() : CBaseMonster("snork") {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

class CTushkano final : public CBaseMonster
{
public:
    CTushkano() : CBaseMonster("tushkano") {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

class CZombie final : public CBaseMonster
{
public:
    CZombie() : CBaseMonster("zombie") {}

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
