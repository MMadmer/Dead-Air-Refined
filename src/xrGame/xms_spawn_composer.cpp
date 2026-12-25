// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

// XMS spawn composer: applies module .xspawn layers on top of the freshly
// loaded base spawn graph. Base spawn ids never move; module vertices live in
// per-module persistent id ranges. See docs/dead-air/XMS_ARCHITECTURE.md p.7.

#include "alife_spawn_registry.h"
#include "xrServerEntities/xrServer_Objects.h"		// CSE_Shape: restrictors carry their geometry
#include "xrServerEntities/xrServer_Objects_ALife.h"	// CSE_ALifeObjectPhysic: fixed_bones
#include "xrServerEntities/xrServer_Objects_ALife_Monsters.h" // world rules: who is population
#include "xrServerEntities/xrServer_Objects_Alife_Smartcovers.h" // CSE_SmartCover: animpoint description
#include "xms_world.h"
#include "xrCore/Platform/File.h"
#include "xrCore/XMS/xms_core.h"
#include "xrCore/XMS/xms_names.h"
#include "server_entity_wrapper.h"
#include "xrServerEntities/alife_space.h"
#include "xrServerEntities/ShapeData.h"
#include "xrServerEntities/xrServer_Object_Base.h"
#include "xrServerEntities/xrServer_Objects_Abstract.h"
#include "xrServerEntities/xrServer_Space.h"
#include "xrEngine/Feel_Touch.h"

namespace
{
struct OpSection
{
    xr_string name; // section name without the "obj:" prefix
    xr_vector<std::pair<xr_string, xr_string>> keys;

