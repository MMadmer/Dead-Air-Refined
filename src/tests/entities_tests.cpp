// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The packets of every class of server entity: what a save, all.spawn and a module's spawn layer hold of an object. Each
// class is made from settings of its own, its fields get values no two of which are alike, and the bytes are the golden.
#include "xrGame/StdAfx.h"

#include "xrGame/base/ai_space.h"
#include "xrGame/base/object_factory.h"
#include "xrGame/base/xrMessages.h"
#include "xrGame/alife/xrServer_Objects_ALife_All.h"
#include "xrGame/alife/xrServer_Objects_Alife_Smartcovers.h"

#include "check.h"

#include <format>
#include <map>

namespace
{
struct Factory : CObjectFactory
{
    static const OBJECT_ITEM_STORAGE& items() { return (object_factory().*&Factory::clsids)(); }
};

// Every key the constructors read, over all classes.
constexpr char settings[] = R"([script]
current_server_entity_version = 9
[story_ids]
[spawn_story_ids]
[monsters_common]
stay_after_death_time_interval = 600
[immunities]
burn_immunity = 1
shock_immunity = 1
strike_immunity = 1
wound_immunity = 1
radiation_immunity = 1
telepatic_immunity = 1
chemical_burn_immunity = 1
explosion_immunity = 1
fire_wound_immunity = 1
light_burn_immunity = 1
[entity]
$spawn = entity
visual = a_visual
inv_weight = 1.5
cost = 100
condition = 1
health_value = 1
food_value = 1
hit_power = 0.5
hit_type = burn
ammo_class = qa_ammo
scope_status = 2
silencer_status = 2
grenade_launcher_status = 2
ef_main_weapon_type = 1
ef_weapon_type = 1
slot = 2
ammo_limit = 90
ammo_mag_size = 30
box_size = 30
box_curr = 30
ef_detector_type = 1
ef_equipment_type = 1
money = 100
max_item_mass = 50
character_profile = a_profile
min_start_power = 0
max_start_power = 1
power_artefact_factor = 1
ef_anomaly_type = 1
ef_creature_type = 1
going_speed = 1
current_level_going_speed = 1
terrain = terrain
smart_terrain_choose_interval = 00:15:00
MaxHealthValue = 100
immunities_sect = immunities
retreat_threshold = 0.5
eye_range = 50
rank = 1
startup_animation = idle
fixed_bones = root
enter_min_enemy_distance = 5
exit_min_enemy_distance = 3
is_combat_cover = true
can_fire = true
[terrain]
0 = 255,255,255,255
)";

// Values one after another: no two fields of an entity hold the same one.
class Values
{
    int m_last{};

    void set(bool& x) { x = true; }
    void set(shared_str& x) { x = std::format("text_{}", ++m_last).c_str(); }
    void set(xr_string& x) { x = std::format("text_{}", ++m_last).c_str(); }
    void set(Fvector& x) { (*this)(x.x, x.y, x.z); }
    void set(Fquaternion& x) { (*this)(x.x, x.y, x.z, x.w); }
    void set(SRotation& x) { (*this)(x.yaw, x.pitch, x.roll); }
    void set(SPHNetState& x) { (*this)(x.linear_vel, x.angular_vel, x.force, x.torque, x.position, x.quaternion, x.enabled); }
    template <class T>
    void set(_flags<T>& x)
    {
        x.flags = T(++m_last);
    }
    template <class T>
    void set(xr_vector<T>& x)
    {
        x.resize(2);
        (*this)(x[0], x[1]);
    }
    template <class T>
        requires std::is_arithmetic_v<T>
    void set(T& x)
    {
        x = std::is_floating_point_v<T> ? T(++m_last * 0.25) : T(++m_last);
    }

public:
    template <class... Fields>
    void operator()(Fields&... fields)
    {
        (set(fields), ...);
    }
};

// Counts the texts that are no text at all.
struct Missing
{
    int count{};

    template <class... Fields>
    void operator()(Fields&... fields)
    {
        const auto look = [this](const auto& field)
        {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(field)>, shared_str>)
                count += !field;
        };
        (look(fields), ...);
    }
};

template <class T, class F>
void as(CSE_Abstract& e, F&& fill)
{
    if (T* t = dynamic_cast<T*>(&e))
        fill(*t);
}

