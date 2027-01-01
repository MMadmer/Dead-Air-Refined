#pragma once

#include "xrUICore/Paint/UICanvas.h"
#include "xrPhysics/PhysicsShell.h"
#include "alife/save_components.h"
#include "item/WeaponAmmo.h"

#include "object/ShootingObject.h"
#include "item/hud_item_object.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "item/firedeps.h"
#include "base/save_extension_chunk_ids.h"
#include "base/Cartridge.h"
#include "base/combat/WeaponModifiers.h"
#include "base/combat/WeaponStats.h"
#include "object/GameObject.h"
#include "item/HudItem.h"
#include "item/inventory_item.h"
#include "item/inventory_item_object.h"
#include "base/weapon_def.h"
#include "xrEngine/ObjectRef.h"
#include "base/alife_space.h"
#include "base/inventory_space.h"

class CInventory;
class CSE_Abstract;
struct GameEvent;
struct SHit;
namespace combat { class IWeaponMount; }
namespace combat { struct Line; }

class CEntity;
class CMotionDef;
class CSE_ALifeItemWeapon;
class CSE_ALifeItemWeaponAmmo;
class CWeaponMagazined;
class CParticlesObject;
class CUIWindow;
class CBinocularsVision;
class CNightVisionEffector;

enum EWeaponConditionType : u32
{
    eWeaponConditionChamberCycle = 1u << 25,
    eWeaponConditionMagazineRemoved = 1u << 26,
    eWeaponConditionFireMode = 1u << 27,
    eWeaponConditionScopeMount = 1u << 28,
    eWeaponConditionSilencerMount = 1u << 29,
    eWeaponConditionGrenadeLauncherMount = 1u << 30,
    eWeaponConditionSidecarSaveMask = eWeaponConditionChamberCycle | eWeaponConditionMagazineRemoved,
    eWeaponConditionLegacySaveMask = eWeaponConditionFireMode | eWeaponConditionScopeMount |
        eWeaponConditionSilencerMount | eWeaponConditionGrenadeLauncherMount,
    eWeaponConditionExtendedSaveMask = eWeaponConditionSidecarSaveMask | eWeaponConditionLegacySaveMask,
};

static_assert((eWeaponConditionSidecarSaveMask & eWeaponConditionLegacySaveMask) == 0);
static_assert(eWeaponConditionSidecarSaveMask == 0x06000000u);
static_assert(eWeaponConditionLegacySaveMask == 0x78000000u);

// ---- the fault rework: fouling -> deformation -> breakage ---------------------------------------
// Fault ids (string id = bit + 1), never bits: a section's condition_avail is tested by id while
// the fault mask stores id - 1. That asymmetry is the original x86 build's and every stock mask
// was authored against it (CWeaponMagazined::AddConditionFault keeps it).
inline constexpr u32 weapon_fault_bit(u32 id) { return 1u << (id - 1); }

template <size_t N>
constexpr u32 weapon_fault_mask(const u32 (&ids)[N])
{
    u32 mask = 0;
    for (u32 id : ids)
        mask |= weapon_fault_bit(id);
    return mask;
}

// Fouling stage: the six "dirty" parts - mainspring, return spring, barrel, sear, firing pin, bolt.
inline constexpr u32 kWeaponFoulingFaultIds[] = { 3, 5, 11, 16, 19, 22 };
// Deformation stage (durability): worn receiver and mainspring, the deformed parts, split grip,
// broken stock. The mounts and the selector (28..31) join the pool only on a weapon that has them.
inline constexpr u32 kWeaponDeformFaultIds[] = { 1, 4, 6, 7, 8, 9, 12, 14, 17, 20, 23 };
inline constexpr u32 kWeaponMountFaultIds[] = { 28, 29, 30, 31 };
// Breakage stage: a deformed part that keeps being fired breaks into its counterpart.
struct SWeaponFaultBreakage
{
    u32 deformedId;
    u32 brokenId;
};
inline constexpr SWeaponFaultBreakage kWeaponFaultBreakages[] = {
    { 1, 2 }, { 9, 10 }, { 12, 13 }, { 14, 15 }, { 17, 18 }, { 20, 21 } };

inline constexpr u32 kWeaponFoulingFaultMask = weapon_fault_mask(kWeaponFoulingFaultIds);
inline constexpr u32 kWeaponDeformFaultMask =
    weapon_fault_mask(kWeaponDeformFaultIds) | weapon_fault_mask(kWeaponMountFaultIds);
