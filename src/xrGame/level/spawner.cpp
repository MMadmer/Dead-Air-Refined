// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "level/spawner.h"
#include "xrCore/Prof.h"

#include "xrEngine/Render.h"
#include "alife/xrServer_Objects_Abstract.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "base/character_definitions.h"
#include "xrCore/ReadAhead.h"
#include "xrCore/Tuning.h"
#include "object/Level.h"
#include "base/message_queue.h"
#include "xrAssets/Lane.h"
#include "alife/xrServer.h"
#include "alife/xrServer_Object_Base.h"

namespace
{
// configs\engine\coming_online.ltx
struct ComingOnline
{
    float frame_share; // seconds
    u32 recordings;

    void Read(const Tuning::Section& in)
    {
        in(frame_share, "frame_share");
        in(recordings, "recordings");
    }
};
const Tuning::Table<ComingOnline> g_coming_online{"engine_coming_online"};

// Whatever a section names that is a sound, or the first part of the names of numbered ones.
class SectionSounds final : public Assets::Work
{
    shared_str m_section;
    shared_str m_voice; // the folder of the owner's voice
    float m_need;
    xr_vector<xr_string> m_files; // the recordings that were found

public:
    SectionSounds(const shared_str& section, const shared_str& voice, const float need)
        : m_section(section), m_voice(voice), m_need(need)
    {
    }

    void load() override
    {
        for (const CInifile::Item& line : pSettings->r_section(m_section).Data)
        {
            std::string_view rest = line.second.size() ? line.second.c_str() : "";
            if (!rest.contains('\\'))
                continue;
            while (!rest.empty())
            {
                const std::string_view item = rest.substr(0, rest.find(','));
                rest.remove_prefix(std::min(item.size() + 1, rest.size()));
                const size_t begin = item.find_first_not_of(" \t");
                if (!item.contains('\\') || m_voice.size() + item.size() >= sizeof(string_path))
                    continue;
                const std::string_view name = item.substr(begin, item.find_last_not_of(" \t") + 1 - begin);

                string_path sound;
                xr_sprintf(sound, "%s%.*s", m_voice.size() ? m_voice.c_str() : "", int(name.size()), name.data());
                for (const xr_string& one : GEnv.Sound->series(sound, g_coming_online->recordings))
                    if (const pcstr file = GEnv.Sound->prepare(one.c_str()))
                        m_files.emplace_back(file);
            }
        }
        // Prepared, a sound is known but not read. Which of them will be heard nobody knows, so they come after what will be
        // seen.
        const ReadAhead::Rank rank{ u32(Assets::Priority::Prefetch), m_need };
        for (xr_string& file : m_files)
            ReadAhead::add(rank, [file = std::move(file)](ReadAhead::Batch& batch) { batch.file(file.c_str()); });
    }
};
} // namespace

Spawner::~Spawner()
{
    // The settings its sounds are read from may change between two levels.
    Assets::lane().drop_of(this);
    Assets::lane().finish_all_of(this);
}

CSE_Abstract* Spawner::EntityOf(const SpawnNotice& spawn) const
{
    CSE_Abstract* const entity = m_level.Server->ID_to_entity(spawn.id);
    return entity && entity->spawn_ticket == spawn.ticket ? entity : nullptr;
}

SpawnQueue::Asked Spawner::Ask(CSE_Abstract& entity, const float need)
{
    SpawnQueue::Asked asked;
    Assets::Order order{ Assets::Priority::Announced, need };

    const CSE_Visual* const visual = smart_cast<const CSE_Visual*>(&entity);
    pcstr model = visual ? visual->get_visual() : nullptr;
    if ((!model || !*model) && pSettings->line_exist(entity.s_name, "visual"))
        model = pSettings->r_string(entity.s_name, "visual");
    if (model && *model)
        asked.model = GEnv.Render->model_Announce(model, order);

    shared_str voice;
    if (const CSE_ALifeTraderAbstract* const person = smart_cast<const CSE_ALifeTraderAbstract*>(&entity);
        person && person->m_SpecificCharacter.size())
        voice = character_of(person->m_SpecificCharacter).voice;
    const auto [sounds, first] = m_sounds.try_emplace(u64(entity.s_name._get()) ^ (u64(voice._get()) << 1));
    if (first)
    {
        order.owner = this;
        sounds->second = Assets::lane().add(std::make_unique<SectionSounds>(entity.s_name, voice, need), order);
    }
    asked.sounds = sounds->second;
    return asked;
}

void Spawner::Announced(const SpawnNotice& spawn)
{
    CSE_Abstract* const entity = EntityOf(spawn);
    if (!entity)
        return;
    if (spawn.at_once || Device.dwPrecacheFrame)
    {
        // A level begins with hundreds that are made one after another, and the asset lane reads ahead of them. There is
        // nothing to read ahead of in one that is made in this very round.
        if (Device.dwPrecacheFrame)
            Ask(*entity, 0.f);
        m_arrivals.push_back(spawn);
    }
    else
        m_queue.Add(spawn, Ask(*entity, -Device.vCameraPosition.distance_to(entity->o_Position)), Device.dwTimeContinual);
}

void Spawner::Before(const u16 id)
{
    MakeArrivals();
    if (m_queue.Awaits(id))
        MakeUnitOf(id);
}

void Spawner::Update()
{
    MakeArrivals();
    if (m_queue.Empty())
        return;

    const Prof::Zone zone("spawns");
    CTimer clock;
    clock.Start();
    Arrange();
    do
    {
        const std::span<const SpawnNotice> unit = m_queue.Next();
        if (unit.empty())
            break;
        Make(unit);
    } while (clock.GetElapsed_sec() < g_coming_online->frame_share);
}

void Spawner::Arrange()
{
    const auto look = [this](const SpawnNotice& spawn, SpawnQueue::Asked& asked, SpawnQueue::Entity& known)
    {
        const CSE_Abstract* const entity = EntityOf(spawn);
        if (!entity)
            return false;
        const auto there = [](Assets::Ticket& ticket)
        {
            if (ticket && !Assets::lane().pending(ticket))
                ticket = {};
            return !ticket;
        };
        const CSE_ALifeMonsterAbstract* const creature = smart_cast<const CSE_ALifeMonsterAbstract*>(entity);
        known.position = entity->o_Position;
        known.holder = entity->ID_Parent;
        known.squad = creature ? creature->m_group_id : SpawnQueue::Nobody;
        known.ready = there(asked.model) && there(asked.sounds);
        return true;
    };
    m_queue.Arrange(look, Device.vCameraPosition, Device.dwTimeContinual);
}

void Spawner::MakeArrivals()
{
    for (const SpawnNotice& spawn : m_arrivals)
    {
        if (const CSE_Abstract* const entity = EntityOf(spawn); entity && m_queue.Awaits(entity->ID_Parent))
            MakeUnitOf(entity->ID_Parent);
        m_level.cl_Process_Spawn(spawn);
    }
    m_arrivals.clear();
}

void Spawner::MakeUnitOf(const u16 id)
{
    Arrange();
    Make(m_queue.UnitOf(id));
}

void Spawner::Make(const std::span<const SpawnNotice> unit)
{
    for (const SpawnNotice& spawn : unit)
        m_level.cl_Process_Spawn(spawn);
}
