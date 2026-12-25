#pragma once

#include "item/inventory_item_object.h"

#include "object/BoneProtections.h"
#include "object/GameObject.h"
#include "base/hit_immunity_space.h"

class CSE_Abstract;
struct SInvItemPlace;
namespace combat { struct Worn; }

struct SHelmetFilterSaveState
{
    u16 objectId{};
    u16 elapsed{};
    u32 sectionChecksum{};
};

class CHelmet : public CInventoryItemObject
{
    using inherited = CInventoryItemObject;

public:
    CHelmet();
    ~CHelmet() override;

    void Load(LPCSTR section) override;

    virtual void Hit(float P, ALife::EHitType hit_type);

    shared_str m_BonesProtectionSect;
    shared_str m_NightVisionSect;

    void OnMoveToSlot(const SInvItemPlace& previous_place) override;
    void OnMoveToRuck(const SInvItemPlace& previous_place) override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Export(NET_Packet& P) override;
    void OnH_A_Chield() override;

    [[nodiscard]] float GetDefHitTypeProtection(ALife::EHitType hit_type) const;
    [[nodiscard]] float GetHitTypeProtection(ALife::EHitType hit_type, s16 element) const;
    [[nodiscard]] float GetBoneArmor(s16 element) const;

    [[nodiscard]] combat::Worn ArmourAgainst(ALife::EHitType hit_type, u16 bone) const;

    float m_fPowerLoss;
    float m_fHealthRestoreSpeed;
    float m_fRadiationRestoreSpeed;
    float m_fSatietyRestoreSpeed;
    float m_fPowerRestoreSpeed;
    float m_fBleedingRestoreSpeed;

    float m_fShowNearestEnemiesDistance;

    void ReloadBonesProtection();
    void AddBonesProtection(LPCSTR bones_section);

    [[nodiscard]] u16 GetFiltersElapsed() const;
    void SetFiltersElapsed(u16 count);
    [[nodiscard]] bool UseFilters() const;

    [[nodiscard]] static xr_vector<SHelmetFilterSaveState> CollectFilterSaveState();
    static void StageFilterSaveState(const xr_vector<SHelmetFilterSaveState>& state);
    static void ClearFilterSaveState();
    static void ForgetFilterSaveState(const CSE_Abstract& serverObject);

protected:
    mutable HitImmunity::HitTypeSVec m_HitTypeProtection;
    SBoneProtections m_boneProtection;

protected:
    bool install_upgrade_impl(LPCSTR section, bool test) override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
