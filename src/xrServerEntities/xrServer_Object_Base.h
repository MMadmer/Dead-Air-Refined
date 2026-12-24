////////////////////////////////////////////////////////////////////////////
//  Module      : xrServer_Object_Base.h
//  Created     : 19.09.2002
//  Modified    : 16.07.2004
//  Author      : Oles Shyshkovtsov, Alexander Maksimchuk, Victor Reutskiy and Dmitriy Iassenev
//  Description : Server base object
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrServer_Objects_Abstract.h"
#include "Common/object_interfaces.h"
#include "script_value_container.h"
#include "alife_space.h"
#include "xrCore/client_id.h"
#include "xrCore/clsid.h"

class NET_Packet;
struct xrClientData;
class CSE_ALifeGroupAbstract;
class CSE_ALifeSchedulable;
class CSE_ALifeInventoryItem;
class CSE_ALifeTraderAbstract;
class CSE_ALifeObject;
class CSE_ALifeDynamicObject;
class CSE_ALifeItemAmmo;
class CSE_ALifeItemWeapon;
class CSE_ALifeItemDetector;
class CSE_ALifeMonsterAbstract;
class CSE_ALifeHumanAbstract;
class CSE_ALifeAnomalousZone;
class CSE_ALifeTrader;
class CSE_ALifeCreatureAbstract;
class CSE_ALifeSmartZone;
class CSE_ALifeOnlineOfflineGroup;
class CSE_ALifeItemPDA;

#pragma warning(push)
#pragma warning(disable : 4005)

class CPureServerObject : public IPureServerObject
{
    using inherited = IPureServerObject;

public:
    virtual ~CPureServerObject() {}
    virtual void load(IReader& tFileStream);
    virtual void save(IWriter& tMemoryStream);
    virtual void load(NET_Packet& tNetPacket);
    virtual void save(NET_Packet& tNetPacket);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

// A script-held server object is a raw pointer that nothing invalidates on release. Ask before
// dispatching through one: the answer is false for a pointer whose object is gone, and the refusal
// is logged once with the script stack so the reference that outlived its object can be found.
bool script_object_usable(const CSE_Abstract* object, pcstr method);

class CSE_Abstract : public IServerEntity, public CPureServerObject, public CScriptValueContainer
{
    using inherited1 = IServerEntity;
    using inherited2 = CPureServerObject;
    using inherited3 = CScriptValueContainer;

    void write_spawn_head(NET_Packet& packet, BOOL local);
    void close_spawn_state(NET_Packet& packet, u32 position);
    // False when the record ends here: one without a version holds no state.
    bool read_spawn_head(NET_Packet& packet, u16& state_size);

public:
    enum ESpawnFlags
    {
        flSpawnEnabled = u32(1 << 0),
        flSpawnOnSurgeOnly = u32(1 << 1),
        flSpawnSingleItemOnly = u32(1 << 2),
        flSpawnIfDestroyedOnly = u32(1 << 3),
        flSpawnInfiniteCount = u32(1 << 4),
        flSpawnDestroyOnSpawn = u32(1 << 5),
    };

private:
    pstr s_name_replace;

public:
    BOOL net_Ready;
    u32 spawn_ticket{}; // which announcement the level is still to make its object by, 0 for none

    u16 m_wVersion;
    u16 m_script_version;
    u16 RespawnTime;

    u16 ID; // internal ID
    u16 ID_Parent; // internal ParentID, 0xffff means no parent
    u16 ID_Phantom; // internal PhantomID, 0xffff means no phantom
    xrClientData* owner;

    // spawn data
    shared_str s_name;
    //. u8                              s_gameid;
    GameTypeChooser m_gameType;
    u8 s_RP;
    Flags16 s_flags; // state flags
    xr_vector<u16> children;

    // update data
    Fvector o_Position;
    Fvector o_Angle;
    CLASS_ID m_tClassID;
    int m_script_clsid;
    shared_str m_ini_string;
    CInifile* m_ini_file;

    // for ALife control
    bool m_bALifeControl;
    ALife::_SPAWN_ID m_tSpawnID;

    // ALife spawn params
    // obsolete, just because we hope to uncomment all this stuff
    Flags32 m_spawn_flags;