// Everything the original lists as a fault: bits 0-23 and the selector/mount bits 27-30. Bits
// 24-26 are placeholders in the stock strings, 25-26 this build's chamber and magazine state.
inline constexpr u32 kWeaponDisplayableFaultMask = 0x78FFFFFFu;
static_assert((kWeaponDisplayableFaultMask & u32(eWeaponConditionSidecarSaveMask)) == 0);
static_assert((kWeaponDeformFaultMask & u32(eWeaponConditionLegacySaveMask)) == u32(eWeaponConditionLegacySaveMask));

// Deformed parts whose counterpart can still break: not broken yet, and allowed by the section.
inline u32 weapon_breakable_deformations(u32 conditionType, u32 conditionAvailable)
{
    u32 mask = 0;
    for (const SWeaponFaultBreakage& breakage : kWeaponFaultBreakages)
    {
        if ((conditionType & weapon_fault_bit(breakage.deformedId)) &&
            !(conditionType & weapon_fault_bit(breakage.brokenId)) &&
            (conditionAvailable & (1u << breakage.brokenId)))
        {
            mask |= weapon_fault_bit(breakage.deformedId);
        }
    }
    return mask;
}

// WEX1 also accepts duplicated legacy bits from containers written before legacy ownership was restored.
inline constexpr u32 weaponExtendedSaveChunkType = SaveExtensionChunkIds::WeaponExtended;
inline constexpr u16 weaponExtendedSaveChunkVersion = 1;

struct SWeaponExtendedSaveState
{
    u16 objectId{u16(-1)};
    u16 reserved{};
    u32 sectionChecksum{};
    u32 extendedMask{};
};

// WFL1: the fault accumulators. A record is written only when something is non-zero, so a
// fresh game adds nothing to the sidecar; wear travels as a 16-bit fraction of the way to the
// next deformation, or a quickload would hand the progress back.
inline constexpr u32 weaponFoulingSaveChunkType = SaveExtensionChunkIds::WeaponFouling;
inline constexpr u16 weaponFoulingSaveChunkVersion = 1;

struct SWeaponFoulingSaveState
{
    u16 objectId{u16(-1)};
    u16 reserved{};
    u32 sectionChecksum{};
    u16 fouling{};
    u16 stress{};
    u16 wear{};
    u16 foulingStage{};
};

// Which of its scopes is on a weapon: the base game's record says only that one is.
class ScopeOnWeapon final : public SaveComponents::State
{
public:
    ScopeOnWeapon(u8& place, const WeaponFit& fit) : m_place(place), m_fit(fit) {}

    void save_state(SaveComponents::Writer& record) const override
    {
        if (m_place)
            record.write(m_place);
    }
    void load_state(SaveComponents::Reader& record, u16 /*version*/) override
    {
        const u8 place = record.read<u8>();
        if (record.good())
            m_place = place < m_fit.scopes.size() ? place : u8(0);
    }

private:
    u8& m_place;
    const WeaponFit& m_fit;
};

class CWeapon : public CHudItemObject, public CShootingObject
{
    using inherited = CHudItemObject;

public:
    CWeapon();
    virtual ~CWeapon();

    // Generic
    virtual void Load(LPCSTR section) override;

    virtual bool net_Spawn(CSE_Abstract* DC) override;
    virtual void net_Destroy() override;
    virtual void net_Export(NET_Packet& P) override;

    virtual CWeapon* cast_weapon() override { return this; }
    virtual CWeaponMagazined* cast_weapon_magazined() { return 0; }
    // serialization
    virtual void save(NET_Packet& output_packet) override;
    virtual void load(IReader& input_packet) override;
    virtual bool net_SaveRelevant() override { return inherited::net_SaveRelevant(); }

    // What the weapons of the simulation keep beside their records, by their ids.
    static void CollectExtendedSaveState(
        xr_vector<SWeaponExtendedSaveState>& records, xr_vector<SWeaponFoulingSaveState>& foulingRecords);
    static bool EncodeExtendedSaveState(
        const xr_vector<SWeaponExtendedSaveState>& state, xr_vector<u8>& payload);
    static bool DecodeExtendedSaveState(
        const xr_vector<u8>& payload, xr_vector<SWeaponExtendedSaveState>& state);
    static bool StageExtendedSaveState(const xr_vector<SWeaponExtendedSaveState>& state);
    static bool StageFoulingSaveState(const xr_vector<SWeaponFoulingSaveState>& state);
    static void ClearExtendedSaveState();
    static void ForgetExtendedSaveState(const CSE_Abstract& serverObject);

