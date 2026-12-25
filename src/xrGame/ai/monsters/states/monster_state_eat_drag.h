#pragma once
#include "ai/monsters/state.h"
#include "xrEngine/Feel_Touch.h"

class CStateMonsterDrag : public CState
{
    using inherited = CState;

    Fvector m_cover_position{};
    u32 m_cover_vertex_id{};

    bool m_failed{};
    Fvector m_corpse_start_position{};

public:
    using inherited::inherited;

    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;
    bool check_completion() override;
};
