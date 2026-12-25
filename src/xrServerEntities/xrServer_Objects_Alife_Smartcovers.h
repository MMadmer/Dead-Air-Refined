////////////////////////////////////////////////////////////////////////////
//  Module      : xrServer_Objects_ALife_Smartcovers.h
//  Created     : 17.12.2008
//  Modified    :
//  Author      : Alexander Plichko
//  Description : Server objects smartcovers for ALife simulator
////////////////////////////////////////////////////////////////////////////

#include "xrServerEntities/xrServer_Objects.h"
#include "xrServerEntities/xrServer_Objects_ALife.h"

class IServerEntityShape;

#ifndef xrServer_Objects_ALife_SmartcoversH
#define xrServer_Objects_ALife_SmartcoversH

#include "xrServer_Objects_ALife.h"

class CSE_ALifeDynamicObject;

class CSE_SmartCover : public CSE_ALifeDynamicObject, public CSE_Shape
{
    using inherited1 = CSE_ALifeDynamicObject;
    using inherited2 = CSE_Shape;

public:
    shared_str m_description{""};
    float m_hold_position_time{};
    float m_enter_min_enemy_distance;
    float m_exit_min_enemy_distance;
    BOOL m_is_combat_cover;
    BOOL m_can_fire;

    luabind::object m_available_loopholes;

public:
    CSE_SmartCover(LPCSTR caSection);
    ~CSE_SmartCover() override;
    IServerEntityShape* shape() override;
    bool used_ai_locations() const override /* noexcept */;
    bool can_save() const override /* noexcept */;
    bool can_switch_online() const override /* noexcept */;
    bool can_switch_offline() const override /* noexcept */;
    bool interactive() const override /* noexcept */;
    LPCSTR description() const;

    void set_available_loopholes(luabind::object table);

public:
    void UPDATE_Read(NET_Packet& P) override;
    void UPDATE_Write(NET_Packet& P) override;
    void STATE_Read(NET_Packet& P, u16 size) override;
    void STATE_Write(NET_Packet& P) override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CSE_ALifeDynamicObject);
};
#endif