    virtual void UpdateCL() override;
    virtual void shedule_Update(u32 dt) override;

    void renderable_Drawn() override;
    float GetHudFov();
    float GetHudAimFactor() const override { return m_zoom_params.m_fZoomRotationFactor; }
    float GetInertionFactor() override { return 1.f - m_zoom_params.m_fZoomRotationFactor; }
    bool HudMeetsObstacles() const override { return true; }
    bool HudShoots() const override { return GetState() == eFire || GetState() == eFire2; }
    bool need_renderable() override;

    virtual void render_item_ui() override;
    virtual bool render_item_ui_query() override;

    virtual void OnH_B_Chield() override;
    virtual void OnH_A_Chield() override;
    virtual void OnH_B_Independent(bool just_before_destroy) override;
    virtual void OnH_A_Independent() override;
    virtual void OnEvent(const GameEvent& event) override;

    virtual void Hit(SHit* pHDS) override;

    virtual void reinit() override;
    virtual void reload(LPCSTR section) override;
    virtual void create_physic_shell() override;
    virtual void activate_physic_shell() override;
    virtual void setup_physic_shell() override;

    virtual void SwitchState(u32 S) override;

    virtual void OnActiveItem() override;
    virtual void OnHiddenItem() override;
    virtual void SendHiddenItem() override; // same as OnHiddenItem but for client... (sends message to a server)...

public:
    virtual bool can_kill() const override;
    virtual CInventoryItem* can_kill(CInventory* inventory) const override;
    virtual const CInventoryItem* can_kill(const xr_vector<ObjectRef<const CGameObject>>& items) const override;
    virtual bool ready_to_kill() const override;
    virtual bool NeedToDestroyObject() const override;
    virtual ALife::_TIME_ID TimePassedAfterIndependant() const override;

protected:
    ALife::_TIME_ID m_dwWeaponIndependencyTime;

    virtual bool IsHudModeNow() override;

public:
    void signal_HideComplete();
    virtual bool Action(u16 cmd, u32 flags) override;

    enum EWeaponStates
    {
        eFire = eLastBaseState + 1,
        eFire2,
        eReload,
        eMisfire,
        eMagEmpty,
        eSwitch,
    };
    enum EWeaponSubStates
    {
        eSubstateReloadBegin = 0,
        eSubstateReloadInProcess,
        eSubstateReloadEnd,
    };
    enum
    {
        undefined_ammo_type = u8(-1)
    };

    IC BOOL IsValid() const { return iAmmoElapsed; }
    // Does weapon need's update?
    BOOL IsUpdating();

    BOOL IsMisfire() const;
    BOOL CheckForMisfire();
    u32 GetConditionType() const { return m_condition_type; }
    void BeginPristineView() override
    {
        inherited::BeginPristineView();
        m_pristine_faults = m_condition_type;
        m_pristine_fouling = m_fouling;
        // the parts' faults off, the chamber and magazine state kept
        m_condition_type &= ~kWeaponDisplayableFaultMask;
        m_fouling = 0;
    }
    void EndPristineView() override
    {
        m_condition_type = m_pristine_faults;
        m_fouling = m_pristine_fouling;
        inherited::EndPristineView();
    }
    void SetConditionType(u32 condition_type)
    {
        if (m_condition_type == condition_type)
            return;

        m_condition_type = condition_type;
    }
    bool HasConditionType(EWeaponConditionType condition_type) const
    {
        return (m_condition_type & condition_type) != 0;
    }

