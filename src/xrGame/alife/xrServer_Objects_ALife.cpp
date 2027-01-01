////////////////////////////////////////////////////////////////////////////
//  Module      : xrServer_Objects_ALife.cpp
//  Created     : 19.09.2002
//  Modified    : 04.06.2003
//  Author      : Oles Shyshkovtsov, Alexander Maksimchuk, Victor Reutskiy and Dmitriy Iassenev
//  Description : Server objects for ALife simulator
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/xrServer_Objects_ALife.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "Common/object_broker.h"
#include "base/restriction_space.h"
#include "xrCore/xr_token.h"

#include "xrCore/Animation/Bone.hpp"
#include "xrCore/Tuning.h"

#include "xrEngine/Render.h"

#include "xrScriptEngine/script_engine.hpp"
#include "alife/alife_simulator.h"
#include "base/xrServer_Space.h"

namespace
{
// configs\engine\new_objects.ltx
struct NewLamp
{
    float range, brightness, health, size, ambient_range, ambient_power, cone, glow_size, air_quality, air_intensity,
        air_distance;
    std::array<s32, 4> colour;

    void Read(const Tuning::Section& in)
    {
        in(range, "range");
        in(colour, "colour", 0, 255);
        in(brightness, "brightness");
        in(health, "health");
        in(size, "size");
        in(ambient_range, "ambient_range");
        in(ambient_power, "ambient_power");
        in(cone, "cone");
        in(glow_size, "glow_size");
        in(air_quality, "air_quality");
        in(air_intensity, "air_intensity");
        in(air_distance, "air_distance");
    }
};
const Tuning::Table<NewLamp> g_new_lamp{"engine_new_lamp"};

struct NewThing
{
    float mass;

    void Read(const Tuning::Section& in)
    {
        in(mass, "mass");
    }
};
const Tuning::Table<NewThing> g_new_thing{"engine_new_thing"};

// configs\engine\resting_things.ltx
struct RestingThing
{
    u32 told_for;
    s32 told_one_in;

    void Read(const Tuning::Section& in)
    {
        in(told_for, "told_for");
        in(told_one_in, "told_one_in", 1);
    }
};
const Tuning::Table<RestingThing> g_resting_thing{"engine_resting_things"};
} // namespace

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeGraphPoint
////////////////////////////////////////////////////////////////////////////
CSE_ALifeGraphPoint::CSE_ALifeGraphPoint(LPCSTR caSection) : CSE_Abstract(caSection)
{
    m_tLocations[0] = 0;
    m_tLocations[1] = 0;
    m_tLocations[2] = 0;
    m_tLocations[3] = 0;
}

CSE_ALifeGraphPoint::~CSE_ALifeGraphPoint()
{
}

void CSE_ALifeGraphPoint::STATE_Read(NET_Packet& tNetPacket, u16 /*size*/)
{
    tNetPacket.r_stringZ(m_caConnectionPointName);
    if (m_wVersion < 33)
        tNetPacket.r_u32();
    else
        tNetPacket.r_stringZ(m_caConnectionLevelName);
    tNetPacket.r_u8(m_tLocations[0]);
    tNetPacket.r_u8(m_tLocations[1]);
    tNetPacket.r_u8(m_tLocations[2]);
    tNetPacket.r_u8(m_tLocations[3]);
};

void CSE_ALifeGraphPoint::STATE_Write(NET_Packet& tNetPacket)
{
    tNetPacket.w_stringZ(m_caConnectionPointName);
    tNetPacket.w_stringZ(m_caConnectionLevelName);
    tNetPacket.w_u8(m_tLocations[0]);
    tNetPacket.w_u8(m_tLocations[1]);
    tNetPacket.w_u8(m_tLocations[2]);
    tNetPacket.w_u8(m_tLocations[3]);
};
void CSE_ALifeGraphPoint::UPDATE_Read(NET_Packet& /*tNetPacket*/) {}
void CSE_ALifeGraphPoint::UPDATE_Write(NET_Packet& /*tNetPacket*/) {}

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeObject
////////////////////////////////////////////////////////////////////////////
CSE_ALifeObject::CSE_ALifeObject(LPCSTR caSection) : CSE_Abstract(caSection)
{
    m_bOnline = false;
    m_fDistance = 0.0f;
    ID = ALife::_OBJECT_ID(-1);
    m_tGraphID = GameGraph::_GRAPH_ID(-1);
    m_tSpawnID = ALife::_SPAWN_ID(-1);
    m_bDirectControl = true;
    m_bALifeControl = true;
    m_tNodeID = u32(-1);
    m_flags.one();
    m_story_id = INVALID_STORY_ID;
    m_spawn_story_id = INVALID_SPAWN_STORY_ID;
    m_alife_simulator = nullptr;
    m_flags.set(flOfflineNoMove, false);

    static const bool extraLog = strstr(Core.Params, "-extralog");
    if (extraLog)
        Msg("CSE_ALifeObject::CSE_ALifeObject %s", caSection);
}

CALifeSimulator& CSE_ALifeObject::alife() const
{
    VERIFY(m_alife_simulator);
    return (*m_alife_simulator);
}

Fvector CSE_ALifeObject::draw_level_position() const { return (Position()); }

CSE_ALifeObject::~CSE_ALifeObject()
{
}

bool CSE_ALifeObject::move_offline() const { return (!m_flags.test(flOfflineNoMove)); }
void CSE_ALifeObject::move_offline(bool value) { m_flags.set(flOfflineNoMove, !value ? TRUE : FALSE); }
bool CSE_ALifeObject::visible_for_map() const { return (!!m_flags.test(flVisibleForMap)); }
void CSE_ALifeObject::visible_for_map(bool value) { m_flags.set(flVisibleForMap, value ? TRUE : FALSE); }
void CSE_ALifeObject::STATE_Write(NET_Packet& tNetPacket)
{
    tNetPacket.w_u16(m_tGraphID);
    tNetPacket.w_float(m_fDistance);
    tNetPacket.w_u32(m_bDirectControl);
    tNetPacket.w_u32(m_tNodeID);
    tNetPacket.w_u32(m_flags.get());
    tNetPacket.w_stringZ(m_ini_string);
    tNetPacket.w_u32(m_story_id);
    tNetPacket.w_u32(m_spawn_story_id);
}

