////////////////////////////////////////////////////////////////////////////
//	Module 		: script_binder.h
//	Created 	: 26.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script objects binder
////////////////////////////////////////////////////////////////////////////

#pragma once

#include <span>

class CSE_Abstract;
class CScriptBinderObject;
class NET_Packet;
class CGameObject;
class IGameObject;

class CScriptBinder
{
protected:
    CScriptBinderObject* m_object{};
    CGameObject* owner;

    template <typename Call>
    bool Guarded(pcstr what, Call&& call);
    bool hears_farewells();

public:
    CScriptBinder(CGameObject* owner);
    virtual ~CScriptBinder();
    void clear();
    virtual void reinit();
    virtual void reload(LPCSTR section);
    virtual BOOL net_Spawn(CSE_Abstract* DC);
    virtual void net_Destroy();
    virtual void shedule_Update(u32 time_delta);
    virtual void save(NET_Packet& output_packet);
    virtual void load(IReader& input_packet);
    virtual BOOL net_SaveRelevant();
    void set_object(CScriptBinderObject* object);
    // Every binder whose class defines net_Relcase is told of each of them, the binders in the order of their ids.
    static void tell_of_farewells(std::span<IGameObject* const> going);
    IC CScriptBinderObject* object();
};

#include "object/script_binder_inline.h"
