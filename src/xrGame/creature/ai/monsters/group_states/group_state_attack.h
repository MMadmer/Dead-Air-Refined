#pragma once

#include "creature/ai/monsters/dog/dog_state.h"
#include "xrEngine/ObjectRef.h"

class CEntityAlive;
struct StateNode;

class CStateGroupAttack : public CDogState
{
protected:
    using inherited = CDogState;

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();

    void initialize() override;
    void execute() override;
    void setup_substates() override;
    void critical_finalize() override;
    void finalize() override;

protected:
    ObjectRef<const CEntityAlive> m_enemy;
    u32 m_time_next_run_away{};
    u32 m_time_start_check_behinder{};
    u32 m_time_start_behinder{};
    float m_delta_distance{};
    u32 m_time_start_drive_out{};
    bool m_drive_out{};

protected:
    bool check_home_point();
    bool check_behinder();
};