void CSE_ALifeObject::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    if (m_wVersion >= 1)
    {
        if (m_wVersion > 24)
        {
            if (m_wVersion < 83)
            {
                tNetPacket.r_float(); // m_spawn_probability);
            }
        }
        else
        {
            tNetPacket.r_u8();
        }
        if (m_wVersion < 83)
        {
            tNetPacket.r_u32();
        }
        if (m_wVersion < 4)
        {
            u16 wDummy;
            tNetPacket.r_u16(wDummy);
        }
        tNetPacket.r_u16(m_tGraphID);
        tNetPacket.r_float(m_fDistance);
    }
    if (m_wVersion >= 4)
    {
        u32 dwDummy;
        tNetPacket.r_u32(dwDummy);
        m_bDirectControl = !!dwDummy;
    }

    if (m_wVersion >= 8)
        tNetPacket.r_u32(m_tNodeID);

    if ((m_wVersion > 22) && (m_wVersion <= 79))
        tNetPacket.r_u16(m_tSpawnID);

    if ((m_wVersion > 23) && (m_wVersion < 84))
    {
        shared_str temp;
        tNetPacket.r_stringZ(temp); // m_spawn_control);
    }

    if (m_wVersion > 49)
    {
        tNetPacket.r_u32(m_flags.flags);
    }

    if (m_wVersion > 57)
    {
        if (m_ini_file)
            xr_delete(m_ini_file);
        tNetPacket.r_stringZ(m_ini_string);
    }

    if (m_wVersion > 61)
        tNetPacket.r_u32(m_story_id);

    if (m_wVersion > 111)
        tNetPacket.r_u32(m_spawn_story_id);
}

void CSE_ALifeObject::UPDATE_Write(NET_Packet& /*tNetPacket*/) {}
void CSE_ALifeObject::UPDATE_Read(NET_Packet& /*tNetPacket*/) {};

u32 CSE_ALifeObject::ef_equipment_type() const
{
    string16 temp;
    CLSID2TEXT(m_tClassID, temp);
    R_ASSERT3(false, "Invalid alife equipment type request, virtual function is not properly overloaded!", temp);
    return (u32(-1));
    //  return      (6);
}

u32 CSE_ALifeObject::ef_main_weapon_type() const
{
    string16 temp;
    CLSID2TEXT(m_tClassID, temp);
    R_ASSERT3(false, "Invalid alife main weapon type request, virtual function is not properly overloaded!", temp);
    return (u32(-1));
    //  return      (5);
}

u32 CSE_ALifeObject::ef_weapon_type() const
{
    return (0);
}

u32 CSE_ALifeObject::ef_detector_type() const
{
    string16 temp;
    CLSID2TEXT(m_tClassID, temp);
    R_ASSERT3(false, "Invalid alife detector type request, virtual function is not properly overloaded!", temp);
    return (u32(-1));
}

bool CSE_ALifeObject::used_ai_locations() const /* noexcept */
{ return !!m_flags.is(flUsedAI_Locations); }
bool CSE_ALifeObject::can_switch_online() const /* noexcept */
{ return match_configuration() && !!m_flags.is(flSwitchOnline); }
bool CSE_ALifeObject::can_switch_offline() const /* noexcept */
{ return !match_configuration() || !!m_flags.is(flSwitchOffline); }
bool CSE_ALifeObject::can_save() const /* noexcept */
{ return !!m_flags.is(flCanSave); }
bool CSE_ALifeObject::interactive() const /* noexcept */
{ return !!m_flags.is(flInteractive) && !!m_flags.is(flVisibleForAI) && !!m_flags.is(flUsefulForAI); }

void CSE_ALifeObject::use_ai_locations(bool value) { m_flags.set(flUsedAI_Locations, BOOL(value)); }
void CSE_ALifeObject::can_switch_online(bool value) /* noexcept */ { m_flags.set(flSwitchOnline, BOOL(value)); }
void CSE_ALifeObject::can_switch_offline(bool value) /* noexcept */ { m_flags.set(flSwitchOffline, BOOL(value)); }
void CSE_ALifeObject::interactive(bool value) /* noexcept */ { m_flags.set(flInteractive, BOOL(value)); }
////////////////////////////////////////////////////////////////////////////
// CSE_ALifeGroupAbstract
////////////////////////////////////////////////////////////////////////////
CSE_ALifeGroupAbstract::CSE_ALifeGroupAbstract(LPCSTR /*caSection*/)
{
    m_tpMembers.clear();
    m_bCreateSpawnPositions = true;
    m_wCount = 1;
    m_tNextBirthTime = 0;
}

CSE_Abstract* CSE_ALifeGroupAbstract::init() { return (base()); }
CSE_ALifeGroupAbstract::~CSE_ALifeGroupAbstract() {}
void CSE_ALifeGroupAbstract::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    u16 m_wVersion = base()->m_wVersion;
    u32 dwDummy;
    tNetPacket.r_u32(dwDummy);
    m_bCreateSpawnPositions = !!dwDummy;
    tNetPacket.r_u16(m_wCount);
    if (m_wVersion > 19)
        load_data(m_tpMembers, tNetPacket);
};

void CSE_ALifeGroupAbstract::STATE_Write(NET_Packet& tNetPacket)
{
    tNetPacket.w_u32(m_bCreateSpawnPositions);
    tNetPacket.w_u16(m_wCount);
    save_data(m_tpMembers, tNetPacket);
};

void CSE_ALifeGroupAbstract::UPDATE_Read(NET_Packet& tNetPacket)
{
    u32 dwDummy;
    tNetPacket.r_u32(dwDummy);
    m_bCreateSpawnPositions = !!dwDummy;
};

void CSE_ALifeGroupAbstract::UPDATE_Write(NET_Packet& tNetPacket) { tNetPacket.w_u32(m_bCreateSpawnPositions); };

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeDynamicObject
////////////////////////////////////////////////////////////////////////////

CSE_ALifeDynamicObject::CSE_ALifeDynamicObject(LPCSTR caSection) : CSE_ALifeObject(caSection)
{
    m_tTimeID = 0;
    m_switch_counter = u64(-1);
}

CSE_ALifeDynamicObject::~CSE_ALifeDynamicObject() {}
void CSE_ALifeDynamicObject::STATE_Write(NET_Packet& tNetPacket) { inherited::STATE_Write(tNetPacket); }
void CSE_ALifeDynamicObject::STATE_Read(NET_Packet& tNetPacket, u16 size) { inherited::STATE_Read(tNetPacket, size); }
void CSE_ALifeDynamicObject::UPDATE_Write(NET_Packet& tNetPacket) { inherited::UPDATE_Write(tNetPacket); };
void CSE_ALifeDynamicObject::UPDATE_Read(NET_Packet& tNetPacket) { inherited::UPDATE_Read(tNetPacket); };

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeDynamicObjectVisual
////////////////////////////////////////////////////////////////////////////
CSE_ALifeDynamicObjectVisual::CSE_ALifeDynamicObjectVisual(LPCSTR caSection)
    : CSE_ALifeDynamicObject(caSection), CSE_Visual()
{
    if (pSettings->line_exist(caSection, "visual"))
        set_visual(pSettings->r_string(caSection, "visual"));
}

