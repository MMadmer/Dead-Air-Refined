#pragma once

#include "Engine.h"

class ISheduled;

// How often an object takes its turn, and its place among the others.
class SchedulerData
{
public:
    static constexpr u32 no_slot = u32(-1);

    u32 t_min{20}; // the shortest time between two turns, ms
    u32 t_max{1000}; // half of it and half a second are the longest one
    u32 slot{no_slot}; // the scheduler's own
#ifdef DEBUG
    u32 dbg_update_shedule{};
#endif

    // The time to the next turn: the scale leads from the shortest one, 0, to the longest one, 1.
    [[nodiscard]] u32 Period(float scale) const;
#ifdef DEBUG
    void check_turn(const ISheduled& owner);
#endif
};

class XR_NOVTABLE ISheduled
{
public:
    virtual ~ISheduled() = 0;
    virtual SchedulerData& GetSchedulerData() = 0;
    // How little the object matters now, asked after each of its turns: see SchedulerData::Period.
    virtual float shedule_Scale() const = 0;
    virtual void shedule_Update(u32 dt) = 0;
    // An object that needs no turn when its time comes leaves the scheduler.
    virtual bool shedule_Needed() = 0;
};

inline ISheduled::~ISheduled() = default;

// What takes its turns, over the interface it shows (SpatialOf).
template <std::derived_from<ISheduled> Interface>
class XR_NOVTABLE ScheduledOf : public Interface
{
public:
    SchedulerData shedule;

    using Interface::Interface;
    ScheduledOf() = default;
    ScheduledOf(const ScheduledOf&) = delete;
    ScheduledOf& operator=(const ScheduledOf&) = delete;
    ~ScheduledOf() override { shedule_unregister(); }

    SchedulerData& GetSchedulerData() override { return shedule; }
    void shedule_Update(u32) override
    {
#ifdef DEBUG
        shedule.check_turn(*this);
#endif
    }

protected:
    void shedule_register() { Engine.Sheduler.Register(this); }
    void shedule_unregister() { Engine.Sheduler.Unregister(this); }
};

using ScheduledBase = ScheduledOf<ISheduled>;