    // client object custom data serialization
    xr_vector<u8> client_data;
    virtual void load(NET_Packet& tNetPacket);

    //////////////////////////////////////////////////////////////////////////

    CSE_Abstract(LPCSTR caSection);
    virtual ~CSE_Abstract();

    virtual BOOL Net_Relevant() { return FALSE; } // !!!! WARNING!!!
    //
    virtual void Spawn_Write(NET_Packet& tNetPacket, BOOL bLocal);
    // Spawn_Write and STATE_Write on any thread, while the virtual machine rests and nobody changes the object. They
    // answer false, with nothing to keep in the packet, where a script writes something of the object itself.
    [[nodiscard]] bool spawn_write_native(NET_Packet& packet, BOOL local);
    [[nodiscard]] virtual bool state_write_native(NET_Packet& packet);
    virtual BOOL Spawn_Read(NET_Packet& tNetPacket);
    // Whether nothing but the object's C++ class has a part in STATE_Read. Asked on the thread of the virtual machine.
    [[nodiscard]] virtual bool state_is_read_natively() const { return true; }
    // Spawn_Read and STATE_Read of such an object, on any thread.
    void spawn_read_native(NET_Packet& packet);
    virtual void state_read_native(NET_Packet& packet, u16 size);
    // Whether the pointer names a server entity that still exists. Lua keeps raw pointers
    // to server objects, and the script-facing accessors ask before dispatching through one.
    static bool is_live_object(const CSE_Abstract* object);
    virtual LPCSTR name() const;
    virtual LPCSTR name_replace() const;
    virtual void set_name(LPCSTR s) { s_name = s; }
    virtual void set_name_replace(LPCSTR s)
    {
        xr_free(s_name_replace);
        s_name_replace = xr_strdup(s);
    };
    virtual Fvector& position();
    virtual Fvector& angle();
    virtual Flags16& flags();
    virtual CSE_Visual* visual();
    virtual IServerEntityShape* shape();
    virtual CSE_Motion* motion();
    virtual bool validate();
    //

    IC const Fvector& Position() const { return o_Position; }
    // we need this to prevent virtual inheritance :-(
    virtual CSE_Abstract* base();
    virtual const CSE_Abstract* base() const;
    virtual CSE_Abstract* init();
    virtual bool match_configuration() const /* noexcept */ { return true; }
    // end of the virtual inheritance dependant code
    IC int script_clsid() const
    {
        VERIFY(m_script_clsid >= 0);
        return (m_script_clsid);
    }
    CInifile& spawn_ini();

    // for smart cast
    virtual CSE_ALifeGroupAbstract* cast_group_abstract() { return nullptr; }
    virtual CSE_ALifeSchedulable* cast_schedulable() { return nullptr; }
    virtual CSE_ALifeInventoryItem* cast_inventory_item() { return nullptr; }
    virtual CSE_ALifeTraderAbstract* cast_trader_abstract() { return nullptr; }
    virtual CSE_ALifeObject* cast_alife_object() { return nullptr; }
    virtual CSE_ALifeDynamicObject* cast_alife_dynamic_object() { return nullptr; }
    virtual CSE_ALifeItemAmmo* cast_item_ammo() { return nullptr; }
    virtual CSE_ALifeItemWeapon* cast_item_weapon() { return nullptr; }
    virtual CSE_ALifeItemDetector* cast_item_detector() { return nullptr; }
    virtual CSE_ALifeMonsterAbstract* cast_monster_abstract() { return nullptr; }
    virtual CSE_ALifeHumanAbstract* cast_human_abstract() { return nullptr; }
    virtual CSE_ALifeAnomalousZone* cast_anomalous_zone() { return nullptr; }
    virtual CSE_ALifeTrader* cast_trader() { return nullptr; }
    virtual CSE_ALifeCreatureAbstract* cast_creature_abstract() { return nullptr; }
    virtual CSE_ALifeSmartZone* cast_smart_zone() { return nullptr; }
    virtual CSE_ALifeOnlineOfflineGroup* cast_online_offline_group() { return nullptr; }
    virtual CSE_ALifeItemPDA* cast_item_pda() { return nullptr; }

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CPureServerObject);
};

extern u16 script_server_object_version();

#pragma warning(pop)
