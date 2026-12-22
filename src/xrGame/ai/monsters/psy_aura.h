#pragma once
#include "xrEngine/Feel_Touch.h"
#include "energy_holder.h"

class CBaseMonster;

class CPsyAura : public Feel::Touch, public CEnergyHolder
{
    using inherited = CEnergyHolder;

    // владелец поля
    CBaseMonster* m_object;

    // радиус поля
    float m_radius;

public:
    CPsyAura();
    ~CPsyAura() override;

    void init_external(CBaseMonster* obj) { m_object = obj; }
    bool feel_touch_contact(IGameObject* O) override { return FALSE; }
    void schedule_update() override;
    virtual void process_objects_in_aura() {}
    // свойства поля
    void set_radius(float R) { m_radius = R; }
    float get_radius() { return m_radius; }
    CBaseMonster* get_object() { return m_object; }
};
