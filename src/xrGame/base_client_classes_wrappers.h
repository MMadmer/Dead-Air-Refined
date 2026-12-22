////////////////////////////////////////////////////////////////////////////
//	Module 		: base_client_classes_wrappers.h
//	Created 	: 20.12.2004
//  Modified 	: 20.12.2004
//	Author		: Dmitriy Iassenev
//	Description : XRay base client classes wrappers
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrEngine/EngineAPI.h"
#include "xrCDB/ISpatial.h"
#include "xrEngine/ISheduled.h"
#include "xrEngine/IRenderable.h"
#include "xrEngine/ICollidable.h"
#include "xrEngine/xr_object.h"
#include "Entity.h"
#include "ai_space.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrServer_Object_Base.h"

template <typename TBase>
class FactoryObjectWrapperTpl : public TBase, public luabind::wrap_base
{
public:
    FactoryObjectWrapperTpl() = default;
    ~FactoryObjectWrapperTpl() override = default;

    IFactoryObject* _construct() override
    {
        return (luabind::call_member<IFactoryObject*>(this, "_construct"));
    }
    static IFactoryObject* _construct_static(TBase* self)
    {
        return (self->TBase::_construct());
    }

private:
    // not exported
    CLASS_ID& GetClassId() override
    {
        static CLASS_ID id = -1;
        return id;
    }
};

using FactoryObjectWrapper = FactoryObjectWrapperTpl<IFactoryObject>;

template <typename TBase, typename... TClasses>
class ISheduledWrapper : public TBase, public TClasses...
{
public:
    ISheduledWrapper() = default;
    ~ISheduledWrapper() override = default;

    float shedule_Scale() const override
    {
        return 1;
    }

    void shedule_Update(u32 dt) override
    {
        TBase::shedule_Update(dt);
    }
};

using CISheduledWrapper = ISheduledWrapper<ISheduled, luabind::wrap_base>;

template <typename... TBaseClasses>
class IRenderableWrapper : public TBaseClasses...
{
public:
    IRenderableWrapper() = default;
    ~IRenderableWrapper() override = default;
};

using CIRenderableWrapper = IRenderableWrapper<IRenderable, luabind::wrap_base>;

using CGameObjectIFactoryObject = FactoryObjectWrapperTpl<CGameObject>;
using CGameObjectISheduled = ISheduledWrapper<CGameObjectIFactoryObject>;
using CGameObjectIRenderable = IRenderableWrapper<CGameObjectISheduled>;

class CGameObjectWrapper : public CGameObjectIRenderable
{
public:
    CGameObjectWrapper() = default;
    ~CGameObjectWrapper() override = default;

    virtual bool use(CGameObject* who_use)
    {
        return call<bool>("use", who_use);
    }

    static bool use_static(CGameObject* self, CGameObject* who_use)
    {
        return self->CGameObject::use(who_use);
    }

    void net_Import(NET_Packet& packet) override
    {
        call<void>("net_Import", &packet);
    }

    static void net_Import_static(CGameObject* self, NET_Packet* packet)
    {
        self->CGameObject::net_Import(*packet);
    }

    void net_Export(NET_Packet& packet) override
    {
        call<void>("net_Export", &packet);
    }

    static void net_Export_static(CGameObject* self, NET_Packet* packet)
    {
        self->CGameObject::net_Export(*packet);
    }

    bool net_Spawn(CSE_Abstract* data) override
    {
        return (luabind::call_member<bool>(this, "net_Spawn", data));
    }

    static bool net_Spawn_static(CGameObject* self, CSE_Abstract* abstract)
    {
        return (!!self->CGameObject::net_Spawn(abstract));
    }
};

class CEntityWrapper : public CEntity, public luabind::wrap_base
{
public:
    CEntityWrapper() = default;
    ~CEntityWrapper() override = default;

    void HitSignal(float P, Fvector& local_dir, IGameObject* who, s16 element) override
    {
        luabind::call_member<void>(this, "HitSignal", P, local_dir, who, element);
    }

    static void HitSignal_static(CEntity* self, float P, Fvector& local_dir, IGameObject* who, s16 element)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "You are trying to call a pure virtual function CEntity::HitSignal!");
    }

    void HitImpulse(float P, Fvector& vWorldDir, Fvector& vLocalDir) override
    {
        luabind::call_member<void>(this, "HitImpulse", P, vWorldDir, vLocalDir);
    }

    static void HitImpulse_static(float P, Fvector& vWorldDir, Fvector& vLocalDir)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "You are trying to call a pure virtual function CEntity::HitImpulse!");
    }
};

class CScriptFlags
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

class CScriptFcolor
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

class CScriptFvector
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

class CScriptFmatrix
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

class fs_registrator
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

class CScriptReader
{
    DECLARE_SCRIPT_REGISTER_FUNCTION(CScriptFvector);
};

class CScriptNetPacket
{
    DECLARE_SCRIPT_REGISTER_FUNCTION(CScriptFvector, CScriptFmatrix);
};