CSE_ALifeDynamicObjectVisual::~CSE_ALifeDynamicObjectVisual() {}
CSE_Visual* CSE_ALifeDynamicObjectVisual::visual() { return (this); }
void CSE_ALifeDynamicObjectVisual::STATE_Write(NET_Packet& tNetPacket)
{
    inherited1::STATE_Write(tNetPacket);
    visual_write(tNetPacket);
}

void CSE_ALifeDynamicObjectVisual::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited1::STATE_Read(tNetPacket, size);
    if (m_wVersion > 31)
        visual_read(tNetPacket, m_wVersion);
}

void CSE_ALifeDynamicObjectVisual::UPDATE_Write(NET_Packet& tNetPacket) { inherited1::UPDATE_Write(tNetPacket); };
void CSE_ALifeDynamicObjectVisual::UPDATE_Read(NET_Packet& tNetPacket) { inherited1::UPDATE_Read(tNetPacket); };

////////////////////////////////////////////////////////////////////////////
// CSE_ALifePHSkeletonObject
////////////////////////////////////////////////////////////////////////////
CSE_ALifePHSkeletonObject::CSE_ALifePHSkeletonObject(LPCSTR caSection)
    : CSE_ALifeDynamicObjectVisual(caSection), CSE_PHSkeleton(caSection)
{
    m_flags.set(flUseSwitches, false);
    m_flags.set(flSwitchOffline, false);
}

CSE_ALifePHSkeletonObject::~CSE_ALifePHSkeletonObject() {}
void CSE_ALifePHSkeletonObject::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited1::STATE_Read(tNetPacket, size);
    if (m_wVersion >= 64)
        inherited2::STATE_Read(tNetPacket, size);
}

void CSE_ALifePHSkeletonObject::STATE_Write(NET_Packet& tNetPacket)
{
    inherited1::STATE_Write(tNetPacket);
    inherited2::STATE_Write(tNetPacket);
}

void CSE_ALifePHSkeletonObject::load(NET_Packet& tNetPacket)
{
    inherited1::load(tNetPacket);
    inherited2::load(tNetPacket);
}
void CSE_ALifePHSkeletonObject::UPDATE_Write(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Write(tNetPacket);
    inherited2::UPDATE_Write(tNetPacket);
};

void CSE_ALifePHSkeletonObject::UPDATE_Read(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Read(tNetPacket);
    inherited2::UPDATE_Read(tNetPacket);
};

bool CSE_ALifePHSkeletonObject::can_save() const /* noexcept */ { return CSE_PHSkeleton::need_save(); }
bool CSE_ALifePHSkeletonObject::used_ai_locations() const /* noexcept */ { return false; }

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeSpaceRestrictor
////////////////////////////////////////////////////////////////////////////
CSE_ALifeSpaceRestrictor::CSE_ALifeSpaceRestrictor(LPCSTR caSection) : CSE_ALifeDynamicObject(caSection)
{
    m_flags.set(flUseSwitches, false);
    m_space_restrictor_type = RestrictionSpace::eDefaultRestrictorTypeNone;
    m_flags.set(flUsedAI_Locations, false);
    m_spawn_flags.set(flSpawnDestroyOnSpawn, false);
    m_flags.set(flCheckForSeparator, true);
}

CSE_ALifeSpaceRestrictor::~CSE_ALifeSpaceRestrictor() {}
bool CSE_ALifeSpaceRestrictor::can_switch_offline() const /* noexcept */ { return false; }
bool CSE_ALifeSpaceRestrictor::used_ai_locations() const /* noexcept */ { return false; }
IServerEntityShape* CSE_ALifeSpaceRestrictor::shape() { return (this); }
void CSE_ALifeSpaceRestrictor::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited1::STATE_Read(tNetPacket, size);
    cform_read(tNetPacket);
    if (m_wVersion > 74)
        m_space_restrictor_type = tNetPacket.r_u8();
}

void CSE_ALifeSpaceRestrictor::STATE_Write(NET_Packet& tNetPacket)
{
    inherited1::STATE_Write(tNetPacket);
    cform_write(tNetPacket);
    tNetPacket.w_u8(m_space_restrictor_type);
}

void CSE_ALifeSpaceRestrictor::UPDATE_Read(NET_Packet& tNetPacket) { inherited1::UPDATE_Read(tNetPacket); }
void CSE_ALifeSpaceRestrictor::UPDATE_Write(NET_Packet& tNetPacket) { inherited1::UPDATE_Write(tNetPacket); }
const xr_token defaul_retrictor_types[] = {{"NOT A restrictor", RestrictionSpace::eRestrictorTypeNone},
{"NONE default restrictor", RestrictionSpace::eDefaultRestrictorTypeNone},
{"OUT default restrictor", RestrictionSpace::eDefaultRestrictorTypeOut},
{"IN default restrictor", RestrictionSpace::eDefaultRestrictorTypeIn}, {nullptr, 0}};

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeLevelChanger
////////////////////////////////////////////////////////////////////////////
CSE_ALifeLevelChanger::CSE_ALifeLevelChanger(LPCSTR caSection) : CSE_ALifeSpaceRestrictor(caSection)
{
    m_tNextGraphID = GameGraph::_GRAPH_ID(-1);
    m_dwNextNodeID = u32(-1);
    m_tNextPosition.set(0.f, 0.f, 0.f);
    m_tAngles.set(0.f, 0.f, 0.f);
    m_bSilentMode = FALSE;
}

CSE_ALifeLevelChanger::~CSE_ALifeLevelChanger()
{
}

void CSE_ALifeLevelChanger::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited::STATE_Read(tNetPacket, size);
    if (m_wVersion < 34)
    {
        tNetPacket.r_u32();
        tNetPacket.r_u32();
    }
    else
    {
        tNetPacket.r_u16(m_tNextGraphID);
        tNetPacket.r_u32(m_dwNextNodeID);
        tNetPacket.r_float(m_tNextPosition.x);
        tNetPacket.r_float(m_tNextPosition.y);
        tNetPacket.r_float(m_tNextPosition.z);
        if (m_wVersion <= 53)
            m_tAngles.set(0.f, tNetPacket.r_float(), 0.f);
        else
            tNetPacket.r_vec3(m_tAngles);
    }
    tNetPacket.r_stringZ(m_caLevelToChange);
    tNetPacket.r_stringZ(m_caLevelPointToChange);

    if (m_wVersion > 116)
        m_bSilentMode = !!tNetPacket.r_u8();
}

