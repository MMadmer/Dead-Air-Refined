#pragma once
#include "interface/ui/UICellItem.h"
#include "item/Weapon.h"

class CInventoryItem;
class CUIDragDropListEx;
class CUIStatic;
class CWeaponAmmo;

struct SIconLayer
{
    pcstr m_name;
    CUIStatic* m_icon;
    Fvector2 offset;
    float m_scale;
};

class CUIInventoryCellItem : public CUICellItem
{
    using inherited = CUICellItem;

    xr_vector<SIconLayer*> m_layers;

protected:
    // The model's picture stands in place of the icon with its layers and attachments.
    bool m_pictured{};

public:
    CUIInventoryCellItem(CInventoryItem* itm);

    void DrawTexture() override;

    bool EqualTo(CUICellItem* itm) override;
    void UpdateItemText() override;
    CUIDragItem* CreateDragItem() override;
    bool IsHelper() override;
    void SetIsHelper(bool is_helper) override;
    bool IsHelperOrHasHelperChild();
    void Update() override;
    CInventoryItem* object() { return item(); }

    //Alundaio
    void OnAfterChild(CUIDragDropListEx* parent_list) override;
    void SetTextureColor(u32 color) override;

    void RemoveLayer(const SIconLayer* layer);
    void CreateLayer(pcstr name, Fvector2 offset, float scale);
    CUIStatic* InitLayer(CUIStatic* s, pcstr section, Fvector2 addon_offset, bool b_rotate, float scale);
    //-Alundaio

    pcstr GetDebugType() override { return "CUIInventoryCellItem"; }
};

class CUIAmmoCellItem final : public CUIInventoryCellItem
{
    using inherited = CUIInventoryCellItem;

protected:
    void UpdateItemText() override;

public:
    CUIAmmoCellItem(CWeaponAmmo* itm);

    u32 CalculateAmmoCount();
    bool EqualTo(CUICellItem* itm) override;
    CUIDragItem* CreateDragItem() override;
    CWeaponAmmo* object() { return static_cast<CWeaponAmmo*>(item()); }

    pcstr GetDebugType() override { return "CUIAmmoCellItem"; }
};

class CUIWeaponCellItem final : public CUIInventoryCellItem
{
    using inherited = CUIInventoryCellItem;

public:
    enum eAddonType
    {
        eSilencer = 0,
        eScope,
        eLauncher,
        eMaxAddon
    };

protected:
    CUIStatic* m_addons[eMaxAddon];
    Fvector2 m_addon_offset[eMaxAddon];
    Fvector2 m_addons_size{}; // the cell's the icons were laid out for
    void CreateIcon(eAddonType);
    void DestroyIcon(eAddonType);
    void RefreshOffset();
    CUIStatic* GetIcon(eAddonType);
    void InitAddon(CUIStatic* s, LPCSTR section, Fvector2 offset, bool use_heading);
    bool is_scope();
    bool is_silencer();
    bool is_launcher();

public:
    CUIWeaponCellItem(CWeapon* itm);
    ~CUIWeaponCellItem() override;
    void Update() override;
    void Draw() override;
    void SetTextureColor(u32 color) override;

    CWeapon* object() { return static_cast<CWeapon*>(item()); }
    void OnAfterChild(CUIDragDropListEx* parent_list) override;
    CUIDragItem* CreateDragItem() override;
    bool EqualTo(CUICellItem* itm) override;
    CUIStatic* get_addon_static(u32 idx) { return m_addons[idx]; }

    pcstr GetDebugType() override { return "CUIWeaponCellItem"; }
};

class CBuyItemCustomDrawCell final : public ICustomDrawCellItem
{
    CGameFont* m_pFont;
    string16 m_string;

public:
    CBuyItemCustomDrawCell(LPCSTR str, CGameFont* pFont);
    void OnDraw(CUICellItem* cell) override;
};
