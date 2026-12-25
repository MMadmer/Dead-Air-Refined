#pragma once

#include "xrEngine/ObjectRef.h"
#include "xrEngine/Feel_Touch.h"

class CEntityAlive;

class CBaseMonster;

class CMonsterCorpseManager
{
    CBaseMonster* monster;

    ObjectRef<const CEntityAlive> corpse;

    Fvector position;

    bool forced;

    void recall();

public:
    CMonsterCorpseManager();
    ~CMonsterCorpseManager();
    void init_external(CBaseMonster* M);

    void update();

    void force_corpse(const CEntityAlive* corpse);
    void unforce_corpse();

    const CEntityAlive* get_corpse() { return corpse; }
    const Fvector& get_corpse_position() { return position; }
    void reinit();
};