void CSE_ALifeLevelChanger::STATE_Write(NET_Packet& tNetPacket)
{
    inherited::STATE_Write(tNetPacket);
    tNetPacket.w_u16(m_tNextGraphID);
    tNetPacket.w_u32(m_dwNextNodeID);
    tNetPacket.w_float(m_tNextPosition.x);
    tNetPacket.w_float(m_tNextPosition.y);
    tNetPacket.w_float(m_tNextPosition.z);
    tNetPacket.w_vec3(m_tAngles);
    tNetPacket.w_stringZ(m_caLevelToChange);
    tNetPacket.w_stringZ(m_caLevelPointToChange);
    tNetPacket.w_u8(m_bSilentMode ? 1 : 0);
}

void CSE_ALifeLevelChanger::UPDATE_Read(NET_Packet& tNetPacket) { inherited::UPDATE_Read(tNetPacket); }
void CSE_ALifeLevelChanger::UPDATE_Write(NET_Packet& tNetPacket) { inherited::UPDATE_Write(tNetPacket); }

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeObjectPhysic
////////////////////////////////////////////////////////////////////////////
CSE_ALifeObjectPhysic::CSE_ALifeObjectPhysic(LPCSTR caSection)
    : CSE_ALifeDynamicObjectVisual(caSection), CSE_PHSkeleton(caSection), freezed(false)
{
    type = epotSkeleton;
    mass = g_new_thing->mass;

    if (pSettings->section_exist(caSection) && pSettings->line_exist(caSection, "visual"))
    {
        set_visual(pSettings->r_string(caSection, "visual"));

        if (pSettings->line_exist(caSection, "startup_animation"))
            startup_animation = pSettings->r_string(caSection, "startup_animation");
    }

    if (pSettings->line_exist(caSection, "fixed_bones"))
        fixed_bones = pSettings->r_string(caSection, "fixed_bones");

    m_flags.set(flUseSwitches, false);
    m_flags.set(flSwitchOffline, false);
    m_flags.set(flUsedAI_Locations, false);

    m_freeze_time = Device.dwTimeGlobal;
}

CSE_ALifeObjectPhysic::~CSE_ALifeObjectPhysic() {}
void CSE_ALifeObjectPhysic::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    if (m_wVersion >= 16)
    {
        inherited1::STATE_Read(tNetPacket, size);
        if (m_wVersion < 32)
            visual_read(tNetPacket, m_wVersion);
    }
    else if (m_wVersion >= 14)
    {
        CSE_ALifeObject::STATE_Read(tNetPacket, size);
        visual_read(tNetPacket, m_wVersion);
    }

    if (m_wVersion >= 64)
        inherited2::STATE_Read(tNetPacket, size);

    tNetPacket.r_u32(type);
    tNetPacket.r_float(mass);

    if (m_wVersion > 9)
        tNetPacket.r_stringZ(fixed_bones);

    if (m_wVersion < 65 && m_wVersion > 28)
        tNetPacket.r_stringZ(startup_animation);

    if (m_wVersion < 64)
    {
        if (m_wVersion > 39) // > 39
            tNetPacket.r_u8(_flags.flags);

        if (m_wVersion > 56)
            tNetPacket.r_u16(source_id);

        if (m_wVersion > 60 && _flags.test(flSavedData))
        {
            data_load(tNetPacket);
        }
    }
}

void CSE_ALifeObjectPhysic::STATE_Write(NET_Packet& tNetPacket)
{
    inherited1::STATE_Write(tNetPacket);
    inherited2::STATE_Write(tNetPacket);
    tNetPacket.w_u32(type);
    tNetPacket.w_float(mass);
    tNetPacket.w_stringZ(fixed_bones);
}

// if TRUE, then object sends update packet
BOOL CSE_ALifeObjectPhysic::Net_Relevant()
{
    if (!freezed)
    {
        return TRUE;
    }

    if (Device.dwTimeGlobal >= (m_freeze_time + g_resting_thing->told_for))
        return FALSE;
    if (!prev_freezed)
    {
        prev_freezed = true; // i.e. freezed
        return TRUE;
    }

    if (Random.randI(g_resting_thing->told_one_in))
        return FALSE;

    return TRUE;
}

void CSE_ALifeObjectPhysic::UPDATE_Read(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Read(tNetPacket);
    inherited2::UPDATE_Read(tNetPacket);

    if (tNetPacket.r_eof()) // backward compatibility
        return;

    //////////////////////////////////////////////////////////////////////////
    tNetPacket.r_u8(m_u8NumItems);
    if (!m_u8NumItems)
    {
        return;
    }

    const mask_num_items num_items = mask_num_items::of(m_u8NumItems);
    m_u8NumItems = num_items.num_items;

    R_ASSERT2(m_u8NumItems < (u8(1) << 5), make_string("%d", m_u8NumItems));

    {
        tNetPacket.r_vec3(State.force);
        tNetPacket.r_vec3(State.torque);

        tNetPacket.r_vec3(State.position);

        tNetPacket.r_float(State.quaternion.x);
        tNetPacket.r_float(State.quaternion.y);
        tNetPacket.r_float(State.quaternion.z);
        tNetPacket.r_float(State.quaternion.w);

        State.enabled = check_mask(num_items.mask, inventory_item_state_enabled);

        if (!check_mask(num_items.mask, inventory_item_angular_null))
        {
            tNetPacket.r_float(State.angular_vel.x);
            tNetPacket.r_float(State.angular_vel.y);
            tNetPacket.r_float(State.angular_vel.z);
        }
        else
            State.angular_vel.set(0.f, 0.f, 0.f);

        if (!check_mask(num_items.mask, inventory_item_linear_null))
        {
            tNetPacket.r_float(State.linear_vel.x);
            tNetPacket.r_float(State.linear_vel.y);
            tNetPacket.r_float(State.linear_vel.z);
        }
        else
            State.linear_vel.set(0.f, 0.f, 0.f);
    }
    prev_freezed = freezed;
    if (tNetPacket.r_eof()) // in case spawn + update
    {
        freezed = false;
        return;
    }
    if (tNetPacket.r_u8())
    {
        freezed = false;
    }
    else
    {
        if (!freezed)
            m_freeze_time = Device.dwTimeGlobal;
        freezed = true;
    }
}

