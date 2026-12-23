#pragma once

#include "Engine.h"
#include "Common/Noncopyable.hpp"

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

class XR_NOVTABLE ScheduledBase : public virtual ISheduled, Noncopyable
{
public:
    SchedulerData shedule;

    ~ScheduledBase() override;

    SchedulerData& GetSchedulerData() override { return shedule; }
    void shedule_Update(u32 dt) override;

protected:
    void shedule_register();
    void shedule_unregister();
};
