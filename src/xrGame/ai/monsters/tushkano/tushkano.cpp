#include "StdAfx.h"
#include "tushkano.h"
#include "ai/monsters/brains.h"
#include "ai/monsters/monster_velocity_space.h"
#include "ai/monsters/control_animation_base.h"
#include "ai/monsters/control_movement_base.h"

CTushkano::CTushkano()
{
    Brain.reset(xr_new<CMonsterBrain>(this, Brains::tushkano));

    CControlled::init_external(this);
}

CTushkano::~CTushkano() = default;
void CTushkano::Load(LPCSTR section)
{
    inherited::Load(section);

    PostLoad(section);
}

void CTushkano::CheckSpecParams(u32 spec_params)
{

}