void CSE_ALifeObjectPhysic::UPDATE_Write(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Write(tNetPacket);
    inherited2::UPDATE_Write(tNetPacket);
    //////////////////////////////////////////////////////////////////////////
    if (!m_u8NumItems)
    {
        tNetPacket.w_u8(0);
        return;
    }

    mask_num_items num_items;
    num_items.mask = 0;
    num_items.num_items = m_u8NumItems;

    R_ASSERT2(num_items.num_items < (u8(1) << 5), make_string("%d", num_items.num_items));

    if (State.enabled)
        num_items.mask |= inventory_item_state_enabled;
    if (fis_zero(State.angular_vel.square_magnitude()))
        num_items.mask |= inventory_item_angular_null;
    if (fis_zero(State.linear_vel.square_magnitude()))
        num_items.mask |= inventory_item_linear_null;
    // if (anim_use)                                     num_items.mask |= animated;

    tNetPacket.w_u8(num_items.common());

    {
        tNetPacket.w_vec3(State.force);
        tNetPacket.w_vec3(State.torque);

        tNetPacket.w_vec3(State.position);

        tNetPacket.w_float(State.quaternion.x);
        tNetPacket.w_float(State.quaternion.y);
        tNetPacket.w_float(State.quaternion.z);
        tNetPacket.w_float(State.quaternion.w);

        if (!check_mask(num_items.mask, inventory_item_angular_null))
        {
            tNetPacket.w_float(State.angular_vel.x);
            tNetPacket.w_float(State.angular_vel.y);
            tNetPacket.w_float(State.angular_vel.z);
        }

        if (!check_mask(num_items.mask, inventory_item_linear_null))
        {
            tNetPacket.w_float(State.linear_vel.x);
            tNetPacket.w_float(State.linear_vel.y);
            tNetPacket.w_float(State.linear_vel.z);
        }
    }
    tNetPacket.w_u8(1); // not freezed - doesn't mean anything..
}

void CSE_ALifeObjectPhysic::load(NET_Packet& tNetPacket)
{
    inherited1::load(tNetPacket);
    inherited2::load(tNetPacket);
}

xr_token po_types[] = {
{"Box", epotBox}, {"Fixed chain", epotFixedChain}, {"Free chain", epotFreeChain}, {"Skeleton", epotSkeleton}, {nullptr, 0}};

bool CSE_ALifeObjectPhysic::used_ai_locations() const /* noexcept */ { return false; }
bool CSE_ALifeObjectPhysic::can_save() const /* noexcept */ { return CSE_PHSkeleton::need_save(); }
////////////////////////////////////////////////////////////////////////////
// CSE_ALifeObjectHangingLamp
////////////////////////////////////////////////////////////////////////////
CSE_ALifeObjectHangingLamp::CSE_ALifeObjectHangingLamp(LPCSTR caSection)
    : CSE_ALifeDynamicObjectVisual(caSection), CSE_PHSkeleton(caSection)
{
    flags.assign(flTypeSpot | flR1 | flR2);

    const NewLamp& fresh = *g_new_lamp;
    range = fresh.range;
    color = color_rgba(fresh.colour[0], fresh.colour[1], fresh.colour[2], fresh.colour[3]);
    brightness = fresh.brightness;
    m_health = fresh.health;
    m_flags.set(flUseSwitches, false);
    m_flags.set(flSwitchOffline, false);

    m_virtual_size = fresh.size;
    m_ambient_radius = fresh.ambient_range;
    m_ambient_power = fresh.ambient_power;
    spot_cone_angle = deg2rad(fresh.cone);
    glow_radius = fresh.glow_size;
    m_volumetric_quality = fresh.air_quality;
    m_volumetric_intensity = fresh.air_intensity;
    m_volumetric_distance = fresh.air_distance;
}

CSE_ALifeObjectHangingLamp::~CSE_ALifeObjectHangingLamp() {}
void CSE_ALifeObjectHangingLamp::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    if (m_wVersion > 20)
        inherited1::STATE_Read(tNetPacket, size);
    if (m_wVersion >= 69)
        inherited2::STATE_Read(tNetPacket, size);
    if (m_wVersion < 32)
        visual_read(tNetPacket, m_wVersion);

    if (m_wVersion < 49)
    {
        shared_str s_tmp;
        float f_tmp;
        // model
        tNetPacket.r_u32(color);
        tNetPacket.r_stringZ(color_animator);
        tNetPacket.r_stringZ(s_tmp);
        tNetPacket.r_stringZ(s_tmp);
        tNetPacket.r_float(range);
        tNetPacket.r_angle8(f_tmp);
        if (m_wVersion > 10)
            tNetPacket.r_float(brightness);
        if (m_wVersion > 11)
            tNetPacket.r_u16(flags.flags);
        if (m_wVersion > 12)
            tNetPacket.r_float(f_tmp);
        if (m_wVersion > 17)
            tNetPacket.r_stringZ(startup_animation);

        if (m_wVersion > 42)
        {
            tNetPacket.r_stringZ(s_tmp);
            tNetPacket.r_float(f_tmp);
        }

        if (m_wVersion > 43)
        {
            tNetPacket.r_stringZ(fixed_bones);
        }

        if (m_wVersion > 44)
        {
            tNetPacket.r_float(m_health);
        }
    }
    else
    {
        // model
        tNetPacket.r_u32(color);
        tNetPacket.r_float(brightness);
        tNetPacket.r_stringZ(color_animator);
        tNetPacket.r_float(range);
        tNetPacket.r_u16(flags.flags);
        tNetPacket.r_stringZ(startup_animation);
        tNetPacket.r_stringZ(fixed_bones);
        tNetPacket.r_float(m_health);
    }
    if (m_wVersion > 55)
    {
        tNetPacket.r_float(m_virtual_size);
        tNetPacket.r_float(m_ambient_radius);
        tNetPacket.r_float(m_ambient_power);
        tNetPacket.r_stringZ(m_ambient_texture);
        tNetPacket.r_stringZ(light_texture);
        tNetPacket.r_stringZ(light_main_bone);
        tNetPacket.r_float(spot_cone_angle);
        tNetPacket.r_stringZ(glow_texture);
        tNetPacket.r_float(glow_radius);
    }
    if (m_wVersion > 96)
    {
        tNetPacket.r_stringZ(light_ambient_bone);
    }
    else
    {
        light_ambient_bone = light_main_bone;
    }

    if (m_wVersion > 118)
    {
        tNetPacket.r_float(m_volumetric_quality);
        tNetPacket.r_float(m_volumetric_intensity);
        tNetPacket.r_float(m_volumetric_distance);
    }
}

void CSE_ALifeObjectHangingLamp::STATE_Write(NET_Packet& tNetPacket)
{
    inherited1::STATE_Write(tNetPacket);
    inherited2::STATE_Write(tNetPacket);

    // model
    tNetPacket.w_u32(color);
    tNetPacket.w_float(brightness);
    tNetPacket.w_stringZ(color_animator);
    tNetPacket.w_float(range);
    tNetPacket.w_u16(flags.flags);
    tNetPacket.w_stringZ(startup_animation);
    tNetPacket.w_stringZ(fixed_bones);
    tNetPacket.w_float(m_health);
    tNetPacket.w_float(m_virtual_size);
    tNetPacket.w_float(m_ambient_radius);
    tNetPacket.w_float(m_ambient_power);
    tNetPacket.w_stringZ(m_ambient_texture);

    tNetPacket.w_stringZ(light_texture);
    tNetPacket.w_stringZ(light_main_bone);
    tNetPacket.w_float(spot_cone_angle);
    tNetPacket.w_stringZ(glow_texture);
    tNetPacket.w_float(glow_radius);

    tNetPacket.w_stringZ(light_ambient_bone);

    tNetPacket.w_float(m_volumetric_quality);
    tNetPacket.w_float(m_volumetric_intensity);
    tNetPacket.w_float(m_volumetric_distance);
}

