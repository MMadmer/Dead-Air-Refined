// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "base/relation_rules.h"

#include <format>

namespace
{
std::unique_ptr<const RelationRules> g_relation_rules;

class RulesReader
{
public:
    explicit RulesReader(const CInifile& ini) : m_ini(ini) {}

    int cost(const std::string& line) const { return has(actions, line) ? m_ini.r_s32(actions, line.c_str()) : 0; }
    int threshold(pcstr line) const { return has(relations, line) ? m_ini.r_s16(relations, line) : 0; }
    u32 milliseconds(pcstr line) const { return has(actions, line) ? u32(1000.f * m_ini.r_float(actions, line)) : 0; }

    RelationRules::Limits limits(pcstr line) const
    {
        if (!has(actions, line))
            return {};
        const Ivector2 read = m_ini.r_ivector2(actions, line);
        return {std::min(read.x, read.y), std::max(read.x, read.y)};
    }

    // The lines `<situation><relation>_<deed>_goodwill` and `_reputation`.
    RelationRules::Deed deed(pcstr situation, pcstr name) const
    {
        RelationRules::Deed read;
        static constexpr pcstr whose[] = {"friend", "neutral", "enemy"};
        for (size_t i = 0; i < std::size(whose); ++i)
        {
            const std::string line = std::format("{}{}_{}", situation, whose[i], name);
            read.by_relation[i] = {cost(line + "_goodwill"), cost(line + "_reputation")};
        }
        read.community = m_ini.read_if_exists<s32>(actions, std::format("{}community_member_{}_goodwill", situation, name).c_str(), 0);
        return read;
    }

private:
    static constexpr pcstr actions = "action_points";
    static constexpr pcstr relations = "game_relations";

    bool has(pcstr section, const std::string& line) const
    {
        if (m_ini.line_exist(section, line.c_str()))
            return true;
        Msg("! [%s] has no line '%s': taken for 0", section, line.c_str());
        return false;
    }

    const CInifile& m_ini;
};
} // namespace

RelationRules::RelationRules(const CInifile& ini)
{
    const RulesReader read(ini);
    kill = read.deed("", "kill");
    help = read.deed("", "fight_help");
    attack = read.deed("free_", "attack");
    attack_in_danger = read.deed("danger_", "attack");

    person = read.limits("personal_goodwill_limits");
    community = read.limits("community_goodwill_limits");

    // The configs of the game spell the word so.
    neutral_from = read.threshold("attitude_neutal_threshold");
    friend_from = read.threshold("attitude_friend_threshold");
    goodwill = {read.threshold("goodwill_friend"), read.threshold("goodwill_neutal"), read.threshold("goodwill_enemy")};

    attack_pause = read.milliseconds("min_attack_delta_time");
    fight_memory = read.milliseconds("fight_remember_time");
}

const RelationRules& relation_rules()
{
    VERIFY(g_relation_rules);
    return *g_relation_rules;
}

void read_relation_rules() { g_relation_rules = std::make_unique<const RelationRules>(*pSettings); }
