////////////////////////////////////////////////////////////////////////////
//	Module 		: xrServer_Object_Base.cpp
//	Created 	: 19.09.2002
//  Modified 	: 16.07.2004
//	Author		: Oles Shyshkovtsov, Alexander Maksimchuk, Victor Reutskiy and Dmitriy Iassenev
//	Description : Server base object
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "xrServer_Objects.h"
#include "xrMessages.h"
#include "game_base_space.h"
#include "script_value_container_impl.h"
#include "clsid_game.h"
#include "xrCore/xr_token.h"
#include <parallel_hashmap/phmap.h>

#include "object_factory.h"

#include "ai_space.h"
#include "alife_simulator.h"

LPCSTR script_section = "script";
LPCSTR current_version = "current_server_entity_version";

/*IC*/ u16 script_server_object_version() // XXX: can't compile Release because of "inline"
{
    static bool initialized = false;
    static u16 script_version = 0;
    if (!initialized)
    {
        initialized = true;
        if (!pSettings->section_exist(script_section) || !pSettings->line_exist(script_section, current_version))
            script_version = 0;
        script_version = pSettings->r_u16(script_section, current_version);
    }
    return (script_version);
}

////////////////////////////////////////////////////////////////////////////
// CPureServerObject
////////////////////////////////////////////////////////////////////////////
void CPureServerObject::save(IWriter& tMemoryStream) {}
void CPureServerObject::load(IReader& tFileStream) {}
void CPureServerObject::load(NET_Packet& tNetPacket) {}
void CPureServerObject::save(NET_Packet& tNetPacket) {}
////////////////////////////////////////////////////////////////////////////
// CSE_Abstract
////////////////////////////////////////////////////////////////////////////
namespace
{
// Every server entity alive right now. luabind hands scripts the bare pointer and nothing
// invalidates it on release, so the Lua-facing accessors consult this set before they
// dispatch virtually through the object (a released one would jump through whatever the
// allocator left in the old vtable slot).
Lock g_live_server_objects_lock;
phmap::flat_hash_set<const CSE_Abstract*> g_live_server_objects;
} // namespace

bool CSE_Abstract::is_live_object(const CSE_Abstract* object)
{
    if (!object)
        return false;
    ScopeLock lock{ &g_live_server_objects_lock };
    return g_live_server_objects.contains(object);
}

CSE_Abstract::CSE_Abstract(LPCSTR caSection)
{
    {
        ScopeLock lock{ &g_live_server_objects_lock };
        g_live_server_objects.insert(this);
    }
    RespawnTime = 0;
    net_Ready = FALSE;
    ID = 0xffff;
    ID_Parent = 0xffff;
    ID_Phantom = 0xffff;
    owner = nullptr;
    m_gameType.SetDefaults();
    s_RP = 0xFE; // Use supplied coords
    s_flags.assign(0);
    s_name = caSection;
    s_name_replace = nullptr; // xr_strdup("");
    o_Angle.set(0.f, 0.f, 0.f);
    o_Position.set(0.f, 0.f, 0.f);
    m_bALifeControl = false;
    m_wVersion = 0;
    m_script_version = 0;
    m_tClassID = TEXT2CLSID(pSettings->r_string(caSection, "class"));

    m_spawn_flags.zero();
    m_spawn_flags.set(flSpawnEnabled, true);
    m_spawn_flags.set(flSpawnOnSurgeOnly, true);
    m_spawn_flags.set(flSpawnSingleItemOnly, true);
    m_spawn_flags.set(flSpawnIfDestroyedOnly, true);
    m_spawn_flags.set(flSpawnInfiniteCount, true);
    m_ini_file = nullptr;

    if (pSettings->line_exist(caSection, "custom_data"))
    {
        pcstr const raw_file_name = pSettings->r_string(caSection, "custom_data");
        IReader const* config = nullptr;
        if (ai().get_alife())
            config = ai().alife().get_config(raw_file_name);
        else
        {
            string_path file_name;
            FS.update_path(file_name, "$game_config$", raw_file_name);
            if (FS.exist(file_name))
                config = FS.r_open(file_name);
        }

        if (config)
        {
            const size_t size = config->length() * sizeof(char);
            pstr temp = (pstr)xr_alloca(size + 1);
            memcpy(temp, config->pointer(), size);
            temp[size] = 0;
            m_ini_string = temp;

            if (!ai().get_alife())
            {
                IReader* _r = (IReader*)config;
                FS.r_close(_r);
            }
        }
        else
            Msg("! cannot open config file %s", raw_file_name);
    }

    m_script_clsid = object_factory().script_clsid(m_tClassID);
}

CSE_Abstract::~CSE_Abstract()
{
    {
        ScopeLock lock{ &g_live_server_objects_lock };
        g_live_server_objects.erase(this);
    }
    xr_free(s_name_replace);
    xr_delete(m_ini_file);
}

