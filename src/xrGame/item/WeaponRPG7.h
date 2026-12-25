#pragma once

#include "item/WeaponCustomPistol.h"
#include "item/RocketLauncher.h"
#include "item/WeaponMagazined.h"

class CSE_Abstract;
class ScopeDef;
struct GameEvent;
namespace combat { struct Line; }

class CWeaponRPG7 : public CWeaponCustomPistol, public CRocketLauncher
{
    using inherited = CWeaponCustomPistol;

public:
    CWeaponRPG7();
    ~CWeaponRPG7() override;

    bool net_Spawn(CSE_Abstract* DC) override;
    void OnStateSwitch(u32 S, u32 oldState) override;
    void OnEvent(const GameEvent& event) override;
    void ReloadMagazine() override;
    void Load(LPCSTR section) override;
    pcstr shot_rule() const override { return "launch"; }
    void switch2_Fire() override;
    void FireTrace(const combat::Line& line) override;
    void on_a_hud_attach() override;

    void FireStart() override;
    void SwitchState(u32 S) override;

    void UpdateMissileVisibility();
    void UnloadMagazine(bool spawn_ammo = true) override;

protected:
    bool AllowBore() override;
    void PlayAnimReload() override;

    float ScopeZoom(const ScopeDef& scope) const override;

private:
    // What the section says beside a weapon.
    struct Def
    {
        Def(const CInifile& ini, const shared_str& section);

        shared_str rocket;
        float zoom;
    };
    const Def* m_rocket_def{};

    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazined);
};
