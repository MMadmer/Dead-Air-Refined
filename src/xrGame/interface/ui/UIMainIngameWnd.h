#pragma once
#include "object/HudSound.h"
#include "object/condition/Vitals.h"
#include "xrUICore/Windows/UIWindow.h"

class CUIStatic;
class CUIXml;

class CUIPdaMsgListItem;
class CUIZoneMap;
class CUIScrollView;
struct GAME_NEWS_DATA;
class CMissile;
class CInventoryItem;
class CUIHudStatesWnd;
class CUIMotionIcon;
class CUIArtefactPanel;

class CUIMainIngameWnd final : public CUIWindow
{
public:
    CUIMainIngameWnd();
    ~CUIMainIngameWnd() override;

    virtual void Init();
    void Draw() override;
    void Update() override;

    pcstr GetDebugType() override { return "CUIMainIngameWnd"; }

protected:
    CUIStatic* UIStaticDiskIO{};
    CUIStatic* UIStaticQuickHelp{};
    CUIMotionIcon* UIMotionIcon{};
    CUIZoneMap* UIZoneMap{};

    CUIHudStatesWnd* m_ui_hud_states{};

    CUIStatic* m_ind_bleeding{};
    CUIStatic* m_ind_radiation{};
    CUIStatic* m_ind_starvation{};
    CUIStatic* m_ind_weapon_broken{};
    CUIStatic* m_ind_helmet_broken{};
    CUIStatic* m_ind_outfit_broken{};
    CUIStatic* m_ind_overweight{};

public:
    CUIStatic* m_ind_boost_psy{};
    CUIStatic* m_ind_boost_radia{};
    CUIStatic* m_ind_boost_chem{};
    CUIStatic* m_ind_boost_wound{};
    CUIStatic* m_ind_boost_weight{};
    CUIStatic* m_ind_boost_health{};
    CUIStatic* m_ind_boost_power{};
    CUIStatic* m_ind_boost_rad{};

    CUIArtefactPanel* UIArtefactPanel{};

    [[nodiscard]]
    bool IsZoneMapShown();
    void ShowZoneMap(bool status);
    void DrawZoneMap();
    void UpdateZoneMap();

    void DrawMainIndicatorsForInventory();

    void OnSectorChanged(IRender_Sector::sector_id_t sector);

    xr_vector<CUIStatic*> m_quick_slots_icons;
    xr_vector<CUIStatic*> m_quick_slots_texts;

protected:
    // What the quick slots show now: they are made again when one of these is another.
    struct QuickSlotsState
    {
        u32 inventory{};
        u32 texts{u32(-1)};
        bool gamepad{};
        string32 slots[4]{};

        bool operator==(const QuickSlotsState&) const = default;
    };
    QuickSlotsState m_quick_slots_state;

    // 5 статиков для отображения иконок:
    // - сломанного оружия(only mp)
    // - радиации
    // - ранения
    // - голода
    // - усталости
    CUIStatic* UIWeaponJammedIcon{};
    CUIStatic* UIInvincibleIcon{};
    CUIStatic* UIArtefactIcon{};

    CUIScrollView* m_UIIcons{};

public:
    // Енумы соответсвующие предупреждающим иконкам
    enum EWarningIcons
    {
        ewiAll = 0,
        ewiWeaponJammed,
        //		ewiRadiation,
        //		ewiWound,
        //		ewiStarvation,
        //		ewiPsyHealth,
        //		ewiSleep,
        ewiInvincible,
        ewiArtefact,
    };

    // Задаем цвет соответствующей иконке
    void SetWarningIconColor(EWarningIcons icon, const u32 cl);
    void TurnOffWarningIcon(EWarningIcons icon);

    // Пороги изменения цвета индикаторов, загружаемые из system.ltx
    using Thresholds = xr_map<EWarningIcons, xr_vector<float>>;
    using Thresholds_it = Thresholds::iterator;
    Thresholds m_Thresholds;

    // Енум перечисления возможных мигающих иконок
    enum EFlashingIcons
    {
        efiPdaTask = 0,
        efiMail
    };

    void SetFlashIconState_(EFlashingIcons type, bool enable);

    void AnimateContacts(bool b_snd);
    HUD_SOUND_ITEM m_contactSnd;

    void ReceiveNews(const GAME_NEWS_DATA* news);
    void UpdateMainIndicators();
    void UpdateBoosterIndicators(const vitals::Medicines& influences);

protected:
    void UpdateQuickSlots();
    void DrawQuickSlotKeys() const;
    void SetWarningIconColorUI(CUIStatic* s, const u32 cl);
    void InitFlashingIcons(CUIXml* node);
    void DestroyFlashingIcons();
    void UpdateFlashingIcons();

    // first - иконка, second - анимация
    using FlashingIcons = xr_map<EFlashingIcons, CUIStatic*>;
    FlashingIcons m_FlashingIcons;

    // Отображение подсказок при наведении прицела на объект
    void RenderQuickInfos();
    // What the tip on the screen is of, says, and in which language.
    ObjectHandle m_tip_object;
    shared_str m_tip;
    u32 m_tip_language{};

public:
    CUIMotionIcon* MotionIcon() { return UIMotionIcon; }
    void OnConnected();
    void reset_ui();

protected:
    CUIStatic* UIPickUpItemIcon{};

    float m_iPickUpItemIconX;
    float m_iPickUpItemIconY;
    float m_iPickUpItemIconWidth;
    float m_iPickUpItemIconHeight;

    void UpdatePickUpItem(const CInventoryItem* item);

public:
#ifdef DEBUG
    void draw_adjust_mode();
#endif
};