void CSE_ALifeObjectHangingLamp::UPDATE_Read(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Read(tNetPacket);
    inherited2::UPDATE_Read(tNetPacket);
}

void CSE_ALifeObjectHangingLamp::UPDATE_Write(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Write(tNetPacket);
    inherited2::UPDATE_Write(tNetPacket);
}

void CSE_ALifeObjectHangingLamp::load(NET_Packet& tNetPacket)
{
    inherited1::load(tNetPacket);
    inherited2::load(tNetPacket);
}

bool CSE_ALifeObjectHangingLamp::used_ai_locations() const /* noexcept */ { return false; }
bool CSE_ALifeObjectHangingLamp::validate()
{
    if (flags.test(flR1) || flags.test(flR2))
        return (true);

    Msg("! Render type is not set properly!");
    return (false);
}

bool CSE_ALifeObjectHangingLamp::match_configuration() const /* noexcept */
{
    R_ASSERT3(flags.test(flR1) || flags.test(flR2), "no renderer type set for hanging-lamp ", name_replace());
    return flags.test(flR2);
}

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeObjectSearchlight
////////////////////////////////////////////////////////////////////////////

CSE_ALifeObjectProjector::CSE_ALifeObjectProjector(LPCSTR caSection) : CSE_ALifeDynamicObjectVisual(caSection)
{
    m_flags.set(flUseSwitches, false);
    m_flags.set(flSwitchOffline, false);
}

CSE_ALifeObjectProjector::~CSE_ALifeObjectProjector() {}
void CSE_ALifeObjectProjector::STATE_Read(NET_Packet& tNetPacket, u16 size) { inherited::STATE_Read(tNetPacket, size); }
void CSE_ALifeObjectProjector::STATE_Write(NET_Packet& tNetPacket) { inherited::STATE_Write(tNetPacket); }
void CSE_ALifeObjectProjector::UPDATE_Read(NET_Packet& tNetPacket) { inherited::UPDATE_Read(tNetPacket); }
void CSE_ALifeObjectProjector::UPDATE_Write(NET_Packet& tNetPacket) { inherited::UPDATE_Write(tNetPacket); }

bool CSE_ALifeObjectProjector::used_ai_locations() const /* noexcept */ { return false; }
////////////////////////////////////////////////////////////////////////////
// CSE_ALifeSchedulable
////////////////////////////////////////////////////////////////////////////

CSE_ALifeSchedulable::CSE_ALifeSchedulable(LPCSTR caSection)
{
    m_schedule_counter = u64(-1);
}

CSE_ALifeSchedulable::~CSE_ALifeSchedulable() {}
bool CSE_ALifeSchedulable::need_update(CSE_ALifeDynamicObject* object)
{
    return (!object ||
    (object->m_bDirectControl && /**object->interactive() && **/ object->used_ai_locations() && !object->m_bOnline));
}

CSE_Abstract* CSE_ALifeSchedulable::init() { return (base()); }
u32 CSE_ALifeSchedulable::ef_creature_type() const
{
    string16 temp;
    CLSID2TEXT(base()->m_tClassID, temp);
    R_ASSERT3(false, "Invalid alife creature type request, virtual function is not properly overloaded!", temp);
    return (u32(-1));
}

u32 CSE_ALifeSchedulable::ef_anomaly_type() const
{
    string16 temp;
    CLSID2TEXT(base()->m_tClassID, temp);
    R_ASSERT3(false, "Invalid alife anomaly type request, virtual function is not properly overloaded!", temp);
    return (u32(-1));
}

u32 CSE_ALifeSchedulable::ef_weapon_type() const
{
    string16 temp;
    CLSID2TEXT(base()->m_tClassID, temp);
    R_ASSERT3(false, "Invalid alife weapon type request, virtual function is not properly overloaded!", temp);
    return (u32(-1));
}

u32 CSE_ALifeSchedulable::ef_detector_type() const
{
    string16 temp;
    CLSID2TEXT(base()->m_tClassID, temp);
    R_ASSERT3(false, "Invalid alife detector type request, virtual function is not properly overloaded!", temp);
    return (u32(-1));
}

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeHelicopter
////////////////////////////////////////////////////////////////////////////

CSE_ALifeHelicopter::CSE_ALifeHelicopter(LPCSTR caSection)
    : CSE_ALifeDynamicObjectVisual(caSection), CSE_Motion(), CSE_PHSkeleton(caSection)
{
    m_flags.set(flUseSwitches, false);
    m_flags.set(flSwitchOffline, false);
    m_flags.set(flInteractive, false);
}

CSE_ALifeHelicopter::~CSE_ALifeHelicopter() {}
CSE_Motion* CSE_ALifeHelicopter::motion() { return (this); }
void CSE_ALifeHelicopter::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited1::STATE_Read(tNetPacket, size);
    CSE_Motion::motion_read(tNetPacket);
    if (m_wVersion >= 69)
        inherited3::STATE_Read(tNetPacket, size);
    tNetPacket.r_stringZ(startup_animation);
    tNetPacket.r_stringZ(engine_sound);
}

void CSE_ALifeHelicopter::STATE_Write(NET_Packet& tNetPacket)
{
    inherited1::STATE_Write(tNetPacket);
    CSE_Motion::motion_write(tNetPacket);
    inherited3::STATE_Write(tNetPacket);
    tNetPacket.w_stringZ(startup_animation);
    tNetPacket.w_stringZ(engine_sound);
}

void CSE_ALifeHelicopter::UPDATE_Read(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Read(tNetPacket);
    inherited3::UPDATE_Read(tNetPacket);
}

void CSE_ALifeHelicopter::UPDATE_Write(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Write(tNetPacket);
    inherited3::UPDATE_Write(tNetPacket);
}

void CSE_ALifeHelicopter::load(NET_Packet& tNetPacket)
{
    inherited1::load(tNetPacket);
    inherited3::load(tNetPacket);
}
bool CSE_ALifeHelicopter::can_save() const /* noexcept */ { return CSE_PHSkeleton::need_save(); }

