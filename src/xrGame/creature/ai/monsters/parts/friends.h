// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Whom the creature never takes for an enemy: the people of some communities, and whatever is of some sections.
#pragma once

#include "creature/ai/monsters/creature_part.h"

class CEntityAlive;

class Friends final : public CreaturePart
{
    xr_vector<shared_str> m_communities;
    xr_vector<shared_str> m_sections;

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    [[nodiscard]] bool is_friend(const CEntityAlive& other) const override;
};
