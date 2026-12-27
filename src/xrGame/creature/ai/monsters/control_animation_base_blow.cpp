// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The moments of blows that the tables of a creature name go to its strikes.
#include "StdAfx.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_animation.h"
#include "creature/ai/monsters/control_manager.h"

void CControlAnimationBase::check_hit(MotionID motion, float time_perc)
{
    m_man->animation().strikes().told(motion, time_perc);
}