bool CSE_ALifeHelicopter::used_ai_locations() const /* noexcept */ { return false; }
////////////////////////////////////////////////////////////////////////////
// CSE_ALifeCar
////////////////////////////////////////////////////////////////////////////
CSE_ALifeCar::CSE_ALifeCar(LPCSTR caSection) : CSE_ALifeDynamicObjectVisual(caSection), CSE_PHSkeleton(caSection)
{
    if (pSettings->section_exist(caSection) && pSettings->line_exist(caSection, "visual"))
        set_visual(pSettings->r_string(caSection, "visual"));
    m_flags.set(flUseSwitches, false);
    m_flags.set(flSwitchOffline, false);
    health = 1.0f;
}

CSE_ALifeCar::~CSE_ALifeCar() {}
void CSE_ALifeCar::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited1::STATE_Read(tNetPacket, size);

    if (m_wVersion > 65)
        inherited2::STATE_Read(tNetPacket, size);
    if ((m_wVersion > 52) && (m_wVersion < 55))
        tNetPacket.r_float();
    if (m_wVersion > 92)
        health = tNetPacket.r_float();
    if (health > 1.0f)
        health /= 100.0f;
}

void CSE_ALifeCar::STATE_Write(NET_Packet& tNetPacket)
{
    inherited1::STATE_Write(tNetPacket);
    inherited2::STATE_Write(tNetPacket);
    tNetPacket.w_float(health);
}

void CSE_ALifeCar::UPDATE_Read(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Read(tNetPacket);
    inherited2::UPDATE_Read(tNetPacket);
}

void CSE_ALifeCar::UPDATE_Write(NET_Packet& tNetPacket)
{
    inherited1::UPDATE_Write(tNetPacket);
    inherited2::UPDATE_Write(tNetPacket);
}

bool CSE_ALifeCar::used_ai_locations() const /* noexcept */ { return false; }
bool CSE_ALifeCar::can_save() const /* noexcept */ { return CSE_PHSkeleton::need_save(); }
void CSE_ALifeCar::load(NET_Packet& tNetPacket)
{
    inherited1::load(tNetPacket);
    inherited2::load(tNetPacket);
}

void CSE_ALifeCar::data_load(NET_Packet& tNetPacket)
{
    inherited2::data_load(tNetPacket);

    tNetPacket.r_vec3(o_Position);
    tNetPacket.r_vec3(o_Angle);
    door_states.clear();
    u16 doors_number = tNetPacket.r_u16();
    for (u16 i = 0; i < doors_number; ++i)
    {
        SDoorState ds;
        ds.read(tNetPacket);
        door_states.push_back(ds);
    }

    wheel_states.clear();
    u16 wheels_number = tNetPacket.r_u16();
    for (u16 i = 0; i < wheels_number; ++i)
    {
        SWheelState ws;
        ws.read(tNetPacket);
        wheel_states.push_back(ws);
    }
    health = tNetPacket.r_float();
}
void CSE_ALifeCar::data_save(NET_Packet& tNetPacket)
{
    inherited2::data_save(tNetPacket);
    tNetPacket.w_vec3(o_Position);
    tNetPacket.w_vec3(o_Angle);
    {
        tNetPacket.w_u16(u16(door_states.size()));
        xr_vector<SDoorState>::iterator i = door_states.begin(), e = door_states.end();
        for (; e != i; ++i)
        {
            i->write(tNetPacket);
        }
    }
    {
        tNetPacket.w_u16(u16(wheel_states.size()));
        xr_vector<SWheelState>::iterator i = wheel_states.begin(), e = wheel_states.end();
        for (; e != i; ++i)
        {
            i->write(tNetPacket);
        }
    }
    tNetPacket.w_float(health);
}
void CSE_ALifeCar::SDoorState::read(NET_Packet& P)
{
    open_state = P.r_u8();
    health = P.r_float();
}
void CSE_ALifeCar::SDoorState::write(NET_Packet& P)
{
    P.w_u8(open_state);
    P.w_float(health);
}

void CSE_ALifeCar::SWheelState::read(NET_Packet& P) { health = P.r_float(); }
void CSE_ALifeCar::SWheelState::write(NET_Packet& P) { P.w_float(health); }

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeObjectBreakable
////////////////////////////////////////////////////////////////////////////
CSE_ALifeObjectBreakable::CSE_ALifeObjectBreakable(LPCSTR caSection) : CSE_ALifeDynamicObjectVisual(caSection)
{
    m_health = 1.f;
    m_flags.set(flUseSwitches, false);
    m_flags.set(flSwitchOffline, false);
}

CSE_ALifeObjectBreakable::~CSE_ALifeObjectBreakable() {}
void CSE_ALifeObjectBreakable::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited::STATE_Read(tNetPacket, size);
    tNetPacket.r_float(m_health);
}

void CSE_ALifeObjectBreakable::STATE_Write(NET_Packet& tNetPacket)
{
    inherited::STATE_Write(tNetPacket);
    tNetPacket.w_float(m_health);
}

void CSE_ALifeObjectBreakable::UPDATE_Read(NET_Packet& tNetPacket) { inherited::UPDATE_Read(tNetPacket); }
void CSE_ALifeObjectBreakable::UPDATE_Write(NET_Packet& tNetPacket) { inherited::UPDATE_Write(tNetPacket); }

bool CSE_ALifeObjectBreakable::used_ai_locations() const /* noexcept */ { return false; }
bool CSE_ALifeObjectBreakable::can_switch_offline() const /* noexcept */ { return false; }
////////////////////////////////////////////////////////////////////////////
// CSE_ALifeObjectClimable
////////////////////////////////////////////////////////////////////////////
CSE_ALifeObjectClimable::CSE_ALifeObjectClimable(LPCSTR caSection) : CSE_Shape(), CSE_ALifeDynamicObject(caSection)
{
    material = "materials" DELIMITER "fake_ladders";
}

CSE_ALifeObjectClimable::~CSE_ALifeObjectClimable() {}
IServerEntityShape* CSE_ALifeObjectClimable::shape() { return (this); }
void CSE_ALifeObjectClimable::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    if (m_wVersion == 99)
        CSE_ALifeObject::STATE_Read(tNetPacket, size);
    if (m_wVersion > 99)
        inherited2::STATE_Read(tNetPacket, size);
    cform_read(tNetPacket);
    if (m_wVersion > 126)
        tNetPacket.r_stringZ(material);
}

void CSE_ALifeObjectClimable::STATE_Write(NET_Packet& tNetPacket)
{
    inherited2::STATE_Write(tNetPacket);
    cform_write(tNetPacket);
    tNetPacket.w_stringZ(material);
}

void CSE_ALifeObjectClimable::UPDATE_Read(NET_Packet& /*tNetPacket*/)
{
}

