// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/glow.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "Include/xrRender/Kinematics.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "alife/xrServer_Object_Base.h"

void Glow::on_spawn(const CSE_Abstract& /*server*/)
{
    IKinematics* const model = smart_cast<IKinematics*>(body.Visual());
    if (!model)
        return;

    const pcstr section = body.cNameSect_str();
    m_light.create(IRender_Light::POINT, section);
    m_light.main.bone = model->LL_BoneID(pSettings->read_if_exists<pcstr>(section, "light_bone", "bip01_head"));
    m_light.follow(body, true);
    m_light.set(body.g_Alive());
}