CSE_Visual* CSE_Abstract::visual() { return (nullptr); }
IServerEntityShape* CSE_Abstract::shape() { return (nullptr); }
CSE_Motion* CSE_Abstract::motion() { return (nullptr); }
CInifile& CSE_Abstract::spawn_ini()
{
    if (m_ini_file)
        return *m_ini_file;

    if (!m_ini_string.size())
    {
        // Scripts ask every object of the registry, and most have no data of their own: these read one empty file.
        static CInifile empty(nullptr, true, false, false);
        return empty;
    }

    IReader reader(const_cast<pstr>(m_ini_string.c_str()), m_ini_string.size());
    m_ini_file = xr_new<CInifile>(&reader, FS.get_path(_game_config_)->m_Path);
    return *m_ini_file;
}

void CSE_Abstract::write_spawn_head(NET_Packet& tNetPacket, BOOL bLocal)
{
    // generic
    tNetPacket.w_begin(M_SPAWN);
    tNetPacket.w_stringZ(s_name);
    tNetPacket.w_stringZ(s_name_replace ? s_name_replace : "");
    tNetPacket.w_u8(0);
    tNetPacket.w_u8(s_RP);
    tNetPacket.w_vec3(o_Position);
    tNetPacket.w_vec3(o_Angle);
    tNetPacket.w_u16(RespawnTime);
    tNetPacket.w_u16(ID);
    tNetPacket.w_u16(ID_Parent);
    tNetPacket.w_u16(ID_Phantom);

    s_flags.set(M_SPAWN_VERSION, true);
    if (bLocal)
        tNetPacket.w_u16(u16(s_flags.flags | M_SPAWN_OBJECT_LOCAL));
    else
        tNetPacket.w_u16(u16(s_flags.flags & ~(M_SPAWN_OBJECT_LOCAL | M_SPAWN_OBJECT_ASPLAYER)));

    tNetPacket.w_u16(SPAWN_VERSION);

    tNetPacket.w_u16(m_gameType.m_GameType.get());

    tNetPacket.w_u16(script_server_object_version());

    // client object custom data serialization SAVE
    u16 client_data_size = (u16)client_data.size(); //не может быть больше 256 байт
    tNetPacket.w_u16(client_data_size);
    //	Msg							("SERVER:saving:save:%d bytes:%d:%s",client_data_size,ID,s_name_replace ? s_name_replace
    //:
    //"");
    if (client_data_size > 0)
    {
        tNetPacket.w(&*client_data.begin(), client_data_size);
    }

    tNetPacket.w_u16(m_tSpawnID);
}

// The state is written with its size, a u16 kept free at `position`, before it.
void CSE_Abstract::close_spawn_state(NET_Packet& packet, u32 position)
{
    const u16 size = u16(packet.w_tell() - position);
    R_ASSERT3((m_tClassID == CLSID_SPECTATOR) || (size > sizeof(size)),
        "object isn't successfully saved, get your backup :(", name_replace());
    packet.w_seek(position, &size, sizeof(u16));
}

void CSE_Abstract::Spawn_Write(NET_Packet& packet, BOOL local)
{
    write_spawn_head(packet, local);
    CScriptValueContainer::assign();

    const u32 position = packet.w_tell();
    packet.w_u16(0);
    STATE_Write(packet);
    close_spawn_state(packet, position);
}

bool CSE_Abstract::spawn_write_native(NET_Packet& packet, BOOL local)
{
    if (!m_values.empty())
        return false;
    write_spawn_head(packet, local);

    const u32 position = packet.w_tell();
    packet.w_u16(0);
    if (!state_write_native(packet))
        return false;
    close_spawn_state(packet, position);
    return true;
}

bool CSE_Abstract::state_write_native(NET_Packet& packet)
{
    STATE_Write(packet);
    return true;
}

enum EGameTypes {
    GAME_ANY = 0,
    GAME_SINGLE = 1,
    GAME_DEATHMATCH = 2,
    //	GAME_CTF							= 3,
    //	GAME_ASSAULT						= 4,	// Team1 - assaulting, Team0 - Defending
    GAME_CS = 5,
    GAME_TEAMDEATHMATCH = 6,
    GAME_ARTEFACTHUNT = 7,
    GAME_CAPTURETHEARTEFACT = 8,

    // identifiers in range [100...254] are registered for script game type
    GAME_DUMMY = 255 // temporary game type
};

BOOL CSE_Abstract::Spawn_Read(NET_Packet& packet)
{
    u16 size;
    if (!read_spawn_head(packet, size))
        return FALSE;
    STATE_Read(packet, size);
    return TRUE;
}

void CSE_Abstract::spawn_read_native(NET_Packet& packet)
{
    u16 size;
    if (read_spawn_head(packet, size))
        state_read_native(packet, size);
}

void CSE_Abstract::state_read_native(NET_Packet& packet, u16 size) { STATE_Read(packet, size); }

