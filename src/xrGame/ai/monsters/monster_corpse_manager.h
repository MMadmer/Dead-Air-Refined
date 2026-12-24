#pragma once
#include "ai_monster_defs.h"

class CBaseMonster;

class CMonsterCorpseManager
{
    CBaseMonster* monster;

    const CEntityAlive* corpse;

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
    void remove_links(const IGameObject* O);
};
