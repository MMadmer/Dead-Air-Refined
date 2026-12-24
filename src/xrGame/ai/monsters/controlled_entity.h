#pragma once
#include "controller/controller.h"

class CEntity;

enum ETask
{
    eTaskFollow = u32(0),
    eTaskAttack,
    eTaskNone = u32(-1)
};

struct SControlledInfo
{
    ETask m_task;
    ObjectRef<const CEntity> m_object;
    Fvector m_position;
    u32 m_node;
    float m_radius;
};

class XR_NOVTABLE CControlledEntityBase
{
public:
    virtual bool is_under_control() = 0;

    virtual void set_data(const SControlledInfo& info) = 0;
    virtual SControlledInfo& get_data() = 0;
    virtual CController* get_controller() = 0;

    virtual void set_task_follow(const CEntity* e) = 0;
    virtual void set_task_attack(const CEntity* e) = 0;

    virtual void set_under_control(CController* controller) = 0;
    virtual void free_from_control() = 0;

    virtual void on_reinit() = 0;
    virtual void on_die() = 0;
    virtual void on_destroy() = 0;
};

template <typename _Object>
class CControlledEntity : public CControlledEntityBase
{
    SControlledInfo m_data;

    struct SGroupID
    {
        int team_id;
        int squad_id;
        int group_id;
    } saved_id;

    _Object* m_object;
    CController* m_controller;

public:
    bool is_under_control() override { return (m_controller != nullptr); }
    void set_data(const SControlledInfo& info) override { m_data = info; }
    SControlledInfo& get_data() override { return m_data; }
    void set_task_follow(const CEntity* e) override;
    void set_task_attack(const CEntity* e) override;

    void set_under_control(CController* controller) override;
    void free_from_control() override;

    void on_reinit() override;
    void on_die() override;
    void on_destroy() override;

    void init_external(_Object* obj) { m_object = obj; }
    CController* get_controller() override { return m_controller; }
};

#include "controlled_entity_inline.h"
