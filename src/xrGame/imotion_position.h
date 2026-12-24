#pragma once

#include "interactive_motion.h"
#include "Include/xrRender/Kinematics.h"
#include "xrCore/Animation/Blends.h"
class imotion_position;
enum motion_history_state;
class imotion_position : public interactive_motion
{
private:
    float time_to_end;
    BlendRef blend;
    // How far past the motions the bones stand while the way of the body is looked at.
    float m_ahead{};
    u32 m_moved_at{}; // the moment the body has come to
    poses::LayerId m_root_turn{};
    bool shell_motion_has_history;

public:
    imotion_position();

private:
    using inherited = interactive_motion;
    void move_update() override;
    float motion_collide(float dt, IKinematicsAnimated& k);
    void collide_not_move(IKinematicsAnimated& KA);
    void force_calculate_bones(IKinematicsAnimated& KA);
    float advance_animation(float dt, IKinematicsAnimated& k);
    float collide_animation(float dt, IKinematicsAnimated& k);
    void move(float dt, IKinematicsAnimated& k);
    void collide() override{};
    void state_end() override;
    void state_start() override;

    void interactive_motion_diagnostic(LPCSTR message);
};