template <class V>
void fill(CSE_Abstract& e, V& v)
{
    e.set_name_replace("a_name");
    v(e.s_RP, e.o_Position, e.o_Angle, e.RespawnTime, e.ID, e.ID_Phantom, e.m_tSpawnID, e.client_data);
    // (On the ground: an item in somebody's hands sends no movement.)
    e.ID_Parent = 0xffff;
    e.m_ini_string = "[a_section]\r\na_key = a_value\r\n";

    as<CSE_Visual>(e, [&](CSE_Visual& o) { v(o.visual_name, o.startup_animation); });
    as<CSE_Motion>(e, [&](CSE_Motion& o) { v(o.motion_name); });
    as<CSE_Shape>(e, [&](CSE_Shape& o) {
        o.shapes.resize(2);
        o.shapes[0].type = CShapeData::cfSphere;
        v(o.shapes[0].data.sphere.P, o.shapes[0].data.sphere.R);
        o.shapes[1].type = CShapeData::cfBox;
        Fmatrix& box = o.shapes[1].data.box;
        box.identity();
        v(box.i, box.j, box.k, box.c);
    });
    as<CSE_PHSkeleton>(e, [&](CSE_PHSkeleton& o) {
        o._flags.assign(CSE_PHSkeleton::flActive | CSE_PHSkeleton::flSavedData);
        v(o.source_id, o.saved_bones.bones_mask, o.saved_bones.root_bone);
        // (A position is written as a share of the bounds.)
        o.saved_bones.set_min_max({-100, -100, -100}, {100, 100, 100});
        v(o.saved_bones.bones);
    });
    as<CSE_Temporary>(e, [&](CSE_Temporary& o) { v(o.m_tNodeID); });

    as<CSE_ALifeGraphPoint>(e, [&](CSE_ALifeGraphPoint& o) {
        v(o.m_caConnectionLevelName, o.m_caConnectionPointName, o.m_tLocations[0], o.m_tLocations[1], o.m_tLocations[2], o.m_tLocations[3]);
    });
    as<CSE_ALifeObject>(e, [&](CSE_ALifeObject& o) {
        v(o.m_tGraphID, o.m_fDistance, o.m_bDirectControl, o.m_tNodeID, o.m_flags, o.m_story_id, o.m_spawn_story_id);
    });
    as<CSE_ALifeSpaceRestrictor>(e, [&](CSE_ALifeSpaceRestrictor& o) { v(o.m_space_restrictor_type); });
    as<CSE_ALifeLevelChanger>(e, [&](CSE_ALifeLevelChanger& o) {
        v(o.m_tNextGraphID, o.m_dwNextNodeID, o.m_tNextPosition, o.m_tAngles, o.m_caLevelToChange, o.m_caLevelPointToChange);
        o.m_bSilentMode = TRUE;
    });
    as<CSE_ALifeObjectPhysic>(e, [&](CSE_ALifeObjectPhysic& o) {
        o.m_u8NumItems = 1;
        v(o.type, o.mass, o.fixed_bones, o.State);
    });
    as<CSE_ALifeObjectHangingLamp>(e, [&](CSE_ALifeObjectHangingLamp& o) {
        v(o.flags, o.color, o.brightness, o.color_animator, o.light_texture, o.range, o.m_virtual_size, o.light_ambient_bone,
            o.light_main_bone, o.fixed_bones, o.spot_cone_angle, o.m_ambient_radius, o.m_ambient_power, o.m_ambient_texture,
            o.m_volumetric_quality, o.m_volumetric_intensity, o.m_volumetric_distance, o.glow_texture, o.glow_radius, o.m_health);
    });
    as<CSE_ALifeHelicopter>(e, [&](CSE_ALifeHelicopter& o) { v(o.engine_sound); });
    as<CSE_ALifeCar>(e, [&](CSE_ALifeCar& o) {
        o.door_states.resize(1);
        o.wheel_states.resize(1);
        v(o.door_states[0].open_state, o.door_states[0].health, o.wheel_states[0].health);
        // (More than 1 is read as per cent.)
        o.health = 0.625f;
    });
    as<CSE_ALifeObjectBreakable>(e, [&](CSE_ALifeObjectBreakable& o) { v(o.m_health); });
    as<CSE_ALifeObjectClimable>(e, [&](CSE_ALifeObjectClimable& o) { v(o.material); });
    as<CSE_ALifeStationaryMgun>(e, [&](CSE_ALifeStationaryMgun& o) { v(o.m_bWorking, o.m_destEnemyDir); });
    as<CSE_ALifeTeamBaseZone>(e, [&](CSE_ALifeTeamBaseZone& o) { v(o.m_team); });
    as<CSE_ALifeInventoryBox>(e, [&](CSE_ALifeInventoryBox& o) { v(o.m_can_take, o.m_closed, o.m_tip_text); });
    as<CSE_SmartCover>(e, [&](CSE_SmartCover& o) {
        v(o.m_description, o.m_hold_position_time, o.m_enter_min_enemy_distance, o.m_exit_min_enemy_distance);
        o.m_is_combat_cover = o.m_can_fire = TRUE;
    });

    as<CSE_ALifeInventoryItem>(e, [&](CSE_ALifeInventoryItem& o) {
        o.m_u8NumItems = 1;
        o.m_fCondition = 0.75f;
        v(o.m_upgrades, o.State);
    });
    as<CSE_ALifeItemTorch>(e, [&](CSE_ALifeItemTorch& o) { v(o.m_active, o.m_nightvision_active, o.m_attached); });
    as<CSE_ALifeItemAmmo>(e, [&](CSE_ALifeItemAmmo& o) { v(o.a_elapsed); });
    as<CSE_ALifeItemWeapon>(e, [&](CSE_ALifeItemWeapon& o) {
        v(o.wpn_flags, o.wpn_state, o.ammo_type, o.a_current, o.a_elapsed, o.m_condition_type, o.m_addon_flags, o.m_bZoom);
        o.a_elapsed_grenades.unpack_from_byte(0x43);
    });
    as<CSE_ALifeItemWeaponMagazined>(e, [&](CSE_ALifeItemWeaponMagazined& o) { v(o.m_u8CurFireMode); });
    as<CSE_ALifeItemWeaponMagazinedWGL>(e, [&](CSE_ALifeItemWeaponMagazinedWGL& o) { v(o.m_bGrenadeMode); });
    as<CSE_ALifeItemWeaponShotGun>(e, [&](CSE_ALifeItemWeaponShotGun& o) { v(o.m_AmmoIDs); });
    as<CSE_ALifeItemPDA>(e, [&](CSE_ALifeItemPDA& o) { v(o.m_original_owner, o.m_specific_character, o.m_info_portion); });
    as<CSE_ALifeItemDocument>(e, [&](CSE_ALifeItemDocument& o) { v(o.m_wDoc); });

    as<CSE_ALifeTraderAbstract>(e, [&](CSE_ALifeTraderAbstract& o) {
        v(o.m_dwMoney, o.m_SpecificCharacter, o.m_trader_flags, o.m_sCharacterProfile, o.m_community_index, o.m_rank, o.m_reputation,
            o.m_character_name, o.m_deadbody_can_take, o.m_deadbody_closed);
    });
    as<CSE_ALifeCustomZone>(e, [&](CSE_ALifeCustomZone& o) {
        v(o.m_maxPower, o.m_owner_id, o.m_enabled_time, o.m_disabled_time, o.m_start_time_shift);
    });
    as<CSE_ALifeAnomalousZone>(e, [&](CSE_ALifeAnomalousZone& o) {
        v(o.m_offline_interactive_radius, o.m_artefact_spawn_count, o.m_artefact_position_offset);
    });
    as<CSE_ALifeZoneVisual>(e, [&](CSE_ALifeZoneVisual& o) { v(o.attack_animation); });
    as<CSE_ALifeCreatureAbstract>(e, [&](CSE_ALifeCreatureAbstract& o) {
        float health;
        ALife::_OBJECT_ID killer;
        v(health, killer);
        o.set_health(health);
        o.set_killer_id(killer);
        v(o.s_team, o.s_squad, o.s_group, o.timestamp, o.flags, o.o_model, o.o_torso,
            o.m_dynamic_out_restrictions, o.m_dynamic_in_restrictions, o.m_game_death_time);
    });
    as<CSE_ALifeMonsterAbstract>(e, [&](CSE_ALifeMonsterAbstract& o) {
        v(o.m_out_space_restrictors, o.m_in_space_restrictors, o.m_smart_terrain_id, o.m_task_reached, o.m_tNextGraphID, o.m_tPrevGraphID,
            o.m_fDistanceFromPoint, o.m_fDistanceToPoint);
    });
    as<CSE_ALifeCreatureActor>(e, [&](CSE_ALifeCreatureActor& o) {
        o.m_u16NumItems = 1;
        o.m_BoneDataSize = 0;
        v(o.mstate, o.fRadiation, o.weapon, o.m_holderID, o.m_AliveState);
        o.accel.set(0.f, 0.f, 2.f);
        o.velocity.set(3.f, 0.f, 0.f);
    });
    as<CSE_ALifeMonsterRat>(e, [&](CSE_ALifeMonsterRat& o) {
        v(o.fEyeFov, o.fEyeRange, o.fMinSpeed, o.fMaxSpeed, o.fAttackSpeed, o.fMaxPursuitRadius, o.fMaxHomeRadius, o.fMoraleSuccessAttackQuant,
            o.fMoraleDeathQuant, o.fMoraleFearQuant, o.fMoraleRestoreQuant, o.u16MoraleRestoreTimeInterval, o.fMoraleMinValue,
            o.fMoraleMaxValue, o.fMoraleNormalValue, o.fHitPower, o.u16HitInterval, o.fAttackDistance, o.fAttackAngle, o.fAttackSuccessProbability);
    });
    as<CSE_ALifeMonsterZombie>(e, [&](CSE_ALifeMonsterZombie& o) {
        v(o.fEyeFov, o.fEyeRange, o.fMinSpeed, o.fMaxSpeed, o.fAttackSpeed, o.fMaxPursuitRadius, o.fMaxHomeRadius, o.fHitPower,
            o.u16HitInterval, o.fAttackDistance, o.fAttackAngle);
    });
    as<CSE_ALifeMonsterBase>(e, [&](CSE_ALifeMonsterBase& o) { v(o.m_spec_object_id); });
    as<CSE_ALifeHumanStalker>(e, [&](CSE_ALifeHumanStalker& o) { v(o.m_start_dialog); });
}

