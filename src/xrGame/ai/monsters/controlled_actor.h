#pragma once
#include "actor_input_handler.h"
#include "xrEngine/ObjectRef.h"
#include "xrEngine/Feel_Touch.h"

class CActor;

class CControlledActor : public CActorInputHandler
{
    using inherited = CActorInputHandler;

    Fvector m_target_point;

    bool m_turned_yaw;
    bool m_turned_pitch;


    bool m_need_turn;

public:
    void reinit() override;
    float mouse_scale_factor() override { return flt_max; }
    void release() override;
    void install(CActor*) override;
    void install() override;
    bool authorized(int cmd) override;

    void look_point(const Fvector& point);
    bool is_turning();
    bool is_installed();

    void frame_update();
    bool is_controlling() { return m_actor; }
    void dont_need_turn() { m_need_turn = false; }
private:
    void reset();
    void update_turn();
};