    // ---- fault rework accumulators ----
    u16 GetFouling() const { return m_fouling; }
    u16 GetStress() const { return m_stress; }
    u16 GetFoulingStage() const { return m_foulingStage; }
    float GetWearProgress() const { return m_wearProgress; }
    // 0..1 of the way to the next dirty fault: what the tooltip and the QA probes read.
    float GetFoulingRatio() const;
    // Rounds to the next dirty fault of this weapon, before the per-interval jitter.
    virtual float FoulingInterval() const { return 0.f; }
    // The bits a script cleared (a kit, the mechanic): the accumulators of that stage start over.
    void OnConditionFaultsCleared(u32 clearedMask);
    bool IsAmmoSuitable(const shared_str& item_section) { return IsNecessaryItem(item_section); }
    LPCSTR GetAmmoName() const
    {
        return m_ammoType < m_ammoTypes.size() ? m_ammoTypes[m_ammoType].c_str() : nullptr;
    }
    // The kind of ammunition of its magazine, by the place in `ammo_class`, whatever a launcher under the barrel holds.
    virtual u8 MagazineAmmoType() const { return m_ammoType; }
    shared_str MagazineAmmo() const
    {
        const u8 type = MagazineAmmoType();
        return type < m_fit.ammo.size() ? m_fit.ammo[type] : shared_str();
    }

    BOOL AutoSpawnAmmo() const { return m_weapon_def->auto_spawn_ammo; }
    bool IsTriStateReload() const { return m_weapon_def->tri_state_reload; }
    EWeaponSubStates GetReloadState() const { return (EWeaponSubStates)m_sub_state; }
    const WeaponDef& Definition() const { return *m_weapon_def; }

    // What a script changes of the numbers while it needs to. A save does not hold it, and it goes with the object.
    bool SetModifier(const shared_str& owner, combat::StatModifier modifier);
    bool ClearModifier(const shared_str& owner);
protected:
    // What it is, what was put on it since, and what it is put together of now.
    const WeaponDef* m_weapon_def{};
    xr_vector<const WeaponUpgradeDef*> m_installed;
    combat::WeaponModifiers m_modifiers;
    WeaponFit m_fit;
    // What is looked through now, by the addons on it; none without a scope.
    const ScopeDef* m_optic{};

    // a misfire happens, you'll need to rearm weapon
    bool bMisfire;
    u32 m_condition_type;

    // Fault rework accumulators, persisted in the WFL1 sidecar chunk and never in the frozen
    // 0.98b streams: rounds since the last cleaning, shots fired with a breakable deformation,
    // progress to the next deformation, dirty faults produced in this cleaning cycle, and the
    // fouling interval in force (0 = not drawn yet).
    u16 m_fouling{};
    u32 m_pristine_faults{};
    u16 m_pristine_fouling{};
    u16 m_stress{};
    u16 m_foulingStage{};
    float m_wearProgress{};
    float m_foulingTarget{};

    void PackFoulingState(SWeaponFoulingSaveState& record) const;
    void ApplyFoulingState(const SWeaponFoulingSaveState& record);
    void RestoreFoulingState(u16 objectId, u32 sectionChecksum, pcstr sectionName);
    void ParkFoulingState();

    virtual bool AllowBore();

public:
    u8 m_sub_state; // Alundaio: made public

    bool IsGrenadeLauncherAttached() const;
    bool IsScopeAttached() const;
    bool IsSilencerAttached() const;

    virtual bool GrenadeLauncherAttachable();
    virtual bool ScopeAttachable();
    virtual bool SilencerAttachable();
    // An addon this weapon takes, mounted one or not (CanAttach also wants the place free).
    bool AddonFits(PIItem addon);

    ALife::EWeaponAddonStatus get_GrenadeLauncherStatus() const;
    ALife::EWeaponAddonStatus get_ScopeStatus() const;
    ALife::EWeaponAddonStatus get_SilencerStatus() const;
    virtual bool UseScopeTexture() { return true; };
    //обновление видимости для косточек аддонов
    void UpdateAddonsVisibility();
    void UpdateHUDAddonsVisibility();
    //инициализация свойств присоединенных аддонов
    virtual void InitAddons();

    void on_b_hud_detach() override;

    // The names of the addons and their places on the icon of the weapon.
    int GetScopeX() const { return ChosenScope().x; }
    int GetScopeY() const { return ChosenScope().y; }
    int GetSilencerX() const { return m_fit.silencer.x; }
    int GetSilencerY() const { return m_fit.silencer.y; }
    int GetGrenadeLauncherX() const { return m_fit.launcher.x; }
    int GetGrenadeLauncherY() const { return m_fit.launcher.y; }
    const shared_str& GetScopeName() const { return ChosenScope().name; }
    const shared_str& GetSilencerName() const { return m_fit.silencer.name; }
    const shared_str& GetGrenadeLauncherName() const { return m_fit.launcher.name; }
    u8 GetAddonsState() const { return m_flagsAddOnState; };
    void SetAddonsState(u8 st) { m_flagsAddOnState = st; } // dont use!!! for buy menu only!!!
protected:
    //состояние подключенных аддонов
    u8 m_flagsAddOnState;

