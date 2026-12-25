////////////////////////////////////////////////////////////////////////////
//	Module 		: script_binder_object_wrapper.h
//	Created 	: 29.03.2004
//  Modified 	: 29.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script object binder wrapper
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "object/script_binder_object.h"
#include "object/script_game_object.h"

class CScriptGameObject;

class CScriptBinderObjectWrapper : public CScriptBinderObject, public luabind::wrap_base
{
private:
    // What the Lua class answered, asked once.
    enum class NetRelcase : u8
    {
        Unknown,
        Absent,
        Present
    } m_net_relcase{};

public:
    CScriptBinderObjectWrapper(CScriptGameObject* object);
    ~CScriptBinderObjectWrapper() override;
    void reinit() override;
    static void reinit_static(CScriptBinderObject* script_binder_object);
    void reload(LPCSTR section) override;
    static void reload_static(CScriptBinderObject* script_binder_object, LPCSTR section);
    bool net_Spawn(SpawnType DC) override;
    static bool net_Spawn_static(CScriptBinderObject* script_binder_object, SpawnType DC);
    void net_Destroy() override;
    static void net_Destroy_static(CScriptBinderObject* script_binder_object);
    void net_Export(NET_Packet* net_packet) override;
    static void net_Export_static(CScriptBinderObject* script_binder_object, NET_Packet* net_packet);
    void shedule_Update(u32 time_delta) override;
    static void shedule_Update_static(CScriptBinderObject* script_binder_object, u32 time_delta);
    void save(NET_Packet* output_packet) override;
    static void save_static(CScriptBinderObject* script_binder_object, NET_Packet* output_packet);
    void load(IReader* input_packet) override;
    static void load_static(CScriptBinderObject* script_binder_object, IReader* input_packet);
    bool net_SaveRelevant() override;
    static bool net_SaveRelevant_static(CScriptBinderObject* script_binder_object);
    void net_Relcase(CScriptGameObject* object) override;
    bool hears_farewells() override;
    static void net_Relcase_static(CScriptBinderObject* script_binder_object, CScriptGameObject* object);
};
