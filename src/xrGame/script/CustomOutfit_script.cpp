#include "pch_script.h"

#include "item/CustomOutfit.h"
#include "item/ActorHelmet.h"
#include "object/Level.h"
#include "object/script_hit.h"

#include "Include/xrRender/Kinematics.h"
#include "object/GameObject.h"
#include "xrEngine/IGame_Level.h"

namespace
{
// The bone of that name in the body the protection is told for (ReloadBonesProtection).
u16 worn_bone(pcstr name)
{
    const IGameObject* body = Level().CurrentViewEntity();
    IKinematics* bones = body && body->Visual() ? body->Visual()->dcast_PKinematics() : nullptr;
    return bones && name ? bones->LL_BoneID(name) : BI_NONE;
}
} // namespace

void CCustomOutfit::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CCustomOutfit, CGameObject>("CCustomOutfit")
            .def(constructor<>())
            .def_readwrite("m_fPowerLoss", &CCustomOutfit::m_fPowerLoss)
            .def_readwrite("m_additional_weight", &CCustomOutfit::m_additional_weight)
            .def_readwrite("m_additional_weight2", &CCustomOutfit::m_additional_weight2)
            .def_readwrite("m_fHealthRestoreSpeed", &CCustomOutfit::m_fHealthRestoreSpeed)
            .def_readwrite("m_fRadiationRestoreSpeed", &CCustomOutfit::m_fRadiationRestoreSpeed)
            .def_readwrite("m_fSatietyRestoreSpeed", &CCustomOutfit::m_fSatietyRestoreSpeed)
            .def_readwrite("m_fPowerRestoreSpeed", &CCustomOutfit::m_fPowerRestoreSpeed)
            .def_readwrite("m_fBleedingRestoreSpeed", &CCustomOutfit::m_fBleedingRestoreSpeed)
            .def_readonly("bIsHelmetAvaliable", &CCustomOutfit::bIsHelmetAvaliable)
            .def("BonePassBullet", &CCustomOutfit::BonePassBullet)
            .def("get_artefact_count", &CCustomOutfit::get_artefact_count)
            .def("GetDefHitTypeProtection", +[](CCustomOutfit* self, int hit_type)
            {
                return script_hit_type_known("CCustomOutfit : GetDefHitTypeProtection", hit_type) ?
                    self->GetDefHitTypeProtection(ALife::EHitType(hit_type)) : 0.f;
            })
            .def("GetHitTypeProtection", +[](CCustomOutfit* self, int hit_type, pcstr element)
            {
                return script_hit_type_known("CCustomOutfit : GetHitTypeProtection", hit_type) ?
                    self->GetHitTypeProtection(ALife::EHitType(hit_type), worn_bone(element)) : 0.f;
            })
            .def("GetBoneArmor", &CCustomOutfit::GetBoneArmor)
    ];
}

void CHelmet::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CHelmet, CGameObject>("CHelmet")
            .def(constructor<>())
            .def_readwrite("m_fPowerLoss", &CHelmet::m_fPowerLoss)
            .def_readwrite("m_fHealthRestoreSpeed", &CHelmet::m_fHealthRestoreSpeed)
            .def_readwrite("m_fRadiationRestoreSpeed", &CHelmet::m_fRadiationRestoreSpeed)
            .def_readwrite("m_fSatietyRestoreSpeed", &CHelmet::m_fSatietyRestoreSpeed)
            .def_readwrite("m_fPowerRestoreSpeed", &CHelmet::m_fPowerRestoreSpeed)
            .def_readwrite("m_fBleedingRestoreSpeed", &CHelmet::m_fBleedingRestoreSpeed)
            .def("GetDefHitTypeProtection", +[](CHelmet* self, int hit_type)
            {
                return script_hit_type_known("CHelmet : GetDefHitTypeProtection", hit_type) ?
                    self->GetDefHitTypeProtection(ALife::EHitType(hit_type)) : 0.f;
            })
            .def("GetHitTypeProtection", +[](CHelmet* self, int hit_type, pcstr element)
            {
                return script_hit_type_known("CHelmet : GetHitTypeProtection", hit_type) ?
                    self->GetHitTypeProtection(ALife::EHitType(hit_type), worn_bone(element)) : 0.f;
            })
            .def("GetBoneArmor", &CHelmet::GetBoneArmor)
    ];
}