bool CSE_Abstract::read_spawn_head(NET_Packet& tNetPacket, u16& state_size)
{
    u16 dummy16;
    // generic
    tNetPacket.r_begin(dummy16);
    R_ASSERT(M_SPAWN == dummy16);
    tNetPacket.r_stringZ(s_name);

    xr_string temp;
    tNetPacket.r_stringZ(temp);
    set_name_replace(temp.c_str());
    u8 temp_gt;
    tNetPacket.r_u8(temp_gt /*s_gameid*/);
    tNetPacket.r_u8(s_RP);
    tNetPacket.r_vec3(o_Position);
    tNetPacket.r_vec3(o_Angle);
    tNetPacket.r_u16(RespawnTime);
    tNetPacket.r_u16(ID);
    tNetPacket.r_u16(ID_Parent);
    tNetPacket.r_u16(ID_Phantom);

    tNetPacket.r_u16(s_flags.flags);

    // dangerous!!!!!!!!!
    if (s_flags.is(M_SPAWN_VERSION))
        tNetPacket.r_u16(m_wVersion);

    if (m_wVersion > 120)
    {
        u16 gt;
        tNetPacket.r_u16(gt);
        m_gameType.m_GameType.assign(gt);
    }
    else
        m_gameType.SetDefaults();

    if (0 == m_wVersion)
    {
        tNetPacket.r_pos -= sizeof(u16);
        m_wVersion = 0;
        return false;
    }

    if (m_wVersion > 69)
        m_script_version = tNetPacket.r_u16();

    // read specific data

    // client object custom data serialization LOAD
    if (m_wVersion > 70)
    {
        u16 client_data_size =
            (m_wVersion > 93) ? tNetPacket.r_u16() : tNetPacket.r_u8(); //не может быть больше 256 байт
        if (client_data_size > 0)
        {
            //			Msg					("SERVER:loading:load:%d bytes:%d:%s",client_data_size,ID,s_name_replace ?
            // s_name_replace : "");
            client_data.resize(client_data_size);
            tNetPacket.r(&*client_data.begin(), client_data_size);
        }
        else
            client_data.clear();
    }
    else
        client_data.clear();

    if (m_wVersion > 79)
        tNetPacket.r_u16(m_tSpawnID);

    if (m_wVersion < 112)
    {
        if (m_wVersion > 82)
            tNetPacket.r_float(); // m_spawn_probability);

        if (m_wVersion > 83)
        {
            tNetPacket.r_u32(); // m_spawn_flags.assign(tNetPacket.r_u32());
            xr_string temp2;
            tNetPacket.r_stringZ(temp2); // tNetPacket.r_stringZ(m_spawn_control);
            tNetPacket.r_u32(); // m_max_spawn_count);
            // this stuff we do not need even in case of uncomment
            tNetPacket.r_u32(); // m_spawn_count);
            tNetPacket.r_u64(); // m_last_spawn_time);
        }

        if (m_wVersion > 84)
        {
            tNetPacket.r_u64(); // m_min_spawn_interval);
            tNetPacket.r_u64(); // m_max_spawn_interval);
        }
    }

    tNetPacket.r_u16(state_size);
    if (m_tClassID != CLSID_SPECTATOR && state_size <= sizeof(state_size))
    {
        // The record is one its class cannot read (NET_Packet::r_good).
        Msg("! The record of object [%s] holds no state", name_replace());
        tNetPacket.r_advance(tNetPacket.r_elapsed() + 1);
        return false;
    }
    return true;
}

void CSE_Abstract::load(NET_Packet& tNetPacket)
{
    CPureServerObject::load(tNetPacket);
    u16 client_data_size = (m_wVersion > 93) ? tNetPacket.r_u16() : tNetPacket.r_u8(); //не может быть больше 256 байт
    if (client_data_size > 0)
    {
#ifdef DEBUG
//		Msg						("SERVER:loading:load:%d bytes:%d:%s",client_data_size,ID,s_name_replace ? s_name_replace
//:
//"");
#endif // DEBUG
        client_data.resize(client_data_size);
        tNetPacket.r(&*client_data.begin(), client_data_size);
    }
    else
    {
#ifdef DEBUG
        if (!client_data.empty())
            Msg("CSE_Abstract::load: client_data is cleared for [%d][%s]", ID, name_replace());
#endif // DEBUG
        client_data.clear();
    }
}

CSE_Abstract* CSE_Abstract::base() { return (this); }
const CSE_Abstract* CSE_Abstract::base() const { return (this); }
CSE_Abstract* CSE_Abstract::init() { return (this); }
LPCSTR CSE_Abstract::name() const { return s_name.c_str(); }
LPCSTR CSE_Abstract::name_replace() const { return (s_name_replace); }
Fvector& CSE_Abstract::position() { return (o_Position); }
Fvector& CSE_Abstract::angle() { return (o_Angle); }
Flags16& CSE_Abstract::flags() { return (s_flags); }
const xr_token game_types[] = {{"any_game", eGameIDNoGame}, {"single", eGameIDSingle}, {"deathmatch", eGameIDDeathmatch},
    {"team_deathmatch", eGameIDTeamDeathmatch}, {"artefacthunt", eGameIDArtefactHunt},
    {"capture_the_artefact", eGameIDCaptureTheArtefact},
    // eGameIDDominationZone
    // eGameIDTeamDominationZone
    {nullptr, 0}};

bool CSE_Abstract::validate() { return (true); }
