// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Hud.h"

class CUIArtefactPanel;
class CUIHudStatesWnd;
class CUIItemIcon;
class CUIScrollView;
class CUIStatic;
class CUIXml;
class CUIZoneMap;

// The HUD: maingame.xml. What an interface leaves out of it is not told; what a module adds to its nodes is drawn with it.
class CUIMainIngameWnd final : public CUIWindow
{
public:
    CUIMainIngameWnd();
    ~CUIMainIngameWnd() override;

    void Init();
    void Update() override;
    void Draw() override;

    pcstr GetDebugType() override { return "CUIMainIngameWnd"; }

    // For scripts; lasts until the HUD is seen again.
    [[nodiscard]] bool IsZoneMapShown() const { return m_map_shown; }
    void ShowZoneMap(bool status) { m_map_shown = status; }

    // What stays in sight in the windows that take the place of the HUD: the quick slots, the medicines and the anomalies.
    void DrawMainIndicatorsForInventory();

    enum EFlashingIcons
    {
        efiPdaTask = 0,
        efiMail,
        efiCount
    };
    void SetFlashIconState_(EFlashingIcons type, bool enable);

private:
    class Blood;
    class QuickKey;

    // What troubles him; a layout has a place for none, some or all.
    struct SSign
    {
        CUIStatic* icon{};
        Blood* blood{};
    };
    // The sign of a medicine that works and how long it still does.
    struct SBoost
    {
        CUIStatic* icon{};
        CUIStatic* time{};
        u32 color{};
        bool ends{};
    };
    struct SNamedBoost
    {
        shared_str name;
        SBoost boost; // of no icon: the layout has no room for it
    };
    // A round sign that a script shows: the ring is as full as it is bad.
    struct SScriptSign
    {
        shared_str name;
        CUIStatic* icon{};
        CUIStatic* ring{};
    };
    struct SQuickSlot
    {
        CUIItemIcon* icon{};
        CUIStatic* count{};
        QuickKey* key{};
    };

    void InitSigns(CUIXml& xml);
    void InitBoosts(CUIXml& xml);
    SBoost MakeBoost(CUIXml& xml, pcstr node);
    SBoost MakeNamedBoost(const ui::HudNamedBoost& boost);
    void InitScriptSigns(CUIXml& xml);
    void InitQuickSlots(CUIXml& xml);
    void InitFlashingIcons(CUIXml& xml);

    void ShowSigns(const std::array<ui::HudDegree, size_t(ui::HudSign::Count)>& signs);
    void ShowBoosts(const std::array<ui::HudBoostView, size_t(ui::HudBoost::Count)>& boosts);
    void ShowNamedBoosts(const xr_vector<ui::HudNamedBoost>& boosts);
    static void ShowBoost(SBoost& boost, int left, int whole);
    void ShowScriptSigns(const xr_vector<ui::HudScriptSign>& signs);
    void LayEffects();
    void ShowQuickSlots();
    void ShowInvincible(bool invincible);
    void ShowDisk();

    CUIZoneMap* m_zone_map{};
    CUIHudStatesWnd* m_states{};
    CUIArtefactPanel* m_belt{};
    CUIScrollView* m_icons{};
    CUIStatic* m_invincible{}; // lies in the list of icons while it is seen
    CUIStatic* m_disk{};
    float m_disk_at{-1.f};     // when a file was opened last

    std::array<SSign, size_t(ui::HudSign::Count)> m_signs;
    std::array<SBoost, size_t(ui::HudBoost::Count)> m_boosts;
    xr_vector<SNamedBoost> m_named_boosts; // those that were shown
    xr_vector<SScriptSign> m_script_signs;
    float m_boosts_right{}, m_boosts_step{}; // they stand together at this edge; 0: each has a place of its own
    xr_vector<SQuickSlot> m_quick;
    std::array<CUIStatic*, efiCount> m_flashing{};

    u32 m_texts{u32(-1)};
    int m_kept{}; // free of the screen along its edges
    bool m_map_shown{true};
    ui::Binder m_binder;
};
