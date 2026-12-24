#pragma once

class CBaseMonster;
class CController;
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
    const CEntity* m_object;
    Fvector m_position;
    u32 m_node;
    float m_radius;
};

// A monster that a controller can take: whose it is and what it was ordered to do.
class CControlledEntity
{
    CBaseMonster& m_object;
    CController* m_controller{};
    SControlledInfo m_data{};

    struct SGroupID
    {
        int team_id;
        int squad_id;
        int group_id;
    } saved_id{};

public:
    explicit CControlledEntity(CBaseMonster& object) : m_object(object) {}

    bool is_under_control() const { return m_controller; }
    CController* get_controller() const { return m_controller; }
    SControlledInfo& get_data() { return m_data; }

    void set_task_follow(const CEntity* e);

    void set_under_control(CController* controller);
    void free_from_control();

    void on_reinit();
    void on_die();
    void on_destroy();
};
