#pragma once

#include "WeaponCustomPistol.h"

class CUIFrameWindow;
class CUIStatic;
class CBinocularsVision;

class CWeaponBinoculars : public CWeaponCustomPistol
{
private:
    using inherited = CWeaponCustomPistol;

protected:
    bool m_bVision;

public:
    CWeaponBinoculars();
    ~CWeaponBinoculars() override;

    void Load(LPCSTR section) override;

    void OnZoomIn() override;
    void OnZoomOut() override;
    void ZoomInc() override;
    void ZoomDec() override;
    void net_Destroy() override;
    bool net_Spawn(CSE_Abstract* DC) override;
    bool can_kill() const override;
    void save(NET_Packet& output_packet) override;
    void load(IReader& input_packet) override;

    bool Action(u16 cmd, u32 flags) override;
    void UpdateCL() override;
    void render_item_ui() override;
    bool render_item_ui_query() override;
    bool use_crosshair() const override { return false; }
    bool HudMeetsObstacles() const override { return false; }
    bool GetBriefInfo(II_BriefInfo& info) override;
    void net_Relcase(IGameObject* object) override;
    bool hears_farewells() override { return true; }

protected:
    CBinocularsVision* m_binoc_vision;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CWeaponMagazined);
};
