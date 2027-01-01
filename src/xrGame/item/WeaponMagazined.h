#pragma once

#include "item/Weapon.h"
#include "object/HudSound.h"
#include "xrSound/SoundTypes.h"

#include <optional>
#include <span>
#include "base/combat/WeaponMount.h"
#include "object/item_brief.h"
#include "base/weapon_def.h"
#include "base/inventory_space.h"

class CMotionDef;
class CSE_Abstract;

//размер очереди считается бесконечность
//заканчиваем стрельбу, только, если кончились патроны
#define WEAPON_ININITE_QUEUE -1

// Which of its modes of fire a weapon is set to: the field of the entity is 0 for the first one and for none chosen yet.
class ChosenFireMode final : public SaveComponents::State
{
public:
    ChosenFireMode(int& mode, const WeaponFit& fit) : m_mode(mode), m_fit(fit) {}

    void save_state(SaveComponents::Writer& record) const override
    {
        if (m_mode + 1 < int(m_fit.fire_modes.size()))
            record.write(u8(m_mode));
    }
    void load_state(SaveComponents::Reader& record, u16 /*version*/) override
    {
        const u8 mode = record.read<u8>();
        if (record.good() && mode < m_fit.fire_modes.size())
            m_mode = mode;
    }

private:
    int& m_mode;
    const WeaponFit& m_fit;
};

class CWeaponMagazined : public CWeapon
{
private:
    using inherited = CWeapon;

protected:
    //звук текущего выстрела
    shared_str m_sSndShotCurrent;

    // What the creatures take its noises for, whatever it does.
    ESoundTypes m_sound_kind;

    // A sound of a weapon: the key of a section that names it, what the code calls it and what noise it is.
    struct SoundLine
    {
        pcstr key;
        pcstr alias;
        ESoundTypes noise;
        pcstr rule{};
        bool optional{};
        bool exclusive{true};
        // Made of several sounds, played over the one before.
        bool layered{};
        // The shot itself: of the weapon's own rule, with what its rule has it heard with.
        bool shot{};
    };
    // Takes the sounds a section names, the weapon's own one or an upgrade's, in place of the ones there were. Returns
    // whether it names any; a test takes nothing.
    virtual bool TakeSounds(const shared_str& section, bool test);
    bool ReadSounds(std::span<const SoundLine> lines, const shared_str& section, bool test);

    bool m_sounds_enabled;

protected:
    virtual void OnMagazineEmpty() override;

    virtual void switch2_Idle();
    virtual void switch2_Fire();
    virtual void switch2_Empty();
    virtual void switch2_Reload();
    virtual void switch2_Hiding();
    virtual void switch2_Hidden();
    virtual void switch2_Showing();

    virtual void OnShot() override;

    virtual void OnEmptyClick();

    virtual void OnAnimationEnd(u32 state) override;
    void OnStateAct(u32 state) override;
    bool Listens(u16 cmd) const override;
    virtual void OnStateSwitch(u32 S, u32 oldState) override;

    bool TryReload();

protected:
    virtual void ReloadMagazine();

    virtual void state_Fire(float dt);
    // The pause after the shot being fired, by the mode of fire and by what is wrong with the weapon.
    float IntervalAfterShot();
    virtual void state_MagEmpty(float dt);
    virtual void state_Misfire(float dt);

public:
    CWeaponMagazined(ESoundTypes eSoundType = SOUND_TYPE_WEAPON_SUBMACHINEGUN);
    virtual ~CWeaponMagazined();

    virtual void Load(LPCSTR section) override;
    virtual CWeaponMagazined* cast_weapon_magazined() override { return this; }
    virtual void SetDefaults() override;
    virtual void FireStart() override;
    virtual void FireEnd() override;
    virtual void Reload() override;

    virtual void UpdateCL() override;
    virtual bool net_Spawn(CSE_Abstract* DC) override;
    virtual void net_Destroy() override;
    virtual void net_Export(NET_Packet& P) override;

    virtual void OnH_A_Chield() override;

    virtual bool Attach(PIItem pIItem, bool b_send_event) override;
    virtual bool Detach(const char* item_section_name, bool b_spawn_item) override;
    virtual bool CanAttach(PIItem pIItem) override;
    virtual bool CanDetach(const char* item_section_name) override;

