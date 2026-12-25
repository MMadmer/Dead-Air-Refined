#pragma once
#include "xrEngine/ObjectRef.h"
#include "xrUICore/Windows/UIWindow.h"

class CInventoryItem;
class CUIStatic;
class CUIItemIcon;
class CUIScrollView;
class CUIProgressBar;
class CUIConditionParams;
class CUIWpnParams;
class CUIArtefactParams;
class CUIFrameWindow;
class UIInvUpgPropertiesWnd;
class CUIOutfitInfo;
class CUIBoosterInfo;
class CUICellItem;

extern const char* const fieldsCaptionColor;

class CUIItemInfo final : public CUIWindow
{
private:
    using inherited = CUIWindow;
    struct _desc_info
    {
        CGameFont* pDescFont;
        u32 uDescClr;
        bool bShowDescrText;
    };
    _desc_info m_desc_info;
    // The panel is shown for as long as its window is, and the item may be released meanwhile.
    ObjectRef<CInventoryItem> m_pInvItem;

public:
    CUIItemInfo();
    ~CUIItemInfo() override;

    pcstr GetDebugType() override { return "CUIItemInfo"; }

    void Update() override;

    CInventoryItem* CurrentItem() const { return m_pInvItem; }
    void InitItemInfo(Fvector2 pos, Fvector2 size, LPCSTR xml_name);
    bool InitItemInfo(cpcstr xml_name);
    void InitItem(CUICellItem* pCellItem, CInventoryItem* pCompareItem = nullptr,
        u32 item_price = u32(-1), pcstr trade_tip = nullptr);

    void TryAddConditionInfo(CInventoryItem& pInvItem, CInventoryItem* pCompareItem);
    bool TryAddWpnInfo(CInventoryItem& pInvItem, CInventoryItem* pCompareItem);
    bool TryAddArtefactInfo(CInventoryItem& pInvItem);
    bool TryAddOutfitInfo(CInventoryItem& pInvItem, CInventoryItem* pCompareItem);
    void TryAddUpgradeInfo(CInventoryItem& pInvItem);
    void TryAddBoosterInfo(CInventoryItem& pInvItem);

    void Draw() override;
    bool m_b_FitToHeight;
    u32 delay;

    CUIFrameWindow* UIBackground;
    CUIStatic* UIName;
    CUIStatic* UIWeight;
    CUIStatic* UICost;
    CUIStatic* UITradeTip;
    CUIScrollView* UIDesc;
    bool m_complex_desc;

    CUIConditionParams* UIConditionWnd;
    CUIWpnParams* UIWpnParams;
    CUIArtefactParams* UIArtefactParams;
    UIInvUpgPropertiesWnd* UIProperties;
    CUIOutfitInfo* UIOutfitInfo;
    CUIBoosterInfo* UIBoosterInfo;

    Fvector2 UIItemImageSize;
    CUIItemIcon* UIItemImage;
};
