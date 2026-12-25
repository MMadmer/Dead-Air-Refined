////////////////////////////////////////////////////////////////////////////
//  Module      : xrServer_Objects_ALife_Smartcovers.cpp
//  Created     : 17.12.2008
//  Modified    :
//  Author      : Alexander Plichko
//  Description : Server objects smartcovers for ALife simulator
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "xrServer_Objects_Alife_Smartcovers.h"


#include "xrScriptEngine/script_engine.hpp"
#include "xrServerEntities/xrServer_Object_Base.h"
#include "xrServerEntities/xrServer_Objects_Abstract.h"

CSE_SmartCover::CSE_SmartCover(LPCSTR section) : CSE_ALifeDynamicObject(section)
{

    m_enter_min_enemy_distance = pSettings->r_float(section, "enter_min_enemy_distance");
    m_exit_min_enemy_distance = pSettings->r_float(section, "exit_min_enemy_distance");
    m_is_combat_cover = pSettings->r_bool(section, "is_combat_cover");
    m_can_fire = m_is_combat_cover ? true : pSettings->read_if_exists<bool>(section, "can_fire", false);
}

CSE_SmartCover::~CSE_SmartCover()
{
}

IServerEntityShape* CSE_SmartCover::shape() { return this; }
bool CSE_SmartCover::used_ai_locations() const /* noexcept */ { return true; }
bool CSE_SmartCover::can_save() const /* noexcept */ { return true; }
bool CSE_SmartCover::can_switch_online() const /* noexcept */ { return true; }
bool CSE_SmartCover::can_switch_offline() const /* noexcept */ { return false; }
bool CSE_SmartCover::interactive() const /* noexcept */ { return false; }
LPCSTR CSE_SmartCover::description() const { return (m_description.c_str()); }

void CSE_SmartCover::set_available_loopholes(luabind::object table)
{
    m_available_loopholes = table;
}

void CSE_SmartCover::STATE_Read(NET_Packet& tNetPacket, u16 size)
{
    inherited1::STATE_Read(tNetPacket, size);
    cform_read(tNetPacket);
    tNetPacket.r_stringZ(m_description);
    m_hold_position_time = tNetPacket.r_float();
    if (m_wVersion >= 120)
    {
        m_enter_min_enemy_distance = tNetPacket.r_float();
        m_exit_min_enemy_distance = tNetPacket.r_float();
    }

    if (m_wVersion >= 122)
        m_is_combat_cover = tNetPacket.r_u8();

    if (m_wVersion >= 128)
        m_can_fire = tNetPacket.r_u8();
    else
    {
        // I don't know how, but it seems that
        // m_is_combat_cover can be changed
        // in scripts. Let's just sync here.
        m_can_fire = m_is_combat_cover;
    }
}

void CSE_SmartCover::STATE_Write(NET_Packet& tNetPacket)
{
    inherited1::STATE_Write(tNetPacket);
    cform_write(tNetPacket);
    tNetPacket.w_stringZ(m_description);
    tNetPacket.w_float(m_hold_position_time);
    tNetPacket.w_float(m_enter_min_enemy_distance);
    tNetPacket.w_float(m_exit_min_enemy_distance);
    tNetPacket.w_u8((u8)m_is_combat_cover);
    tNetPacket.w_u8((u8)m_can_fire);
}

void CSE_SmartCover::UPDATE_Read(NET_Packet& tNetPacket) { inherited1::UPDATE_Read(tNetPacket); }
void CSE_SmartCover::UPDATE_Write(NET_Packet& tNetPacket) { inherited1::UPDATE_Write(tNetPacket); }
