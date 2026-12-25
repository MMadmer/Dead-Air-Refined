////////////////////////////////////////////////////////////////////////////
//	Module 		: danger_manager.h
//	Created 	: 11.02.2005
//  Modified 	: 11.02.2005
//	Author		: Dmitriy Iassenev
//	Description : Danger manager
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/danger_object.h"

class CCustomMonster;
class CGameObject;

namespace MemorySpace
{
struct CVisibleObject;
struct CSoundObject;
struct CHitObject;
};

class CDangerManager
{
public:
    using OBJECTS = xr_vector<CDangerObject>;
    using DANGERS = OBJECTS;
    using IGNORED = xr_vector<ObjectHandle>;

public:
    using CVisibleObject = MemorySpace::CVisibleObject;
    using CSoundObject = MemorySpace::CSoundObject;
    using CHitObject = MemorySpace::CHitObject;

private:
    DANGERS m_objects;
    IGNORED m_ignored;
    const CDangerObject* m_selected;
    u32 m_time_line;

private:
    CCustomMonster* m_object;

public:
    IC CDangerManager(CCustomMonster* object);
    virtual ~CDangerManager();
    virtual void Load(LPCSTR section);
    virtual void reinit();
    virtual void reload(LPCSTR section);
    virtual void update();
    virtual bool useful(const CDangerObject& object) const;
    virtual bool is_useful(const CDangerObject& object) const;
    virtual float evaluate(const CDangerObject& object) const;
    virtual float do_evaluate(const CDangerObject& object) const;
    void remove(const CDangerObject& object);
    // Takes out the dangers of objects that are gone.
    void forget_lost();
    IC void reset();

public:
    void add(const CVisibleObject& object);
    void add(const CSoundObject& object);
    void add(const CHitObject& object);
    void add(const CDangerObject& object);
    void ignore(const CGameObject* object);

public:
    IC u32 time_line() const;
    IC void time_line(u32 value);

public:
    IC const CDangerObject* selected() const;
    IC const OBJECTS& objects() const;

public:
    void save(NET_Packet& packet) const;
    void load(IReader& packet);
};

#include "creature/danger_manager_inline.h"
