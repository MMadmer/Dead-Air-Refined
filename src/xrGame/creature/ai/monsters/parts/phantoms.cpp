// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/phantoms.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/parts/phantom.h"
#include "player/Actor.h"
#include "player/actor_memory.h"
#include "object/Level.h"
#include "player/pp_effector_custom.h"
#include "object/visual_memory_manager.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrAICore/Navigation/level_graph.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_enemy_memory.h"
#include "creature/ai/perception/beliefs.h"
#include "object/GameObject.h"
#include "level/vision_client.h"
#include "base/alife_space.h"
#include "alife/xrServer_Object_Base.h"
#include "base/xrServer_Space.h"
#include "xrCore/Tuning.h"

namespace
{
struct PhantomsRules
{
    shared_str section;
    u32 fewest;
    Fvector2 sent_within;
    u32 attempts;
    float aura_fade, aura_within;
    u32 aura_after_seen, aura_after_saw;
    void Read(const Tuning::Section& in)
    {
        in(section, "section");
        in(fewest, "fewest", 0, 255);
        in(sent_within, "sent_within", 0.f, 1000.f);
        in(attempts, "attempts");
        in(aura_fade, "aura_fade", 1.f);
        in(aura_within, "aura_within");
        in(aura_after_seen, "aura_after_seen");
        in(aura_after_saw, "aura_after_saw");
    }
};
const Tuning::Table<PhantomsRules> g_phantoms{"engine_phantoms"};
} // namespace

class PhantomAura final : public CPPEffectorCustom
{
    u32 m_turned{Device.dwTimeGlobal};
    bool m_leaves{};

public:
    explicit PhantomAura(const SPPInfo& picture) : CPPEffectorCustom(picture) {}

    void switch_off()
    {
        m_leaves = true;
        m_turned = Device.dwTimeGlobal;
    }

protected:
    bool update() override
    {
        const float share = float(Device.dwTimeGlobal - m_turned) / g_phantoms->aura_fade;
        m_factor = m_leaves ? 1.f - share : std::min(share, 1.f);
        return m_factor >= 0.f;
    }
};

void Phantoms::load(pcstr section)
{
    m_copy = pSettings->read_if_exists<pcstr>(section, "phantom_section", g_phantoms->section.c_str());
    m_fewest = pSettings->read_if_exists<u8>(section, "Min_Phantoms_Count", u8(g_phantoms->fewest));
    u8 most = 0;
    pSettings->read_if_exists(most, section, "Phantoms_Count", "Max_Phantoms_Count", true);
    m_slots.assign(most, 0);
    pSettings->read_if_exists(m_pause, section, "Time_Phantom_Respawn", "Time_Phantom_Appear", true);
    m_picture = pSettings->read_if_exists<pcstr>(section, "aura_effector", nullptr);
}

void Phantoms::reinit()
{
    m_seen_by_actor = 0;
    m_saw_actor = 0;
}

void Phantoms::join(Phantom& copy) { m_copies.push_back(&copy); }

// The slots are alike: with a copy gone, one of those that are out is free.
void Phantoms::leave(Phantom& copy)
{
    if (!std::erase(m_copies, &copy))
        return;
    if (const auto slot = std::ranges::find(m_slots, out); slot != m_slots.end())
        *slot = time();
}

bool Phantoms::send()
{
    u32 node;
    const Fvector2& within = g_phantoms->sent_within;
    if (!body.control().path_builder().get_node_in_radius(
            body.ai_location().level_vertex_id(), within.x, within.y, g_phantoms->attempts, node))
        return false;

    CSE_Abstract* copy =
        Level().spawn_item(m_copy, ai().level_graph().vertex_position(node), node, ALife::_OBJECT_ID(-1), true);
    CSE_ALifeMonsterBase* const monster = smart_cast<CSE_ALifeMonsterBase*>(copy);
    const bool sent = monster;
    if (sent)
    {
        monster->m_spec_object_id = body.ID();
        NET_Packet packet;
        copy->Spawn_Write(packet, TRUE);
        Level().Send(packet);
    }
    F_entity_Destroy(copy);
    return sent;
}

void Phantoms::dismiss()
{
    for (Phantom* const copy : m_copies)
        copy->dismiss();
    m_copies.clear();
    std::ranges::replace(m_slots, out, time());
}

void Phantoms::think()
{
    show_aura();

    if (!body.EnemyMan.get_enemy())
    {
        dismiss();
        return;
    }
    if (m_copies.size() >= m_slots.size())
        return;

    for (u32& slot : m_slots)
    {
        if (slot != out && time() > slot + m_pause && send())
            slot = out;
    }
}

void Phantoms::on_death()
{
    hide_aura();
    dismiss();
}

void Phantoms::on_destroy()
{
    hide_aura();
    dismiss();
}

bool Phantoms::troubles(const CActor& actor)
{
    const CVisualMemoryManager& sight = actor.memory().visual();
    const auto sees_copy = [&sight](const auto& seen) {
        const CBaseMonster* const monster = smart_cast<const CBaseMonster*>(seen.m_object.get());
        return monster && monster->part<Phantom>() && sight.visible_now(seen.m_object);
    };
    if (std::ranges::any_of(sight.objects(), sees_copy))
        m_seen_by_actor = time();

    m_saw_actor = 0;
    for (const Phantom* const copy : m_copies)
    {
        const CBaseMonster& monster = copy->monster();
        if (monster.EnemyMan.get_enemy() == &actor)
            m_saw_actor = time();
        else if (const Perception::Belief* const belief = monster.EnemyMemory.belief(actor.ID()))
            m_saw_actor = std::max(m_saw_actor, belief->e.t_observed);
    }

    return (m_seen_by_actor + g_phantoms->aura_after_seen > time() ||
               m_saw_actor + g_phantoms->aura_after_saw > time()) &&
        body.Position().distance_to(actor.Position()) < g_phantoms->aura_within;
}

void Phantoms::show_aura()
{
    CActor* const actor = Actor();
    if (!m_picture || !actor)
        return;

    if (!troubles(*actor))
        hide_aura();
    else if (!m_aura)
    {
        PhantomAura* const aura = xr_new<PhantomAura>(read_picture(m_picture));
        actor->Cameras().AddPPEffector(aura);
        m_aura = {aura, actor};
    }
}

// The camera forgets the picture by itself once it has faded, and lets it go with the actor.
void Phantoms::hide_aura()
{
    if (m_aura && Actor())
        m_aura->switch_off();
    m_aura = nullptr;
}