    pcstr value(pcstr key) const
    {
        for (const auto& [k, v] : keys)
            if (0 == xr_strcmp(k.c_str(), key))
                return v.c_str();
        return nullptr;
    }
};

bool parse_fvector(pcstr text, Fvector& out)
{
    return text && 3 == scan(text, out.x, " ,", out.y, " ,", out.z);
}

GameGraph::_GRAPH_ID nearest_game_vertex(const CGameGraph& graph, GameGraph::_LEVEL_ID level_id, const Fvector& position)
{
    GameGraph::_GRAPH_ID best = GameGraph::_GRAPH_ID(-1);
    float best_distance = flt_max;
    for (GameGraph::_GRAPH_ID i = 0, count = GameGraph::_GRAPH_ID(graph.header().vertex_count()); i < count; ++i)
    {
        const CGameGraph::CGameVertex* vertex = graph.vertex(i);
        if (vertex->level_id() != level_id)
            continue;
        const float distance = vertex->level_point().distance_to_sqr(position);
        if (distance < best_distance)
        {
            best_distance = distance;
            best = i;
        }
    }
    return best;
}

// Which world rule a base spawn object answers to, WorldRules::Count when it is no
// population at all. The player is never population; a squad goes by its config (a
// story id means the game placed it on purpose, a monster faction means mutants); a
// person the level placed is one of the game's own characters; a mutant with a story
// id is one too.
u32 population_rule(CSE_Abstract& object)
{
    using Rules = XMS::WorldRules;
    if (smart_cast<CSE_ALifeCreatureActor*>(&object))
        return Rules::Count;
    if (smart_cast<CSE_ALifeOnlineOfflineGroup*>(&object))
    {
        pcstr section = object.name();
        if (!section || !pSettings->section_exist(section))
            return Rules::Count;
        if (pSettings->line_exist(section, "story_id"))
            return Rules::OriginalNpcs;
        pcstr faction = pSettings->line_exist(section, "faction") ? pSettings->r_string(section, "faction") : "";
        return (faction && 0 == strncmp(faction, "monster", 7)) ? Rules::Mutants : Rules::RandomStalkers;
    }
    // a trader is its own entity class, not a human: Sidorovich would survive an empty world
    if (smart_cast<CSE_ALifeHumanAbstract*>(&object) || smart_cast<CSE_ALifeTrader*>(&object))
        return Rules::OriginalNpcs;
    if (smart_cast<CSE_ALifeMonsterAbstract*>(&object))
    {
        const CSE_ALifeObject* alife_object = smart_cast<CSE_ALifeObject*>(&object);
        const bool storied = alife_object && (alife_object->m_story_id != INVALID_STORY_ID ||
            (alife_object->m_ini_string.size() && strstr(alife_object->m_ini_string.c_str(), "story_id")));
        return storied ? Rules::OriginalNpcs : Rules::Mutants;
    }
    return Rules::Count;
}

// custom_data value: inline ltx text, or @relative\path.ltx inside the module
bool resolve_custom_data(const XMS::Module& m, pcstr value, shared_str& out)
{
    if (!value || !value[0])
        return false;
    if (value[0] != '@')
    {
        out = value;
        return true;
    }
    string_path path;
    xr_sprintf(path, "%s%s", m.root.c_str(), value + 1);
    const Platform::FileMapping file(path);
    if (!file)
    {
        Msg("! XMS: custom_data file not found [%s]", path);
        return false;
    }
    const std::string_view text(reinterpret_cast<pcstr>(file.data()), file.size());
    out = xr_string(text.substr(0, text.find('\0'))).c_str();
    return true;
}

// A name of the whole game two owners took: said once per start, though the spawn is composed again for
// every game started or loaded.
void name_taken(pcstr subject, pcstr loser, pcstr winner, pcstr line)
{
    static xr_set<xr_string> said;
    if (!said.insert(xr_string(subject) + '\n' + loser).second)
        return;
    Msg("! XMS: %s", line);
    XMS::AddConflict(XMS::ConflictKind::Name, subject, loser, winner);
}

// The story name the scripts register an object under (story_objects.check_spawn_ini_for_story_id): the
// first line of [story_object] in its custom data, else the story_id of its section. `in_custom` says the
// custom data has the section; empty for no name.
xr_string story_name(const CSE_ALifeObject& object, bool& in_custom)
{
    in_custom = false;
    const pcstr custom = object.m_ini_string.c_str();
    if (custom && strstr(custom, "story_object"))
    {
        const std::string name = XMS::Names::StoryNameIn(custom, in_custom);
        if (in_custom)
            return xr_string(name.c_str());
    }
    pcstr section = object.s_name.c_str();
    if (section && pSettings->line_exist(section, "story_id"))
        if (pcstr name = pSettings->r_string(section, "story_id"); name && name[0])
            return name;
    return xr_string();
}

// "a,b" -> a and b; either may be empty
void split_pair(pcstr text, xr_string& first, xr_string& second)
{
    const xr_string s = text ? text : "";
    const size_t comma = s.find(',');
    first = s.substr(0, comma);
    second = comma == xr_string::npos ? xr_string() : s.substr(comma + 1);
    auto trim = [](xr_string& v) {
        while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
        while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
    };
    trim(first);
    trim(second);
}

// The light of a hanging lamp: the op's lamp_* keys.
void apply_lamp(const OpSection& op, CSE_ALifeObjectHangingLamp& lamp)
{
    if (pcstr v = op.value("lamp_flags"))
        lamp.flags.assign(u16(atoi(v)));
    if (pcstr v = op.value("lamp_color"))
        lamp.color = u32(strtoul(v, nullptr, 16));
    if (pcstr v = op.value("lamp_light"))
        scan(v, lamp.brightness, " ,", lamp.range, " ,", lamp.spot_cone_angle, " ,", lamp.m_virtual_size);
    if (pcstr v = op.value("lamp_animator"))
        lamp.color_animator = v;
    if (pcstr v = op.value("lamp_texture"))
        lamp.light_texture = v;
    xr_string a, b;
    if (pcstr v = op.value("lamp_bones"))
    {
        split_pair(v, a, b);
        lamp.light_main_bone = a.c_str();
        lamp.light_ambient_bone = b.c_str();
    }
    if (pcstr v = op.value("lamp_ambient"))
    {
        scan(v, lamp.m_ambient_radius, " ,", lamp.m_ambient_power);
        xr_string rest;
        split_pair(v, a, rest);
        split_pair(rest.c_str(), a, b);
        lamp.m_ambient_texture = b.c_str();
    }
    if (pcstr v = op.value("lamp_volumetric"))
        scan(v, lamp.m_volumetric_quality, " ,", lamp.m_volumetric_intensity, " ,", lamp.m_volumetric_distance);
    if (pcstr v = op.value("lamp_glow"))
    {
        lamp.glow_radius = float(atof(v));
        split_pair(v, a, b);
        lamp.glow_texture = b.c_str();
    }
    if (pcstr v = op.value("lamp_health"))
        lamp.m_health = float(atof(v));
    if (pcstr fixed = op.value("fixed_bones"))
        lamp.fixed_bones = fixed;
}
} // namespace

