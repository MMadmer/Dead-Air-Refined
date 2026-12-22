#pragma once

#include "ai/monsters/control_path_builder.h"

class CPoltergeist;
class CCustomMonster;

class CPoltergeisMovementManager : public CControlPathBuilder
{
    using inherited = CControlPathBuilder;

    CPoltergeist* m_monster;

public:
    CPoltergeisMovementManager(CPoltergeist* monster) : inherited((CCustomMonster*)monster), m_monster(monster) {}
    ~CPoltergeisMovementManager() override {}
    void move_along_path(CPHMovementControl* movement_control, Fvector& dest_position, float time_delta) override;

    Fvector CalculateRealPosition();
};