std::string bytes(const NET_Packet& packet)
{
    std::string text;
    for (u32 i = 0; i < packet.B.count; ++i)
        text += std::format("{:02x}", packet.B.data[i]);
    return text;
}

struct Entity
{
    ObjectFactory::ServerObjectBaseClass* made;
    CSE_Abstract* entity;

    Entity(const CObjectItemAbstract& item, const std::string& section)
        : made(item.server_object(section.c_str())), entity(made ? smart_cast<CSE_Abstract*>(made->init()) : nullptr)
    {
    }
    ~Entity() { delete_data(made); }

    std::string spawn() const
    {
        NET_Packet packet;
        entity->Spawn_Write(packet, FALSE);
        return bytes(packet);
    }
    std::string update() const
    {
        NET_Packet packet;
        packet.B.count = 0;
        entity->UPDATE_Write(packet);
        return bytes(packet);
    }
};

std::string class_name(const CObjectItemAbstract& item)
{
    string16 id;
    CLSID2TEXT(item.clsid(), id);
    std::string name = id;
    name.erase(name.find_last_not_of(' ') + 1);
    return name;
}

void start()
{
    static const bool started = [] {
        tests::make_evaluation_functions();
        tests::start_file_system();
        std::string text = settings;
        g_object_factory = xr_new<CObjectFactory>();
        for (const CObjectItemAbstract* item : Factory::items())
            text += std::format("[qa_{0}]:entity\nclass = {0}\n", class_name(*item));
        text += "[qa_of_a_file]:entity\nclass = SPACE_RS\ncustom_data = qa\\of_an_entity.ltx\n"
                "[qa_of_no_file]:entity\nclass = SPACE_RS\ncustom_data = qa\\nowhere.ltx\n";
        tests::set_settings(text);
        // (Its start sorts the classes of the factory anew.)
        ai();
        return true;
    }();
    (void)started;
}
} // namespace

