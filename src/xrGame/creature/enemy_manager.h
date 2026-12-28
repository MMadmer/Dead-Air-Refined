////////////////////////////////////////////////////////////////////////////
//	Module 		: enemy_manager.h
//	Created 	: 30.12.2003
//  Modified 	: 30.12.2003
//	Author		: Dmitriy Iassenev
//	Description : Enemy manager
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "base/object_manager.h"
#include "object/entity_alive.h"
#include "creature/CustomMonster.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "xrEngine/ObjectRef.h"

class CAI_Stalker;

// Two sides that leave each other alone for a time although their relation is that of enemies: companies the life of the
// world has given a truce (LifeView::Truce), and the two of an act that is being performed (run/life_acts.cpp). The first
// hit between them ends it for both. On the primary thread.
namespace HeldFire
{
// A side is the squad of the simulation.
inline constexpr u16 player = 0, anybody = u16(-1);

[[nodiscard]] bool between(const CEntityAlive& one, const CEntityAlive& other);

// `other` may be anybody. False: one of them has hit the other a moment ago, and it is too late.
bool hold(u16 side, u16 other, u32 milliseconds);
[[nodiscard]] bool held(u16 side, u16 other); // by hold() alone
void let_go(u16 side, u16 other);             // anybody: whoever leaves the side alone
void renew(u16 side, u16 other);              // they have made a new truce: the last hit counts no more
void forget();

void struck(const CEntityAlive& victim, const CEntityAlive& by); // by CHitMemoryManager alone
} // namespace HeldFire

class CEnemyManager : public CObjectManager<const CEntityAlive>
{
public:
    using inherited = CObjectManager<const CEntityAlive>;
    using ENEMIES = OBJECTS;
    using USEFULE_CALLBACK = CScriptCallbackEx<bool>;

private:
    CCustomMonster* m_object;
    CAI_Stalker* m_stalker;
    float m_ignore_monster_threshold;
    float m_max_ignore_distance;
    u32 m_last_enemy_time;
    ObjectRef<const CEntityAlive> m_last_enemy;
    USEFULE_CALLBACK m_useful_callback;
    bool m_enable_enemy_change;
    ObjectRef<const CEntityAlive> m_smart_cover_enemy;

private:
    u32 m_last_enemy_change;

private:
    IC bool enemy_inertia(const CEntityAlive* previous_enemy) const;
    bool need_update(const bool& only_wounded) const;
    void process_wounded(bool& only_wounded);
    bool change_from_wounded(const CEntityAlive* current, const CEntityAlive* previous) const;
    void remove_wounded();
    void try_change_enemy();

protected:
    void on_enemy_change(const CEntityAlive* previous_enemy);
    bool expedient(const CEntityAlive* object) const;

public:
    CEnemyManager(CCustomMonster* object);
    virtual void reload(LPCSTR section);
    virtual bool useful(const CEntityAlive* object) const;
    virtual bool is_useful(const CEntityAlive* object) const;
    virtual float evaluate(const CEntityAlive* object) const;
    virtual float do_evaluate(const CEntityAlive* object) const;
    virtual void update();
    IC u32 last_enemy_time() const;
    IC const CEntityAlive* last_enemy() const;
    IC USEFULE_CALLBACK& useful_callback();

public:
    void ignore_monster_threshold(const float& ignore_monster_threshold);
    void restore_ignore_monster_threshold();
    float ignore_monster_threshold() const;
    void max_ignore_monster_distance(const float& max_ignore_monster_distance);
    void restore_max_ignore_monster_distance();
    float max_ignore_monster_distance() const;

public:
    void wounded(const CEntityAlive* wounded_enemy);
    IC const CEntityAlive* wounded() const;
    IC CEntityAlive const* selected() const;
    IC void set_enemy(CEntityAlive const* enemy);
    IC void invalidate_enemy();

public:
    IC void enable_enemy_change(const bool& value);
    IC bool enable_enemy_change() const;
};

#include "creature/enemy_manager_inline.h"
