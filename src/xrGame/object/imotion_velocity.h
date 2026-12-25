#pragma once

#include "object/interactive_motion.h"

class imotion_velocity : public interactive_motion
{
    using inherited = interactive_motion;
    void move_update() override;
    void collide() override;
    void state_end() override;
    void state_start() override;
};
