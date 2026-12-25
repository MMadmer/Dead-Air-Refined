// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "creature/ai/monsters/creature_part.h"
#include "object/light_fixture.h"

class CSE_Abstract;

// The living creature sheds light, from its head unless the section names another bone.
class Glow final : public CreaturePart
{
    LightFixture m_light;

public:
    using CreaturePart::CreaturePart;

    void on_spawn(const CSE_Abstract& server) override;
    void on_destroy() override { m_light.destroy(); }
    void on_death() override { m_light.set(false); }
};
