// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The creature seizes the mind of the player from afar: it draws his sight to its face, holds him so and strikes. It
// goes through four motions of the model, psy_attack_0 to psy_attack_3; one whose model lacks them never does it.
#pragma once

#include "creature/ai/monsters/creature_part.h"

class CBaseMonster;

class PsyGrip final : public CreaturePart
{
    // Leads the body while the grip lasts.
    class Control;
    xr_unique_ptr<Control> m_control;

public:
    explicit PsyGrip(CBaseMonster& body);
    ~PsyGrip() override;

    void update() override;
    void on_destroy() override;
    void on_death() override;
};
