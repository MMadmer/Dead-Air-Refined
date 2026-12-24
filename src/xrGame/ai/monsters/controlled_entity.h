#pragma once

class CBaseMonster;
class MindControl;

// A monster that another can take (parts/mind_control.h), and whose it is.
class CControlledEntity
{
    struct Group
    {
        int team;
        int squad;
        int group;
    };

    CBaseMonster& m_object;
    MindControl* m_control{};
    Group m_own{};

public:
    explicit CControlledEntity(CBaseMonster& object) : m_object(object) {}

    bool is_under_control() const { return m_control; }
    // Of one that is.
    const CBaseMonster& master() const;

    void take(MindControl& control);
    void free();

    void on_reinit() { m_control = nullptr; }
    void on_die();
    void on_destroy();
};