    virtual void InitAddons() override;

    virtual bool Action(u16 cmd, u32 flags) override;
    [[nodiscard]] bool HaveAmmoInMagazine() const;
    virtual void UnloadMagazine(bool spawn_ammo = true);
    // Of the player's own hands on the magazine in his inventory.
    void PlayUnloadSound();

    ItemBrief Brief() const override;
    ItemBrief::Kinds CarriedOf(const xr_vector<shared_str>& ammunition) const;

public:
    // For those who fire as many rounds as they decide themselves, whatever the mode is.
    virtual void SetQueueSize(int size);
    // The most rounds of one pull of the trigger.
    int GetQueueSize() const { return m_asked_queue.value_or(GetCurrentFireMode()); }
    virtual bool StopedAfterQueueFired() { return m_bStopedAfterQueueFired; }
    virtual void StopedAfterQueueFired(bool value) { m_bStopedAfterQueueFired = value; }
    virtual float GetFireDispersion(float cartridge_k, bool for_crosshair = false) override;

protected:
    //количество реально выстреляных патронов
    int m_iShotNum;
    // The line of the first shot of the queue.
    combat::Line m_first_line;
    //флаг того, что мы остановились после того как выстреляли
    //ровно столько патронов, сколько было задано в GetQueueSize()
    bool m_bStopedAfterQueueFired;
    //флаг того, что хотя бы один выстрел мы должны сделать
    //(даже если очень быстро нажали на курок и вызвалось FireEnd)
    bool m_bFireSingleShot;
    // Of the modes of the fit.
    int m_iCurFireMode{};
    ChosenFireMode m_kept_fire_mode{m_iCurFireMode, m_fit};
    // The queue asked for in place of the one of the mode.
    std::optional<int> m_asked_queue;
    // The magazine is being filled up with the rounds it already holds.
    bool m_ammo_type_locked{};

    virtual bool HasDetachableMagazine() const { return m_weapon_def->detachable_magazine; }
    void PutOn(const WeaponUpgradeDef& upgrade) override;

public:
    virtual void OnZoomIn() override;
    virtual void OnZoomOut() override;
    void OnNextFireMode();
    void OnPrevFireMode();
    bool HasFireModes() const { return m_fit.fire_modes.size() > 1; }

    int GetCurrentFireMode() const override
    {
        //AVO: fixed crash due to original GSC assumption that CWeaponMagazined will always have firemodes specified in configs.
        if (!m_fit.fire_modes.empty())
            return m_fit.fire_modes[m_iCurFireMode];
        return 1;
    }

    virtual void save(NET_Packet& output_packet) override;
    virtual void load(IReader& input_packet) override;

protected:
    virtual bool install_upgrade_impl(LPCSTR section, bool test) override;

    virtual bool AllowFireWhileWorking() { return false; }
    //виртуальные функции для проигрывания анимации HUD
    virtual void PlayAnimShow();
    virtual void PlayAnimHide();
    virtual void PlayAnimReload();
    virtual void PlayAnimIdle() override;
    virtual void PlayAnimShoot();
    virtual void PlayReloadSound();
    // One a weapon may go without.
    void PlayOptionalSound(pcstr alias);
    virtual void PlayAnimAim();

    virtual int ShotsFired() override { return m_iShotNum; }
    virtual float GetWeaponDeterioration() override;
    void TryAddConditionFailure();
    // The fault rework, the pieces of TryAddConditionFailure.
    float FoulingInterval() const override;
    bool FoulingPossible() const;
    bool FaultCandidate(u32 conditionId) const;
    u32 PickFoulingFault() const;
    u32 PickDeformationFault() const;
    u32 PickBreakageFault(u32 breakableMask) const;
    bool AddConditionFault(u32 conditionId);

    void OnFireModeChanged();

    //Alundaio: LAYERED_SND_SHOOT
    HUD_SOUND_COLLECTION_LAYERED m_layered_sounds;
    // The rule its shots are of.
    [[nodiscard]] virtual pcstr shot_rule() const;
    //-Alundaio

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeapon);
};