void CALifeSpawnRegistry::xms_compose()
{
    if (!XMS::Active() || !m_game_graph)
        return;

    // stable addressing of base objects: "<level>/<name_replace>" -> spawn id
    xr_map<xr_string, ALife::_SPAWN_ID> base_by_key;
    for (const auto& [vertex_id, vertex] : m_spawns.vertices())
    {
        // graph location lives on the ALife layer of the entity
        const CSE_ALifeObject* object = smart_cast<const CSE_ALifeObject*>(&vertex->data()->object());
        if (!object)
            continue;
        const auto* graph_vertex = m_game_graph->vertex(object->m_tGraphID);
        if (!graph_vertex || !m_game_graph->header().level_exist(graph_vertex->level_id()))
            continue;
        xr_string key = m_game_graph->header().level(graph_vertex->level_id()).name().c_str();
        key += "/";
        key += object->name_replace();
        base_by_key.emplace(std::move(key), vertex_id);
    }

    // ledger attribution: who touched a base object last
    xr_map<xr_string, xr_string> last_toucher;
    u32 added = 0, modified = 0, removed = 0, failed = 0;
    // what the modules add, in load order: the names of the whole game they take are told apart below
    xr_unordered_map<ALife::_SPAWN_ID, const XMS::Module*> added_by;
    xr_vector<ALife::_SPAWN_ID> added_order;
    xr_map<xr_string, xr_string> base_smarts; // smart terrain name -> "game" or the module that has it

    // ---- world rules: the original population this mode does not keep ---------------
    // Base objects only, and before any module op: a module's own NPCs are never "the
    // original game", and a modify op aimed at a culled NPC reports as any other missing
    // target. The Lua side (xms_world.script) filters what scripts spawn at start.
    u32 culled = 0;
    if (XmsWorld::Declared())
    {
        xr_vector<ALife::_SPAWN_ID> doomed;
        for (const auto& [vertex_id, vertex] : m_spawns.vertices())
        {
            CSE_Abstract& object = vertex->data()->object();
            const u32 rule = population_rule(object);
            if (rule >= XMS::WorldRules::Count)
                continue;
            const CSE_ALifeObject* alife_object = smart_cast<CSE_ALifeObject*>(&object);
            const auto* graph_vertex = alife_object ? m_game_graph->vertex(alife_object->m_tGraphID) : nullptr;
            pcstr level = graph_vertex && m_game_graph->header().level_exist(graph_vertex->level_id()) ?
                m_game_graph->header().level(graph_vertex->level_id()).name().c_str() :
                nullptr;
            if (!XmsWorld::Keep(rule, level))
                doomed.push_back(vertex_id);
        }
        for (const ALife::_SPAWN_ID id : doomed)
        {
            for (const auto& [other_id, other_vertex] : m_spawns.vertices())
                if (other_id != id && m_spawns.edge(other_id, id))
                    m_spawns.remove_edge(other_id, id);
            m_spawns.remove_vertex(id);
            ++culled;
        }
        if (culled)
            Msg("* XMS: world rules took %u object(s) of the original population out of the spawn", culled);
    }

    // ---- the player start: a module's Player Start places the actor ------------------
    // The actor spawns there on a new game - one level load, no teleport. The faction
    // start the new-game screen asks for is then dropped once (XmsWorld::ConsumeFactionJump).
    bool start_placed = false;
    auto apply_start = [&](const XMS::Module& m, const OpSection& op) -> bool
    {
        pcstr level_name = op.value("level");
        Fvector position;
        if (!level_name || !parse_fvector(op.value("position"), position))
        {
            Msg("! XMS: [%s] start %s: level and position are required", m.id.c_str(), op.name.c_str());
            return false;
        }
        if (!m_game_graph->header().level_exist(level_name))
        {
            Msg("! XMS: [%s] start %s: unknown level [%s]", m.id.c_str(), op.name.c_str(), level_name);
            return false;
        }
        if (start_placed)
        {
            Msg("! XMS: [%s] start %s: the player start is placed already - the first one stands", m.id.c_str(),
                op.name.c_str());
            XMS::AddConflict(XMS::ConflictKind::Other, "player start", "first module", m.id.c_str());
            return false;
        }
        CSE_ALifeCreatureActor* actor = nullptr;
        for (const auto& [vertex_id, vertex] : m_spawns.vertices())
            if ((actor = smart_cast<CSE_ALifeCreatureActor*>(&vertex->data()->object())) != nullptr)
                break;
        if (!actor)
        {
            Msg("! XMS: [%s] start %s: the spawn has no actor to place", m.id.c_str(), op.name.c_str());
            return false;
        }
        const GameGraph::_LEVEL_ID level_id = m_game_graph->header().level(level_name).id();
        const GameGraph::_GRAPH_ID game_vertex = nearest_game_vertex(*m_game_graph, level_id, position);
        if (game_vertex == GameGraph::_GRAPH_ID(-1) || !m_game_graph->vertex(game_vertex))
        {
            Msg("! XMS: [%s] start %s: no game vertex on level [%s]", m.id.c_str(), op.name.c_str(), level_name);
            return false;
        }
        actor->o_Position = position;
        Fvector direction;
        if (parse_fvector(op.value("direction"), direction))
            actor->o_Angle = direction;
        actor->o_torso.yaw = actor->o_Angle.y;
        actor->o_torso.pitch = actor->o_Angle.x;
        actor->o_torso.roll = 0.f;
        actor->m_tGraphID = game_vertex;
        // the nearest game vertex's cell is a hint: the actor's spawn validates its AI
        // location against the position itself (CGameObject::net_Spawn)
        actor->m_tNodeID = m_game_graph->vertex(game_vertex)->level_vertex_id();
        start_placed = true;
        XmsWorld::NoteStartPlaced(m.id.c_str(), level_name);
        Msg("* XMS: [%s] the player starts on %s at [%.1f, %.1f, %.1f]", m.id.c_str(), level_name, VPUSH(position));
        return true;
    };

    for (const XMS::Module& m : XMS::Modules())
    {
        // mode-gated modules contribute spawns only when their mode is active
        if (!XMS::ModuleApplies(m))
            continue;

        xr_vector<xr_string> files;
        string_path spawn_dir;
        xr_sprintf(spawn_dir, "%sspawn" DELIMITER, m.root.c_str());
        XMS::ListFiles(spawn_dir, "*.xspawn", files);
        if (files.empty())
            continue;

        // gather op sections preserving file order
        xr_vector<OpSection> ops;
        for (const xr_string& file : files)
        {
            xr_vector<XMS::IniRecord> records;
            XMS::ReadIniRecords(file.c_str(), records);
            for (XMS::IniRecord& record : records)
            {
                if (0 != strncmp(record.section.c_str(), "obj:", 4))
                    continue;
                const xr_string name = record.section.substr(4);
                if (ops.empty() || ops.back().name != name)
                {
                    OpSection section;
                    section.name = name;
                    ops.emplace_back(std::move(section));
                }
                ops.back().keys.emplace_back(std::move(record.key), std::move(record.value));
            }
        }

        u32 changed_in_place = 0, removed_in_place = 0;
        for (const OpSection& op : ops)
        {
            // per-op mode gate on top of the module-level one
            if (pcstr op_mode = op.value("mode"))
                if (!XMS::ModeActive(op_mode))
                    continue;
            pcstr op_kind = op.value("op");
            if (!op_kind)
                op_kind = "add";
            const bool is_base_target = 0 == strncmp(op.name.c_str(), "base:", 5);

            // ---- modify / remove of a base (or earlier-module) object ------
            if (is_base_target)
            {
                const xr_string target_key = op.name.substr(5);
                const auto found = base_by_key.find(target_key);
                if (found == base_by_key.end())
                {
                    Msg("! XMS: [%s] target not found: %s", m.id.c_str(), target_key.c_str());
                    ++failed;
                    continue;
                }
                SPAWN_GRAPH::CVertex* vertex = m_spawns.vertex(found->second);
                if (!vertex)
                {
                    // removed by an earlier module - the declared order wins
                    Msg("! XMS: [%s] target already removed: %s", m.id.c_str(), target_key.c_str());
                    XMS::AddConflict(XMS::ConflictKind::Other, target_key.c_str(),
                        (m.id + " (target missing)").c_str(), last_toucher[target_key].c_str());
                    ++failed;
                    continue;
                }

                const auto toucher = last_toucher.find(target_key);
                if (toucher != last_toucher.end())
                    XMS::AddConflict(XMS::ConflictKind::Other, ("spawn:" + target_key).c_str(),
                        toucher->second.c_str(), m.id.c_str());
                last_toucher[target_key] = m.id;

                if (0 == xr_strcmp(op_kind, "remove"))
                {
                    // strip incoming edges first so the graph stays coherent
                    for (const auto& [other_id, other_vertex] : m_spawns.vertices())
                    {
                        if (other_id == found->second)
                            continue;
                        if (m_spawns.edge(other_id, found->second))
                            m_spawns.remove_edge(other_id, found->second);
                    }
                    m_spawns.remove_vertex(found->second);
                    ++removed;
                    ++removed_in_place;
                    continue;
                }

                if (0 != xr_strcmp(op_kind, "modify"))
                {
                    Msg("! XMS: [%s] bad op '%s' for base target %s", m.id.c_str(), op_kind, target_key.c_str());
                    ++failed;
                    continue;
                }

                CSE_Abstract& object = vertex->data()->object();
                Fvector vec;
                if (parse_fvector(op.value("position"), vec))
                    object.o_Position = vec;
                if (parse_fvector(op.value("direction"), vec))
                    object.o_Angle = vec;
                if (pcstr visual = op.value("visual"))
                    if (CSE_Visual* visual_object = smart_cast<CSE_Visual*>(&object))
                        visual_object->set_visual(visual);
                if (pcstr profile = op.value("character_profile"))
                    if (CSE_ALifeTraderAbstract* trader = smart_cast<CSE_ALifeTraderAbstract*>(&object))
                        trader->set_character_profile(profile);
                if (pcstr custom = op.value("custom_data"))
                {
                    shared_str data;
                    if (resolve_custom_data(m, custom, data))
                        if (CSE_ALifeObject* alife_object = smart_cast<CSE_ALifeObject*>(&object))
                            alife_object->m_ini_string = data;
                }
                if (pcstr disabled = op.value("disabled"))
                    object.m_spawn_flags.set(CSE_Abstract::flSpawnEnabled, 0 != xr_strcmp(disabled, "true"));
                ++modified;
                ++changed_in_place;
                continue;
            }

            if (0 == xr_strcmp(op_kind, "start"))
            {
                if (apply_start(m, op))
                    ++modified;
                else
                    ++failed;
                continue;
            }

            // ---- add a module-owned object ---------------------------------
            if (0 != xr_strcmp(op_kind, "add"))
            {
                Msg("! XMS: [%s] op '%s' needs a base: target (%s)", m.id.c_str(), op_kind, op.name.c_str());
                ++failed;
                continue;
            }

            pcstr section = op.value("section");
            pcstr level_name = op.value("level");
            Fvector position;
            if (!section || !level_name || !parse_fvector(op.value("position"), position))
            {
                Msg("! XMS: [%s] add %s: section/level/position are required", m.id.c_str(), op.name.c_str());
                ++failed;
                continue;
            }
            if (!m_game_graph->header().level_exist(level_name))
            {
                Msg("! XMS: [%s] add %s: unknown level [%s]", m.id.c_str(), op.name.c_str(), level_name);
                ++failed;
                continue;
            }

            u32 range_base = 0;
            if (!XMS::SpawnRange(m.id.c_str(), m.budget_spawns, range_base))
            {
                ++failed;
                continue;
            }
            u32 spawn_id = 0;
            if (!XMS::SpawnLocalId(m.id.c_str(), op.name.c_str(), spawn_id))
            {
                ++failed;
                continue;
            }
            if (m_spawns.vertex(ALife::_SPAWN_ID(spawn_id)))
            {
                Msg("! XMS: [%s] add %s: spawn id %u already taken", m.id.c_str(), op.name.c_str(), spawn_id);
                ++failed;
                continue;
            }

            CSE_Abstract* abstract = F_entity_Create(section, true);
            CSE_ALifeObject* alife_object = abstract ? smart_cast<CSE_ALifeObject*>(abstract) : nullptr;
            if (!alife_object)
            {
                Msg("! XMS: [%s] add %s: section [%s] is not spawnable (no ALife entity)", m.id.c_str(),
                    op.name.c_str(), section);
                if (abstract)
                    F_entity_Destroy(abstract);
                ++failed;
                continue;
            }

            const GameGraph::_LEVEL_ID level_id = m_game_graph->header().level(level_name).id();
            GameGraph::_GRAPH_ID game_vertex = GameGraph::_GRAPH_ID(-1);
            if (pcstr explicit_vertex = op.value("game_vertex"))
                if (0 != xr_strcmp(explicit_vertex, "auto"))
                    game_vertex = GameGraph::_GRAPH_ID(atoi(explicit_vertex));
            if (game_vertex == GameGraph::_GRAPH_ID(-1))
                game_vertex = nearest_game_vertex(*m_game_graph, level_id, position);
            if (game_vertex == GameGraph::_GRAPH_ID(-1) || !m_game_graph->vertex(game_vertex))
            {
                Msg("! XMS: [%s] add %s: no game vertex on level [%s]", m.id.c_str(), op.name.c_str(), level_name);
                F_entity_Destroy(abstract);
                ++failed;
                continue;
            }

            // a name of any length: a module's text is no reason for the game to stop
            const xr_string full_name = m.id + "." + op.name;
            abstract->set_name_replace(full_name.c_str());
            abstract->o_Position = position;
            Fvector direction;
            if (parse_fvector(op.value("direction"), direction))
                abstract->o_Angle = direction;
            alife_object->m_tGraphID = GameGraph::_GRAPH_ID(game_vertex);
            alife_object->m_tNodeID = m_game_graph->vertex(game_vertex)->level_vertex_id();
            if (pcstr level_vertex = op.value("level_vertex"))
                alife_object->m_tNodeID = u32(atoll(level_vertex));
            abstract->m_tSpawnID = ALife::_SPAWN_ID(spawn_id);
            abstract->ID = 0xffff;
            abstract->ID_Parent = 0xffff;
            abstract->m_spawn_flags.set(CSE_Abstract::flSpawnEnabled, TRUE);

            // Overriding the visual on a generic section is the cheap way to place a
            // model: no generated config section per prop, and two modules dropping
            // different meshes stay independent ops.
            if (pcstr visual = op.value("visual"))
                if (CSE_Visual* visual_object = smart_cast<CSE_Visual*>(abstract))
                    visual_object->set_visual(visual);

            // A restrictor without its shape is a zone nothing can ever be inside: the
            // marker points at it correctly and walking in does nothing, because the
            // object's shape list is not part of the section.
            if (CSE_Shape* shape_object = smart_cast<CSE_Shape*>(abstract))
            {
                const int shape_count = op.value("shapes") ? atoi(op.value("shapes")) : 0;
                xr_vector<CShapeData::shape_def> shapes;
                for (int si = 0; si < shape_count; ++si)
                {
                    string64 key;
                    xr_sprintf(key, "shape%d", si);
                    pcstr text = op.value(key);
                    if (!text)
                        continue;
                    CShapeData::shape_def def{};
                    if (0 == strncmp(text, "sphere", 6))
                    {
                        def.type = CShapeData::cfSphere;
                        if (4 != scan(text + 6, " ,", def.data.sphere.P.x, " ,", def.data.sphere.P.y, " ,", def.data.sphere.P.z, " ,", def.data.sphere.R))
                            continue;
                    }
                    else if (0 == strncmp(text, "box", 3))
                    {
                        def.type = CShapeData::cfBox;
                        Fmatrix& b = def.data.box;
                        b.identity();
                        if (12 != scan(text + 3, " ,", b.i.x, " ,", b.i.y, " ,", b.i.z, " ,", b.j.x, " ,", b.j.y, " ,", b.j.z,
                " ,", b.k.x, " ,", b.k.y, " ,", b.k.z, " ,", b.c.x, " ,", b.c.y, " ,", b.c.z))
                            continue;
                    }
                    else
                        continue;
                    shapes.push_back(def);
                }
                if (!shapes.empty())
                    shape_object->assign_shapes(&shapes[0], u32(shapes.size()));
            }
            if (pcstr profile = op.value("character_profile"))
                if (CSE_ALifeTraderAbstract* trader = smart_cast<CSE_ALifeTraderAbstract*>(abstract))
                    trader->set_character_profile(profile);

            // the op's fixed_bones: without it a placed prop is a
            // free physics body and slides off the spot the author nailed it to
            if (pcstr fixed = op.value("fixed_bones"))
                if (CSE_ALifeObjectPhysic* physic = smart_cast<CSE_ALifeObjectPhysic*>(abstract))
                    physic->fixed_bones = fixed;

            // The description is what makes a smart cover an animpoint (sit, stand at a
            // table); the section alone leaves it empty and every NPC sent there idles.
            if (pcstr description = op.value("smart_cover"))
                if (CSE_SmartCover* cover = smart_cast<CSE_SmartCover*>(abstract))
                    cover->m_description = description;

            // A hanging lamp's light lives in its own fields, not in its section: without
            // them every lamp comes out white, 10 m, a spot along its local +Z.
            if (CSE_ALifeObjectHangingLamp* lamp = smart_cast<CSE_ALifeObjectHangingLamp*>(abstract))
                apply_lamp(op, *lamp);

            if (pcstr custom = op.value("custom_data"))
            {
                shared_str data;
                if (resolve_custom_data(m, custom, data))
                    alife_object->m_ini_string = data;
            }
            if (pcstr story = op.value("story_id"))
                alife_object->m_story_id = (u32(m.ns) << 16) | (u32(atoi(story)) & 0xFFFF);

            // A physic entity with no visual crashes the client inside net_Spawn:
            // Center() reads a null renderable. A broken module must cost an error
            // line, not the new game.
            if (smart_cast<CSE_ALifeObjectPhysic*>(abstract))
            {
                CSE_Visual* visual_check = smart_cast<CSE_Visual*>(abstract);
                pcstr v = visual_check ? visual_check->get_visual() : nullptr;
                if (!v || !*v)
                {
                    Msg("! XMS: [%s] add %s: section [%s] has no visual - skipped, it would crash at spawn",
                        m.id.c_str(), op.name.c_str(), section);
                    F_entity_Destroy(abstract);
                    ++failed;
                    continue;
                }
            }

            // A smart terrain is found by its name (the simulation's index, the configs that name it): a name
            // two modules give one stays with the first. Every module object is "<module>.<name>", so only
            // ids that run into each other at a dot can meet, and never a smart terrain of the game. What one
            // module brings twice is its own business, kept as it was.
            if (smart_cast<CSE_ALifeSmartZone*>(abstract))
            {
                if (base_smarts.empty())
                    for (const auto& [vertex_id, vertex] : m_spawns.vertices())
                        if (!added_by.count(vertex_id) && smart_cast<CSE_ALifeSmartZone*>(&vertex->data()->object()))
                            base_smarts.emplace(vertex->data()->object().name_replace(), "game");
                const auto [holder, fresh] = base_smarts.emplace(full_name, m.id);
                // one module's own smart terrains of one name (on two of its levels, say) all spawn, as they
                // always did: only the game's or another module's takes the name away
                if (!fresh && holder->second != m.id)
                {
                    const xr_string subject = xr_string("smart terrain ") + full_name;
                    const xr_string line = "smart terrain [" + full_name + "] of module [" + m.id +
                        "] is left out - " + (holder->second == "game" ? xr_string("the game") :
                        "module [" + holder->second + "]") + " has a smart terrain of that name, earlier in the load order";
                    name_taken(subject.c_str(), m.id.c_str(), holder->second.c_str(), line.c_str());
                    F_entity_Destroy(abstract);
                    ++failed;
                    continue;
                }
            }

            m_spawns.add_vertex(xr_new<CServerEntityWrapper>(abstract), ALife::_SPAWN_ID(spawn_id));
            added_by.emplace(ALife::_SPAWN_ID(spawn_id), &m);
            added_order.push_back(ALife::_SPAWN_ID(spawn_id));
            ++added;
        }
        // the game's own objects stay in .scop: what the module did to them is what the base game reads
        if (changed_in_place || removed_in_place)
            Msg("! XMS: [%s] changes %u and removes %u of the game's own objects in place - the saves keep those "
                "objects as the module left them, also for a game without it",
                m.id.c_str(), changed_in_place, removed_in_place);
    }

    // ---- story names: one name for the whole game ------------------------------------
    // The scripts register a story name once and refuse it to any later object, which is the one with the
    // higher id: the game's objects come first, the modules' by the order their id ranges were handed out.
    // Of a name a module object takes, the game's object or the module earlier in the load order keeps it;
    // the later one's custom data loses its [story_object], so no installation decides it otherwise.
    if (!added_order.empty())
    {
        xr_vector<std::pair<ALife::_SPAWN_ID, xr_string>> claims;
        for (const ALife::_SPAWN_ID id : added_order)
            if (const CSE_ALifeObject* object = smart_cast<CSE_ALifeObject*>(&m_spawns.vertex(id)->data()->object()))
            {
                bool in_custom = false;
                if (xr_string name = story_name(*object, in_custom); !name.empty())
                    claims.emplace_back(id, std::move(name));
            }
        if (!claims.empty())
        {
            xr_unordered_map<xr_string, xr_string> holder; // story name -> who has it, as the ledger says
            for (const auto& [vertex_id, vertex] : m_spawns.vertices())
            {
                if (added_by.count(vertex_id))
                    continue;
                const CSE_ALifeObject* object = smart_cast<CSE_ALifeObject*>(&vertex->data()->object());
                bool in_custom = false;
                if (const xr_string name = object ? story_name(*object, in_custom) : xr_string(); !name.empty())
                    holder.emplace(name, xr_string("game (") + object->name_replace() + ")");
            }
            for (const auto& [id, name] : claims)
            {
                CSE_ALifeObject* object = smart_cast<CSE_ALifeObject*>(&m_spawns.vertex(id)->data()->object());
                const XMS::Module& owner = *added_by[id];
                const xr_string who = owner.id + " (" + object->name_replace() + ")";
                const auto [held, fresh] = holder.emplace(name, who);
                if (fresh)
                    continue;
                bool in_custom = false;
                story_name(*object, in_custom);
                if (in_custom)
                    object->m_ini_string = XMS::Names::WithoutStorySection(object->m_ini_string.c_str()).c_str();
                const xr_string line = "story name [" + name + "] of " + who + " is taken by " + held->second +
                    (in_custom ? xr_string(" - the first keeps it") :
                                 xr_string(" - it comes from the section [") + object->s_name.c_str() +
                                     "], and the object registered first keeps it");
                name_taken(("story name " + name).c_str(), who.c_str(), held->second.c_str(), line.c_str());
            }
        }
    }

    if (added || modified || removed || failed || culled)
    {
        Msg("* XMS: spawn layers composed: +%u added, %u modified, %u removed, %u failed, %u culled by world rules",
            added, modified, removed, failed, culled);
        XMS::WriteReport();
    }
}
