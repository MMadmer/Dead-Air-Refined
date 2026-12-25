#pragma once

#include "creature/ai/monsters/state_choice.h"
#include "creature/ai/monsters/skills.h"

struct StateNode;

class CStateMonsterAttack : public CStateChoice
{
protected:
    using inherited = CStateChoice;

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();

    void initialize() override;
    void execute() override;

protected:
    std::string_view name() const override { return "attack"; }
    std::span<const Skills::Row> rows() const override;
    void setup_substates() override;
};