    // The scope that is on the weapon, or would be; one without a name when there is none.
    const ScopeMount& ChosenScope() const;
    // The place on the weapon a scope of this section takes; none: the end of the list.
    size_t ScopePlace(const shared_str& name) const;
    const ScopeDef* FittedScope() const;
    // The field of view of the scope that is on.
    virtual float ScopeZoom(const ScopeDef& scope) const;

    // Works the numbers and the fit out anew, by the section and all that was put on.
    void Refit();
    void TakeNumbers();
    // A zoom and the speed of a grenade that scripts have changed stay above nothing.
    float Sane(float value) const { return m_modifiers.empty() ? value : std::max(value, 1.f); }
    // The rounds of the fit are the ones it is loaded with.
    virtual void TakeAmmoTypes();
    virtual void TakeFirstAmmoType();
    virtual void PutOn(const WeaponUpgradeDef& upgrade);

protected:
    struct SZoomParams
    {
        bool m_bIsZoomModeNow; //когда режим приближения включен
        float m_fCurrentZoomFactor; //текущий фактор приближения

        // Magnifications of the iron sight and of the scope, with the word of the upgrades.
        float m_fIronSightZoomFactor{};
        float m_fScopeZoomFactor{};

        float m_fZoomRotationFactor;

        // Of the scope that is on.
        bool m_bUseDynamicZoom{};
        shared_str m_sUseZoomPostprocess;
        shared_str m_sUseBinocularVision;
        CBinocularsVision* m_pVision;
        CNightVisionEffector* m_pNight_vision;

    } m_zoom_params;

    float m_fRTZoomFactor{}; // run-time zoom factor
    CUIWindow* m_UIScope;
    UISurface m_scope_surface;
    // The window's name in scopes.xml.
    shared_str m_reticle;

    void ResolveSights();
    void SetReticle(const shared_str& reticle);

public:
    IC bool IsZoomEnabled() const { return m_stats.zoom; }
    void ZoomInc();
    void ZoomDec();
    virtual void OnZoomIn();
    virtual void OnZoomOut();
    IC bool IsZoomed() const { return m_zoom_params.m_bIsZoomModeNow; };
    CUIWindow* ZoomTexture();

    bool ZoomHideCrosshair() { return m_weapon_def->crosshair_hidden_in_zoom || ZoomTexture(); }
    IC float GetZoomFactor() const { return m_zoom_params.m_fCurrentZoomFactor; }
    IC void SetZoomFactor(float f) { m_zoom_params.m_fCurrentZoomFactor = f; }
    virtual float CurrentZoomFactor();
    //показывает, что оружие находится в соостоянии поворота для приближенного прицеливания
    bool IsRotatingToZoom() const { return (m_zoom_params.m_fZoomRotationFactor < 1.f); }
    virtual u8 GetCurrentHudOffsetIdx() override;

    virtual float OwnWeight() const override;
    virtual u32 OwnCost() const override;

public:
    virtual EHandDependence HandDependence() const override { return EHandDependence(m_weapon_def->hands); }
    bool IsSingleHanded() const override { return m_weapon_def->single_handed; }
public:
    IC LPCSTR strap_bone0() const { return m_weapon_def->strap_bones[0].c_str(); }
    IC LPCSTR strap_bone1() const { return m_weapon_def->strap_bones[1].c_str(); }
    IC void strapped_mode(bool value) { m_strapped_mode = value; }
    IC bool strapped_mode() const { return m_strapped_mode; }
protected:
    bool m_strapped_mode;

private:
    firedeps m_current_firedeps;

