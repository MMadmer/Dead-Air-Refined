#pragma once

#include "item/inventory_item_object.h"

#include "object/BoneProtections.h"
#include "object/GameObject.h"
#include "base/hit_immunity_space.h"
#include "object/IPlayer.h"

class CActor;
class CSE_Abstract;
struct SInvItemPlace;
namespace combat { struct Worn; }

class CCustomOutfit : public CInventoryItemObject
{
    using inherited = CInventoryItemObject;

public:
    CCustomOutfit();

    void Load(LPCSTR section) override;

    //уменьшенная версия хита, для вызова, когда костюм надет на персонажа
    virtual void Hit(float P, ALife::EHitType hit_type);

    //коэффициенты на которые домножается хит
    //при соответствующем типе воздействия
    //если на персонаже надет костюм
    [[nodiscard]] float GetHitTypeProtection(ALife::EHitType hit_type, s16 element) const;
    [[nodiscard]] float GetDefHitTypeProtection(ALife::EHitType hit_type) const;
    [[nodiscard]] float GetBoneArmor(s16 element) const;

    [[nodiscard]] auto  GetHitFracType() const { return m_boneProtection.m_hitFracType; }

    //коэффициент на который домножается потеря силы
    //если на персонаже надет костюм
    [[nodiscard]] float GetPowerLoss() const;

    [[nodiscard]] combat::Worn ArmourAgainst(ALife::EHitType hit_type, u16 bone) const;

    void OnMoveToSlot(const SInvItemPlace& prev) override;
    void OnMoveToRuck(const SInvItemPlace& previous_place) override;
    void OnH_A_Chield() override;

protected:
    mutable HitImmunity::HitTypeSVec m_HitTypeProtection;

    shared_str m_ActorVisual;
    shared_str m_full_icon_name;
    SBoneProtections m_boneProtection;

protected:
    u32 m_ef_equipment_type;
    u32 m_artefact_count{};

public:
    float m_fPowerLoss;
    float m_additional_weight;
    float m_additional_weight2;

    float m_fHealthRestoreSpeed;
    float m_fRadiationRestoreSpeed;
    float m_fSatietyRestoreSpeed;
    float m_fPowerRestoreSpeed;
    float m_fBleedingRestoreSpeed;

    shared_str m_BonesProtectionSect;
    shared_str m_NightVisionSect;

    bool bIsHelmetAvaliable;
    bool bIsBackpackAvaliable;

    u32 ef_equipment_type() const override;
    bool BonePassBullet(int boneID) override;
    const shared_str& GetFullIconName() const { return m_full_icon_name; }
    u32 get_artefact_count() const { return m_artefact_count; }
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Export(NET_Packet& P) override;
    void ApplySkinModel(IPlayer& player, bool bDress, bool bHUDOnly);
    void ReloadBonesProtection();
    void AddBonesProtection(LPCSTR bones_section);

protected:
    bool install_upgrade_impl(LPCSTR section, bool test) override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
