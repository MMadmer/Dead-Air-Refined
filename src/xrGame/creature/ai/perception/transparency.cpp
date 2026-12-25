// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/perception/transparency.h"

#include "object/Level.h"

#include "Include/xrRender/Kinematics.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/IGame_Level.h"

namespace Perception
{
float material_transparency(u32 material) { return GMLib.GetMaterialByIdx(u16(material))->fVisTransparencyFactor; }

float part_transparency(IGameObject& object, u32 element, float (*through)(u32 material))
{
    IKinematics* bones = smart_cast<IKinematics*>(object.Visual());
    return bones ? through(bones->LL_GetData(u16(element)).game_mtl_idx) : 1.f;
}

float transparency(IGameObject* object, u32 element)
{
    return object ? part_transparency(*object, element, &material_transparency) :
                    material_transparency(Level().ObjectSpace.GetStaticTris()[element].face.material);
}
} // namespace Perception