TEST(entities, packets)
{
    start();
    std::map<std::string, std::string> lines, first;
    for (const CObjectItemAbstract* item : Factory::items())
    {
        const std::string name = class_name(*item);
        Log("the class", name.c_str());
        // (A person prefers one weapon to another by chance.)
        ::Random.seed(1);
        const Entity e(*item, "qa_" + name);
        if (!e.entity)
        {
            lines[name] = "no server entity";
            continue;
        }
        // (The section's name tells the classes apart; the bytes after it are the class's.)
        e.entity->s_name = "a_section";
        Values values;
        fill(*e.entity, values);
        // (Writing the spawn moves an item to where the entity is.)
        const std::string update = e.update();
        lines[name] = std::format("spawn {} update {}", e.spawn(), update);
    }
    std::string out;
    for (const auto& [name, line] : lines)
    {
        const auto [same, added] = first.emplace(line, name);
        out += std::format("{}\t{}\n", name, added ? line : "as " + same->second);
    }
    tests::golden_list("entities/packets.txt", out);
}

TEST(entities, every_item_keeps_the_condition_its_object_tells)
{
    start();
    int items = 0;
    for (const CObjectItemAbstract* item : Factory::items())
    {
        const std::string name = class_name(*item);
        const Entity e(*item, "qa_" + name);
        const auto* const thing = e.entity ? smart_cast<CSE_ALifeInventoryItem*>(e.entity) : nullptr;
        if (!thing)
            continue;
        keep_condition(*e.entity, 0.25f);
        CHECK(thing->m_fCondition == 0.25f, "%s: %g", name.c_str(), thing->m_fCondition);
        ++items;
    }
    CHECK(items > 5, "%d", items);
}

