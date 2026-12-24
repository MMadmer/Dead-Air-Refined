#include "StdAfx.h"
#include "fracture.h"
#include "ai/monsters/brains.h"
#include "ai/monsters/monster_velocity_space.h"
#include "ai/monsters/control_animation_base.h"
#include "ai/monsters/control_movement_base.h"

CFracture::CFracture() { Brain.reset(xr_new<CMonsterBrain>(this, Brains::fracture)); }
CFracture::~CFracture() = default;
void CFracture::Load(LPCSTR section)
{
    inherited::Load(section);

    PostLoad(section);
}

void CFracture::CheckSpecParams(u32 spec_params)
{
    if ((spec_params & ASP_CHECK_CORPSE) == ASP_CHECK_CORPSE)
    {
        com_man().seq_run(anim().get_motion_id(eAnimCheckCorpse));
    }

    if ((spec_params & ASP_STAND_SCARED) == ASP_STAND_SCARED)
    {
        anim().SetCurAnim(eAnimLookAround);
        return;
    }
}