    void put_in_hands(bool pose_now);
    void settle_in_hands();
    u32 m_followed_frame{u32(-1)};

public:
    // In its turn it goes along with the hands of the last pose, which scripts and AI may read; it settles in them, with its
    // sounds, once the jobs have made the next one. Whoever needs that in every frame asks for it: once a frame is enough.
    void follow_hands();

protected:
    virtual void UpdateFireDependencies_internal();
    virtual void UpdatePosition(const Fmatrix& transform); //.
    virtual void UpdateXForm() override;
    virtual void UpdateHudAdditonal(Fmatrix&) override;
    IC void UpdateFireDependencies()
    {
        if (dwFP_Frame == Device.dwFrame)
            return;
        UpdateFireDependencies_internal();
    };

public:
    // The muzzle and the barrel in the pose the holder is in, whoever he is: at any time on the thread of the game, worked
    // out when somebody asks and once a frame. On his back it points where it hangs.
    IC const Fvector& get_LastFP()
    {
        UpdateFireDependencies();
        return m_current_firedeps.vLastFP;
    }
    IC const Fvector& get_LastFP2()
    {
        UpdateFireDependencies();
        return m_current_firedeps.vLastFP2;
    }
    IC const Fvector& get_LastFD()
    {
        UpdateFireDependencies();
        return m_current_firedeps.vLastFD;
    }
    IC const Fvector& get_LastSP()
    {
        UpdateFireDependencies();
        return m_current_firedeps.vLastSP;
    }

    virtual const Fvector& get_CurrentFirePoint() override { return get_LastFP(); }
    virtual const Fvector& get_CurrentFirePoint2() { return get_LastFP2(); }
    virtual const Fmatrix& get_ParticlesXFORM() override
    {
        UpdateFireDependencies();
        return m_current_firedeps.m_FireParticlesXForm;
    }
    virtual void ForceUpdateFireParticles() override;

protected:
    virtual void SetDefaults();

    virtual bool MovingAnimAllowedNow() override;
    virtual void OnStateSwitch(u32 S, u32 oldState) override;
    virtual void OnAnimationEnd(u32 state) override;
    bool Listens(u16 cmd) const override;
    bool TapCounts(u16 cmd) const override;
    bool StateOutlivesMotion(u32 state) const override
    {
        return state == eFire || state == eFire2 || CHudItem::StateOutlivesMotion(state);
    }
    bool ActTakesWholeMotion(u32 state) const override { return state == eReload; }
    bool StateSnapsIn(u32 state) const override { return state == eFire || state == eFire2; }

    //трассирование полета пули
    virtual void FireTrace(const combat::Line& line);
    // The hands that aim it, if there are any.
    combat::IWeaponMount* hands();
    // The line its shots leave along now: where the hands aim, or where its own barrel points when there are none.
    combat::Line LineOfFire();
    virtual float GetWeaponDeterioration();

    virtual void FireStart() override { CShootingObject::FireStart(); }
    virtual void FireEnd() override;

    virtual void Reload();
    void StopShooting();

    // обработка визуализации выстрела
    virtual void OnShot(){};
    virtual void AddShotEffector();
    virtual void RemoveShotEffector();
    virtual void ClearShotEffector();
    virtual void StopShotEffector();

public:
    float GetBaseDispersion(float cartridge_k);
    float GetFireDispersion(bool with_cartridge, bool for_crosshair = false);
    virtual float GetFireDispersion(float cartridge_k, bool for_crosshair = false);
    virtual int ShotsFired() { return 0; }
    virtual int GetCurrentFireMode() { return 1; }
    //параметы оружия в зависимоти от его состояния исправности
    float GetConditionMisfireProbability() const;
    virtual float GetConditionToShow() const override;

    // What the item comparison reads (interface\sources\ItemCompare.cpp): the weapon as it fires now, its
    // upgrades in. Angles in radians.
    struct SCompareStats
    {
        float damage{}; // the master's hit power times the k_hit of the first ammunition
        float damage_heavy{}; // a knife's second attack
        float rpm{};
        float dispersion{};
        float recoil{};
        float aim_time{};
        float bullet_speed{};
        float wear{}; // condition_shot_dec
        int magazine{};
    };
    virtual SCompareStats CompareStats() const;

protected:
    // The wear every interval between two faults is divided by, always that of a single shot: the wear of a queue
    // would move the interval inside a burst.
    float ScaledDeterioration() const { return (_max(0.f, m_stats.wear) + 0.0001f) * 1000.f; }

public:
    float GetMisfireStartCondition() const { return m_stats.misfire.starts(); }
    float GetMisfireEndCondition() const { return m_stats.misfire.ends(); }

protected:
    //для отдачи оружия
    Fvector m_vRecoilDeltaAngle;

protected:
    //для второго ствола
    void StartFlameParticles2();
    void StopFlameParticles2();
    void UpdateFlameParticles2();

protected:
    //объект партиклов для стрельбы из 2-го ствола
    CParticlesObject* m_pFlameParticles2;

protected:
    int GetAmmoCount(u8 ammo_type) const;
    bool UsesAmmoBelt() const;
    CWeaponAmmo* GetAmmoForReload(const shared_str& ammo_section) const;

public:
    IC int GetAmmoElapsed() const { return /*int(m_magazine.size())*/ iAmmoElapsed; }
    virtual int GetAmmoMagSize() const { return m_stats.magazine; }
    int GetSuitableAmmoTotal(bool use_item_to_spawn = false) const;