void CSE_ALifeObjectClimable::UPDATE_Write(NET_Packet& /*tNetPacket*/)
{
}

bool CSE_ALifeObjectClimable::used_ai_locations() const /* noexcept */ { return false; }
bool CSE_ALifeObjectClimable::can_switch_offline() const /* noexcept */ { return false; }
////////////////////////////////////////////////////////////////////////////
// CSE_ALifeMountedWeapon
////////////////////////////////////////////////////////////////////////////
CSE_ALifeMountedWeapon::CSE_ALifeMountedWeapon(LPCSTR caSection) : CSE_ALifeDynamicObjectVisual(caSection) {}
CSE_ALifeMountedWeapon::~CSE_ALifeMountedWeapon() {}
void CSE_ALifeMountedWeapon::STATE_Read(NET_Packet& tNetPacket, u16 size) { inherited::STATE_Read(tNetPacket, size); }
void CSE_ALifeMountedWeapon::STATE_Write(NET_Packet& tNetPacket) { inherited::STATE_Write(tNetPacket); }
void CSE_ALifeMountedWeapon::UPDATE_Read(NET_Packet& tNetPacket) { inherited::UPDATE_Read(tNetPacket); }
void CSE_ALifeMountedWeapon::UPDATE_Write(NET_Packet& tNetPacket) { inherited::UPDATE_Write(tNetPacket); }

CSE_ALifeStationaryMgun::CSE_ALifeStationaryMgun(LPCSTR caSection) : CSE_ALifeDynamicObjectVisual(caSection) {}
CSE_ALifeStationaryMgun::~CSE_ALifeStationaryMgun() {}
void CSE_ALifeStationaryMgun::UPDATE_Read(NET_Packet& tNetPacket)
{
    inherited::UPDATE_Read(tNetPacket);
    m_bWorking = !!tNetPacket.r_u8();
    load_data(m_destEnemyDir, tNetPacket);
}

void CSE_ALifeStationaryMgun::UPDATE_Write(NET_Packet& tNetPacket)
{
    inherited::UPDATE_Write(tNetPacket);
    tNetPacket.w_u8(m_bWorking ? 1 : 0);
    save_data(m_destEnemyDir, tNetPacket);
}

void CSE_ALifeStationaryMgun::STATE_Read(NET_Packet& tNetPacket, u16 size) { inherited::STATE_Read(tNetPacket, size); }
void CSE_ALifeStationaryMgun::STATE_Write(NET_Packet& tNetPacket) { inherited::STATE_Write(tNetPacket); }

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeTeamBaseZone
////////////////////////////////////////////////////////////////////////////
CSE_ALifeTeamBaseZone::CSE_ALifeTeamBaseZone(LPCSTR caSection) : CSE_ALifeSpaceRestrictor(caSection) { m_team = 0; }
CSE_ALifeTeamBaseZone::~CSE_ALifeTeamBaseZone() {}
void CSE_ALifeTeamBaseZone::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited::STATE_Read(tNetPacket, size);
    tNetPacket.r_u8(m_team);
}

void CSE_ALifeTeamBaseZone::STATE_Write(NET_Packet& tNetPacket)
{
    inherited::STATE_Write(tNetPacket);
    tNetPacket.w_u8(m_team);
}

void CSE_ALifeTeamBaseZone::UPDATE_Read(NET_Packet& tNetPacket) { inherited::UPDATE_Read(tNetPacket); }
void CSE_ALifeTeamBaseZone::UPDATE_Write(NET_Packet& tNetPacket) { inherited::UPDATE_Write(tNetPacket); }

////////////////////////////////////////////////////////////////////////////
// CSE_ALifeSmartZone
////////////////////////////////////////////////////////////////////////////

CSE_ALifeSmartZone::CSE_ALifeSmartZone(LPCSTR caSection)
    : CSE_ALifeSpaceRestrictor(caSection), CSE_ALifeSchedulable(caSection)
{
}

CSE_ALifeSmartZone::~CSE_ALifeSmartZone() {}
CSE_Abstract* CSE_ALifeSmartZone::base() { return (this); }
const CSE_Abstract* CSE_ALifeSmartZone::base() const { return (this); }
CSE_Abstract* CSE_ALifeSmartZone::init()
{
    inherited1::init();
    inherited2::init();
    return (this);
}

void CSE_ALifeSmartZone::STATE_Read(NET_Packet& tNetPacket, u16 size) { inherited1::STATE_Read(tNetPacket, size); }
void CSE_ALifeSmartZone::STATE_Write(NET_Packet& tNetPacket) { inherited1::STATE_Write(tNetPacket); }
void CSE_ALifeSmartZone::UPDATE_Read(NET_Packet& tNetPacket) { inherited1::UPDATE_Read(tNetPacket); }
void CSE_ALifeSmartZone::UPDATE_Write(NET_Packet& tNetPacket) { inherited1::UPDATE_Write(tNetPacket); }

void CSE_ALifeSmartZone::update() {}
float CSE_ALifeSmartZone::detect_probability() { return (0.f); }
void CSE_ALifeSmartZone::smart_touch(CSE_ALifeMonsterAbstract* /*monster*/) {}
////////////////////////////////////////////////////////////////////////////
// CSE_ALifeInventoryBox
////////////////////////////////////////////////////////////////////////////

CSE_ALifeInventoryBox::CSE_ALifeInventoryBox(LPCSTR caSection) : CSE_ALifeDynamicObjectVisual(caSection)
{
    m_can_take = true;
    m_closed = false;
    m_tip_text._set("inventory_box_use");
}

CSE_ALifeInventoryBox::~CSE_ALifeInventoryBox() {}
void CSE_ALifeInventoryBox::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited::STATE_Read(tNetPacket, size);

    u16 m_wVersion = base()->m_wVersion;
    if (m_wVersion > 124)
    {
        u8 temp;
        tNetPacket.r_u8(temp);
        m_can_take = (temp == 1);
        tNetPacket.r_u8(temp);
        m_closed = (temp == 1);
        tNetPacket.r_stringZ(m_tip_text);
    }
}

void CSE_ALifeInventoryBox::STATE_Write(NET_Packet& tNetPacket)
{
    inherited::STATE_Write(tNetPacket);
    tNetPacket.w_u8((m_can_take) ? 1 : 0);
    tNetPacket.w_u8((m_closed) ? 1 : 0);
    tNetPacket.w_stringZ(m_tip_text);
}

void CSE_ALifeInventoryBox::UPDATE_Read(NET_Packet& tNetPacket) { inherited::UPDATE_Read(tNetPacket); }
void CSE_ALifeInventoryBox::UPDATE_Write(NET_Packet& tNetPacket) { inherited::UPDATE_Write(tNetPacket); }
