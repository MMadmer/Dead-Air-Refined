////////////////////////////////////////////////////////////////////////////
//	Module 		: sound_memory_manager.h
//	Created 	: 02.10.2001
//  Modified 	: 19.11.2003
//	Author		: Dmitriy Iassenev
//	Description : Sound memory manager
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "memory_space.h"
#include "xrServerEntities/alife_space.h"
#include "xrEngine/Feel_Touch.h"

class CSound_UserDataVisitor;

#ifdef DEBUG
#endif

namespace MemorySpace
{
struct CSoundObject;
};

enum ESoundTypes : u32;

class CCustomMonster;
class CAI_Stalker;

class CSoundMemoryManager
{
public:
    using CSoundObject = MemorySpace::CSoundObject;
    using SOUNDS = xr_vector<CSoundObject>;
    using PRIORITIES = xr_flat_map<ESoundTypes, u32>;

private:
    struct CDelayedSoundObject
    {
        ALife::_OBJECT_ID m_object_id;
        CSoundObject m_sound_object;
    };

private:
    using DELAYED_SOUND_OBJECTS = xr_vector<CDelayedSoundObject>;

private:
    CCustomMonster* m_object;
    CAI_Stalker* m_stalker;
    CSound_UserDataVisitor* m_visitor;
    DELAYED_SOUND_OBJECTS m_delayed_objects;

private:
    SOUNDS* m_sounds;
    PRIORITIES m_priorities;
    u32 m_max_sound_count;

private:
    u32 m_last_sound_time;
    u32 m_sound_decrease_quant;
    float m_decrease_factor;
    float m_min_sound_threshold;
    float m_sound_threshold;
    float m_self_sound_factor;

private:
    float m_weapon_factor;
    float m_item_factor;
    float m_npc_factor;
    float m_anomaly_factor;
    float m_world_factor;

private:
    CSoundObject* m_selected_sound;

private:
    IC void update_sound_threshold();
    IC u32 priority(const CSoundObject& sound) const;
    void add(const CSoundObject& sound_object, bool check_for_existance = false);
    void add(const IGameObject* object, int sound_type, const Fvector& position, float sound_power);

protected:
    IC void priority(const ESoundTypes& sound_type, u32 priority);

public:
    IC CSoundMemoryManager(CCustomMonster* object, CAI_Stalker* stalker, CSound_UserDataVisitor* visitor);
    virtual ~CSoundMemoryManager();
    virtual void Load(LPCSTR section);
    virtual void reinit();
    virtual void reload(LPCSTR section);
    virtual void feel_sound_new(
        IGameObject* who, int eType, CSound_UserDataPtr user_data, const Fvector& Position, float power);
    virtual void update();
    void remove(const MemorySpace::CSoundObject* sound_object);
    // Takes out the sounds of objects that are gone; a sound of the world was nobody's and stays.
    void forget_lost();

public:
    void enable(const IGameObject* object, bool enable);

public:
    IC const SOUNDS& objects() const;
    IC const CSoundObject* sound() const;
    IC void set_squad_objects(SOUNDS* squad_objects);

public:
    IC void set_threshold(float threshold);
    IC void restore_threshold();
    // The adaptive hearing threshold as it stands now: recent loud sounds mask quieter ones.
    float masking_threshold() const;

public:
    void save(NET_Packet& packet) const;
    void load(IReader& packet);
    void on_requested_spawn(IGameObject* object);

private:
    void clear_delayed_objects();
};

#include "sound_memory_manager_inline.h"
