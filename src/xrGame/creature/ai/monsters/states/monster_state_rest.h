#pragma once

#include "creature/ai/monsters/state_choice.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/skills.h"

struct StateNode;

class CStateMonsterRest : public CStateChoice
{
protected:
    using inherited = CStateChoice;

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();

    void initialize() override;
    void finalize() override;
    void critical_finalize() override;

protected:
    std::string_view name() const override { return "rest"; }
    std::span<const Skills::Row> rows() const override;
    bool holds(const Skills::Condition& condition) override;

private:
    TTime m_lay_down{};
};