    void SetAmmoElapsed(int ammo_count);

    virtual void OnMagazineEmpty();
    void SpawnAmmo(u32 boxCurr = 0xffffffff, LPCSTR ammoSect = nullptr, u32 ParentID = 0xffffffff);
    bool SwitchAmmoType(u32 flags);

    virtual float Get_PDM_Base() const { return m_stats.unsteadiness.standing; }
    virtual float Get_PDM_Vel_F() const { return m_stats.unsteadiness.moving; }
    virtual float Get_PDM_Accel_F() const { return m_stats.unsteadiness.accelerating; }
    virtual float Get_PDM_Crouch() const { return m_stats.unsteadiness.crouching; }
    virtual float Get_PDM_Crouch_NA() const { return m_stats.unsteadiness.crouching_still; }
    virtual float GetCrosshairInertion() const { return m_weapon_def->crosshair_inertion; }
    float GetFirstBulletDisp() const { return m_weapon_def->first_bullet_dispersion; }
protected:
    int iAmmoElapsed; // ammo in magazine, currently

    bool m_bAmmoWasSpawned;

    virtual bool IsNecessaryItem(const shared_str& item_sect) override;

public:
    xr_vector<shared_str> m_ammoTypes;

    // The place of the scope that is on.
    u8 m_cur_scope;
    ScopeOnWeapon m_kept_scope{m_cur_scope, m_fit};

    // What the bones of the model in the hands were last set by, so that a frame costs one comparison.
    struct FitBones
    {
        const void* model{};
        u8 magazine{};
        u8 scope{};
        bool scope_on{};
        bool sighted{};
        bool operator==(const FitBones&) const = default;
    } m_fit_bones;

    void UpdateFitBones();
    void ResetFitBones();
    void ShowFitBones();
    void SetFitBoneVisible(const shared_str& bone_name, BOOL visible);

    u8 m_ammoType;
    u8 m_set_next_ammoType_on_reload;
    // Multitype ammo support
    xr_vector<CCartridge> m_magazine;
    CCartridge m_DefaultCartridge;
    float m_fCurrentCartirdgeDisp;
    float m_nearwall_last_hud_fov;

    bool unlimited_ammo() const;
    IC bool can_be_strapped() const { return m_weapon_def->can_be_strapped; }

    float GetMagazineWeight(const decltype(m_magazine)& mag) const;

protected:
    u32 m_ef_main_weapon_type;
    u32 m_ef_weapon_type;

public:
    virtual u32 ef_main_weapon_type() const override;
    virtual u32 ef_weapon_type() const override;

    //Alundaio
    int GetAmmoCount_forType(shared_str const& ammo_type) const;
    virtual void set_ef_main_weapon_type(u32 type) { m_ef_main_weapon_type = type; };
    virtual void set_ef_weapon_type(u32 type) { m_ef_weapon_type = type; };
    virtual void SetAmmoType(u8 type) { m_ammoType = type; };
    u8 GetAmmoType() { return m_ammoType; }
    //-Alundaio

public:
    virtual void modify_holder_params(float& range, float& fov) const override;
    virtual bool use_crosshair() const { return true; }
    bool show_crosshair();
    bool show_indicators();
    virtual BOOL ParentIsActor() override;

private:
    void UpdateScopeDofRadius();
    void ResetScopeDofRadius();

protected:
    virtual bool install_upgrade_impl(LPCSTR section, bool test) override;

public:
    // Whether a bullet from afar may hit the actor.
    float hit_probability() const { return m_weapon_def->far_hit_chance; }

private:
    bool m_bRememberActorNVisnStatus;

public:
    bool GetRememberActorNVisnStatus() { return m_bRememberActorNVisnStatus; };
    virtual void EnableActorNVisnAfterZoom();

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