// A shotgun is told the kinds of its rounds and their number apart: the kinds of rounds that are gone go with them.
TEST(entities, a_shotgun_knows_no_more_kinds_than_it_has_rounds)
{
    start();
    int shotguns = 0;
    for (const CObjectItemAbstract* item : Factory::items())
    {
        const std::string name = class_name(*item);
        const Entity e(*item, "qa_" + name);
        auto* const shotgun = e.entity ? smart_cast<CSE_ALifeItemWeaponShotGun*>(e.entity) : nullptr;
        if (!shotgun)
            continue;
        ++shotguns;
        CSE_ALifeItemWeapon& weapon = *shotgun;
        weapon.set_ammo_elapsed(6);
        CHECK(shotgun->m_AmmoIDs.empty(), "%s", name.c_str());
        shotgun->m_AmmoIDs = {0, 1, 1, 0};
        weapon.set_ammo_elapsed(8);
        CHECK(shotgun->m_AmmoIDs.size() == 4 && weapon.get_ammo_elapsed() == 8, "%s", name.c_str());
        weapon.set_ammo_elapsed(2);
        CHECK(shotgun->m_AmmoIDs == xr_vector<u8>({0, 1}) && weapon.get_ammo_elapsed() == 2, "%s", name.c_str());
    }
    CHECK(shotguns, "no shotgun among the classes");
}

TEST(entities, a_text_nobody_gave_is_empty)
{
    start();
    for (const CObjectItemAbstract* item : Factory::items())
    {
        const std::string name = class_name(*item);
        const Entity e(*item, "qa_" + name);
        if (!e.entity)
            continue;
        Missing missing;
        missing(e.entity->s_name, e.entity->m_ini_string);
        CHECK(e.entity->name_replace(), "%s", name.c_str());
        fill(*e.entity, missing);
        CHECK(!missing.count, "%s: %d", name.c_str(), missing.count);
    }
}

TEST(entities, a_class_that_is_not_registered_makes_nothing)
{
    start();
    const CObjectFactory& factory = object_factory();
    for (size_t i = 0; i < Factory::items().size(); ++i)
        CHECK(factory.script_clsid(Factory::items()[i]->clsid()) == int(i));
    // Before every class, between two and after the last.
    for (const char* id : {" ", "QA_NONE", "~~~~~~~~"})
    {
        const CLASS_ID clsid = TEXT2CLSID(id);
        CHECK(factory.script_clsid(clsid) == -1, "%s", id);
        CHECK(!factory.client_object(clsid) && !factory.server_object(clsid, "qa_none", true), "%s", id);
    }
}

TEST(entities, custom_data_of_a_file)
{
    start();
    constexpr std::string_view text = "[logic]\nactive = nil\n";
    IWriter* file = FS.w_open("$game_config$", "qa\\of_an_entity.ltx");
    file->w(text.data(), text.size());
    FS.w_close(file);

    CSE_Abstract* entity = F_entity_Create("qa_of_a_file");
    CHECK(!xr_strcmp(entity->m_ini_string, text.data()));
    CHECK(entity->spawn_ini().line_exist("logic", "active"));
    F_entity_Destroy(entity);

    entity = F_entity_Create("qa_of_no_file");
    CHECK(!entity->m_ini_string.size());
    F_entity_Destroy(entity);
}

TEST(entities, a_packet_read_is_written_the_same)
{
    start();
    for (const CObjectItemAbstract* item : Factory::items())
    {
        const std::string name = class_name(*item);
        Log("the class", name.c_str());
        const Entity from(*item, "qa_" + name), to(*item, "qa_" + name);
        if (!from.entity)
            continue;
        Values values;
        fill(*from.entity, values);
        NET_Packet packet;
        from.entity->Spawn_Write(packet, FALSE);
        packet.r_pos = 0;
        CHECK(to.entity->Spawn_Read(packet), "%s", name.c_str());
        CHECK(to.spawn() == from.spawn(), "%s", name.c_str());
    }
}
