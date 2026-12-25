#include "StdAfx.h"
#include "interface/ui/UICellCustomItems.h"
#include "interface/ui/UIInventoryUtilities.h"
#include "item/Weapon.h"
#include "interface/ui/UIDragDropListEx.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "object/GameObject.h"
#include "Include/xrRender/UIModelPicture.h"
#include "item/inventory_item.h"
#include "base/item_def.h"
#include "base/section_defs.h"
#include "interface/ui/UIItemPicture.h"
#include "item/WeaponAmmo.h"
#include "xrEngine/ObjectRef.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/Windows/UIWindow.h"

#define INV_GRID_WIDTHF 50.0f
#define INV_GRID_HEIGHTF 50.0f

namespace detail
{
static constexpr pcstr ICON_LAYER_FIELD = "icon_layer";

struct is_helper_pred
{
    bool operator()(CUICellItem* child) { return child->IsHelper(); }
}; // struct is_helper_pred
} // namespace detail

CUIInventoryCellItem::CUIInventoryCellItem(CInventoryItem* itm)
{
    m_item = {itm, &itm->object()};
    m_select_mode = u8(std::min<u32>(pSettings->read_if_exists<u32>(itm->m_section_id, "select_mode", 0), 3));

    inherited::SetShader(InventoryUtilities::GetItemIconsShader(itm->m_section_id));

    m_grid_size.set(itm->GetInvGridRect().rb);
    inherited::SetTextureRect(item_icon(itm->m_section_id).texture_rect());
    inherited::SetStretchTexture(true);

    // Dead Air uses zero-based layers, while Revolution starts them at one.
    string32 first_layer;
    xr_sprintf(first_layer, "0%s", detail::ICON_LAYER_FIELD);
    const u8 first_layer_index = pSettings->line_exist(itm->m_section_id, first_layer) ? 0 : 1;

    //Alundaio; Layered icon
    for (u16 i = first_layer_index; i < 255; ++i)
    {
        string32 layer_str;
        xr_sprintf(layer_str, "%u%s", i, detail::ICON_LAYER_FIELD);
        if (!pSettings->line_exist(itm->m_section_id, layer_str))
            break;

        cpcstr section = pSettings->r_string(itm->m_section_id, layer_str);
        if (!section)
            continue;

        string32 temp;
        const Fvector2 offset
        {
            pSettings->r_float(itm->m_section_id, strconcat(temp, layer_str, "_x")),
            pSettings->r_float(itm->m_section_id, strconcat(temp, layer_str, "_y"))
        };

        cpcstr field_scale = strconcat(temp, layer_str, "_scale");
        const float scale = pSettings->read_if_exists<float>(itm->m_section_id, field_scale, 1.0f);

        CreateLayer(section, offset, scale);
    }
    //-Alundaio
}

void CUIInventoryCellItem::OnAfterChild(CUIDragDropListEx* parent_list)
{
    for (SIconLayer* layer : m_layers)
    {
        layer->m_icon = InitLayer(layer->m_icon, layer->m_name, layer->offset, parent_list->GetVerticalPlacement(), layer->m_scale);
    }
}

void CUIInventoryCellItem::DrawTexture()
{
    CInventoryItem* item = object();
    const std::optional<UIModelPicture> model = item ? ItemPicture::Of(*item) : std::nullopt;
    m_pictured = m_bTextureEnable && model && ItemPicture::Draw(*this, *model);
    if (!m_pictured)
        inherited::DrawTexture();
}

bool CUIInventoryCellItem::EqualTo(CUICellItem* itm)
{
    CUIInventoryCellItem* ci = smart_cast<CUIInventoryCellItem*>(itm);
    if (!ci || !object() || !ci->object())
    {
        return false;
    }
    if (object()->object().cNameSect() != ci->object()->object().cNameSect())
    {
        return false;
    }
    if (!fsimilar(object()->GetCondition(), ci->object()->GetCondition(), 0.01f))
    {
        return false;
    }
    if (!object()->equal_upgrades(ci->object()->upgardes()))
    {
        return false;
    }
    return true;
}

bool CUIInventoryCellItem::IsHelperOrHasHelperChild()
{
    return std::count_if(m_childs.begin(), m_childs.end(), ::detail::is_helper_pred()) > 0 || IsHelper();
}

CUIDragItem* CUIInventoryCellItem::CreateDragItem()
{
    if (!object() || IsHelperOrHasHelperChild())
        return nullptr;

    CUIDragItem* i = inherited::CreateDragItem();
    i->wnd()->SetItem(*object());

    for (const SIconLayer* layer : m_layers)
    {
        CUIStatic* s = xr_new<CUIItemIconPart>("Layer", i->wnd()->Pictured());
        s->SetAutoDelete(true);
        InitLayer(s, layer->m_name, layer->offset, false, layer->m_scale);
        s->SetTextureColor(i->wnd()->GetTextureColor());
        i->wnd()->AttachChild(s);
    }

    return i;
}

void CUIInventoryCellItem::SetTextureColor(u32 color)
{
    inherited::SetTextureColor(color);
    for (const SIconLayer* layer : m_layers)
    {
        if (layer->m_icon)
            layer->m_icon->SetTextureColor(color);
    }
}

bool CUIInventoryCellItem::IsHelper() { return object() && object()->is_helper_item(); }
void CUIInventoryCellItem::SetIsHelper(bool is_helper)
{
    if (CInventoryItem* item = object())
        item->set_is_helper(is_helper);
}

//Alundaio
void CUIInventoryCellItem::RemoveLayer(const SIconLayer* layer)
{
    for (auto it = m_layers.begin(); m_layers.end() != it; ++it)
    {
        if ((*it) == layer)
        {
            DetachChild((*it)->m_icon);
            m_layers.erase(it);
            break;
        }
    }
}

void CUIInventoryCellItem::CreateLayer(pcstr section, Fvector2 offset, float scale)
{
    SIconLayer* layer = xr_new<SIconLayer>();
    layer->m_name = section;
    layer->offset = offset;
    layer->m_scale = scale;
    m_layers.push_back(layer);
}

CUIStatic* CUIInventoryCellItem::InitLayer(CUIStatic* s, pcstr section,
    Fvector2 addon_offset, bool b_rotate, float scale)
{
    if (!s)
    {
        s = xr_new<CUIItemIconPart>("Layer", m_pictured);
        s->SetAutoDelete(true);
        AttachChild(s);
        s->SetTextureColor(GetTextureColor());
    }
    s->SetShader(InventoryUtilities::GetItemIconsShader(section));

    Fvector2 base_scale;

    if (Heading())
    {
        base_scale.x = (GetHeight() / (INV_GRID_WIDTHF * m_grid_size.x)) * scale;
        base_scale.y = (GetWidth() / (INV_GRID_HEIGHTF * m_grid_size.y)) * scale;
    }
    else
    {
        base_scale.x = (GetWidth() / (INV_GRID_WIDTHF * m_grid_size.x)) * scale;
        base_scale.y = (GetHeight() / (INV_GRID_HEIGHTF * m_grid_size.y)) * scale;
    }
    const ItemIcon& icon = item_icon(section);
    const Frect tex_rect = icon.texture_rect();
    Fvector2 cell_size{icon.width * ItemIcon::cell, icon.height * ItemIcon::cell};

    cell_size.mul(base_scale);

    if (b_rotate)
    {
        s->SetWndSize(Fvector2{ cell_size.y, cell_size.x });

        const Fvector2 new_offset
        {
            addon_offset.y * base_scale.x,
            GetHeight() - addon_offset.x * base_scale.x - cell_size.x
        };
        addon_offset = new_offset;
        addon_offset.x *= UICore::get_current_kx();
    }
    else
    {
        s->SetWndSize(cell_size);
        addon_offset.mul(base_scale);
    }

    s->SetWndPos(addon_offset);
    s->SetTextureRect(tex_rect);
    s->SetStretchTexture(true);

    s->EnableHeading(b_rotate);

    if (b_rotate)
    {
        s->SetHeading(GetHeading());
        const Fvector2 offs{ 0.0f, s->GetWndSize().y };
        s->SetHeadingPivot(Fvector2{ 0.0f, 0.0f }, /*Fvector2{ 0.0f, 0.0f }*/offs, true);
    }

    return s;
}
//-Alundaio

void CUIInventoryCellItem::Update()
{
    inherited::Update();
    UpdateConditionProgressBar(); //Alundaio
    UpdateItemText();

    u32 color = GetTextureColor();
    if (IsHelper() && !ChildsCount())
    {
        color = 0xbbbbbbbb;
    }
    else if (IsHelperOrHasHelperChild())
    {
        color = 0xffffffff;
    }

    SetTextureColor(color);

    for (SIconLayer* layer : m_layers)
    {
        layer->m_icon = InitLayer(layer->m_icon, layer->m_name, layer->offset, Heading(), layer->m_scale);
        layer->m_icon->SetTextureColor(color);
    }
}

void CUIInventoryCellItem::UpdateItemText()
{
    const u32 helper_count =
        u32(std::ranges::count_if(m_childs, ::detail::is_helper_pred())) + (IsHelper() ? 1 : 0);

    const u32 count = ChildsCount() + 1 - helper_count;

    string32 tempStr;
    pcstr finalText = nullptr;
    if (count > 1 || helper_count)
    {
        xr_sprintf(tempStr, "x%d", count);
        finalText = tempStr;
    }

    if (m_text)
    {
        m_text->Show(nullptr != finalText);
        m_text->SetText(finalText);
    }
    else
    {
        this->SetText(finalText);
    }
}

CUIAmmoCellItem::CUIAmmoCellItem(CWeaponAmmo* itm) : inherited(itm) {}
bool CUIAmmoCellItem::EqualTo(CUICellItem* itm)
{
    if (!inherited::EqualTo(itm))
        return false;

    CUIAmmoCellItem* ci = smart_cast<CUIAmmoCellItem*>(itm);
    if (!ci)
        return false;

    return ((object()->cNameSect() == ci->object()->cNameSect()));
}

CUIDragItem* CUIAmmoCellItem::CreateDragItem() { return IsHelper() ? nullptr : inherited::CreateDragItem(); }
u32 CUIAmmoCellItem::CalculateAmmoCount()
{
    const auto rounds = [](CUIAmmoCellItem& cell) -> u32
    {
        const CWeaponAmmo* box = cell.object();
        return box && !cell.IsHelper() ? box->m_boxCurr : 0;
    };

    u32 total = rounds(*this);
    for (CUICellItem* child : m_childs)
        total += rounds(*static_cast<CUIAmmoCellItem*>(child));

    return total;
}

void CUIAmmoCellItem::UpdateItemText()
{
    string32 tempStr;
    pcstr finalText = nullptr;
    if (!m_custom_draw)
    {
        xr_sprintf(tempStr, "%d", CalculateAmmoCount());
        finalText = tempStr;
    }

    if (m_text)
    {
        m_text->Show(nullptr != finalText);
        m_text->SetText(finalText);
    }
    else
    {
        this->SetText(finalText);
    }
}

CUIWeaponCellItem::CUIWeaponCellItem(CWeapon* itm) : inherited(itm)
{
    m_addons[eSilencer] = nullptr;
    m_addons[eScope] = nullptr;
    m_addons[eLauncher] = nullptr;

    if (itm->SilencerAttachable())
        m_addon_offset[eSilencer].set(object()->GetSilencerX(), object()->GetSilencerY());

    if (itm->ScopeAttachable())
        m_addon_offset[eScope].set(object()->GetScopeX(), object()->GetScopeY());

    if (itm->GrenadeLauncherAttachable())
        m_addon_offset[eLauncher].set(object()->GetGrenadeLauncherX(), object()->GetGrenadeLauncherY());
}

#include "Common/object_broker.h"
CUIWeaponCellItem::~CUIWeaponCellItem() {}
bool CUIWeaponCellItem::is_scope() { return object() && object()->ScopeAttachable() && object()->IsScopeAttached(); }
bool CUIWeaponCellItem::is_silencer() { return object() && object()->SilencerAttachable() && object()->IsSilencerAttached(); }
bool CUIWeaponCellItem::is_launcher()
{
    return object() && object()->GrenadeLauncherAttachable() && object()->IsGrenadeLauncherAttached();
}

void CUIWeaponCellItem::CreateIcon(eAddonType t)
{
    if (m_addons[t])
        return;
    m_addons[t] = xr_new<CUIItemIconPart>("Addon icon", m_pictured);
    m_addons[t]->SetAutoDelete(true);
    AttachChild(m_addons[t]);

    u32 color = GetTextureColor();
    m_addons[t]->SetTextureColor(color);
}

void CUIWeaponCellItem::DestroyIcon(eAddonType t)
{
    DetachChild(m_addons[t]);
    m_addons[t] = nullptr;
}

CUIStatic* CUIWeaponCellItem::GetIcon(eAddonType t) { return m_addons[t]; }
void CUIWeaponCellItem::RefreshOffset()
{
    if (object()->SilencerAttachable())
        m_addon_offset[eSilencer].set(object()->GetSilencerX(), object()->GetSilencerY());

    if (object()->ScopeAttachable())
        m_addon_offset[eScope].set(object()->GetScopeX(), object()->GetScopeY());

    if (object()->GrenadeLauncherAttachable())
        m_addon_offset[eLauncher].set(object()->GetGrenadeLauncherX(), object()->GetGrenadeLauncherY());
}

void CUIWeaponCellItem::Draw()
{
    inherited::Draw();

    if (m_upgrade && m_upgrade->IsShown())
        m_upgrade->Draw();
};

void CUIWeaponCellItem::Update()
{
    bool b = Heading();
    inherited::Update();
    if (!object())
        return;

    const Fvector2 size = GetWndSize();
    const bool bForceReInitAddons = b != Heading() || !size.similar(m_addons_size);
    m_addons_size = size;

    if (object()->SilencerAttachable())
    {
        if (object()->IsSilencerAttached())
        {
            if (!GetIcon(eSilencer) || bForceReInitAddons)
            {
                CreateIcon(eSilencer);
                RefreshOffset();
                InitAddon(GetIcon(eSilencer), object()->GetSilencerName().c_str(), m_addon_offset[eSilencer], Heading());
            }
        }
        else
        {
            if (m_addons[eSilencer])
                DestroyIcon(eSilencer);
        }
    }

    if (object()->ScopeAttachable())
    {
        if (object()->IsScopeAttached())
        {
            if (!GetIcon(eScope) || bForceReInitAddons)
            {
                CreateIcon(eScope);
                RefreshOffset();
                InitAddon(GetIcon(eScope), object()->GetScopeName().c_str(), m_addon_offset[eScope], Heading());
            }
        }
        else
        {
            if (m_addons[eScope])
                DestroyIcon(eScope);
        }
    }

    if (object()->GrenadeLauncherAttachable())
    {
        if (object()->IsGrenadeLauncherAttached())
        {
            if (!GetIcon(eLauncher) || bForceReInitAddons)
            {
                CreateIcon(eLauncher);
                RefreshOffset();
                InitAddon(
                    GetIcon(eLauncher), object()->GetGrenadeLauncherName().c_str(), m_addon_offset[eLauncher], Heading());
            }
        }
        else
        {
            if (m_addons[eLauncher])
                DestroyIcon(eLauncher);
        }
    }
}

void CUIWeaponCellItem::SetTextureColor(u32 color)
{
    inherited::SetTextureColor(color);
    if (m_addons[eSilencer])
    {
        m_addons[eSilencer]->SetTextureColor(color);
    }
    if (m_addons[eScope])
    {
        m_addons[eScope]->SetTextureColor(color);
    }
    if (m_addons[eLauncher])
    {
        m_addons[eLauncher]->SetTextureColor(color);
    }
}

void CUIWeaponCellItem::OnAfterChild(CUIDragDropListEx* parent_list)
{
    if (is_silencer() && GetIcon(eSilencer))
        InitAddon(GetIcon(eSilencer), object()->GetSilencerName().c_str(), m_addon_offset[eSilencer],
            parent_list->GetVerticalPlacement());

    if (is_scope() && GetIcon(eScope))
        InitAddon(
            GetIcon(eScope), object()->GetScopeName().c_str(), m_addon_offset[eScope], parent_list->GetVerticalPlacement());

    if (is_launcher() && GetIcon(eLauncher))
        InitAddon(GetIcon(eLauncher), object()->GetGrenadeLauncherName().c_str(), m_addon_offset[eLauncher],
            parent_list->GetVerticalPlacement());
}

void CUIWeaponCellItem::InitAddon(CUIStatic* s, LPCSTR section, Fvector2 addon_offset, bool b_rotate)
{
    s->SetShader(InventoryUtilities::GetItemIconsShader(section));

    Fvector2 base_scale;

    if (Heading())
    {
        base_scale.x = GetHeight() / (INV_GRID_WIDTHF * m_grid_size.x);
        base_scale.y = GetWidth() / (INV_GRID_HEIGHTF * m_grid_size.y);
    }
    else
    {
        base_scale.x = GetWidth() / (INV_GRID_WIDTHF * m_grid_size.x);
        base_scale.y = GetHeight() / (INV_GRID_HEIGHTF * m_grid_size.y);
    }
    const ItemDef& def = item_defs()[section];
    def.require_icon(*pSettings);
    const ItemIcon& icon = def.addon_icon;
    const Frect tex_rect = icon.texture_rect();
    Fvector2 cell_size{icon.width * ItemIcon::cell, icon.height * ItemIcon::cell};

    cell_size.mul(base_scale);

    if (b_rotate)
    {
        s->SetWndSize(Fvector2().set(cell_size.y, cell_size.x));
        Fvector2 new_offset;
        new_offset.x = addon_offset.y * base_scale.x;
        new_offset.y = GetHeight() - addon_offset.x * base_scale.x - cell_size.x;
        addon_offset = new_offset;
        addon_offset.x *= UI().get_current_kx();
    }
    else
    {
        s->SetWndSize(cell_size);
        addon_offset.mul(base_scale);
    }

    s->SetWndPos(addon_offset);
    s->SetTextureRect(tex_rect);
    s->SetStretchTexture(true);

    s->EnableHeading(b_rotate);

    if (b_rotate)
    {
        s->SetHeading(GetHeading());
        Fvector2 offs;
        offs.set(0.0f, s->GetWndSize().y);
        s->SetHeadingPivot(Fvector2().set(0.0f, 0.0f), /*Fvector2().set(0.0f,0.0f)*/ offs, true);
    }
}

CUIDragItem* CUIWeaponCellItem::CreateDragItem()
{
    CUIDragItem* i = inherited::CreateDragItem();
    if (!i)
        return nullptr;
    CUIStatic* s = nullptr;

    if (GetIcon(eSilencer))
    {
        s = xr_new<CUIItemIconPart>("Silencer", i->wnd()->Pictured());
        s->SetAutoDelete(true);
        InitAddon(s,object()->GetSilencerName().c_str(), m_addon_offset[eSilencer], false);
        s->SetTextureColor(i->wnd()->GetTextureColor());
        i->wnd()->AttachChild(s);
    }

    if (GetIcon(eScope))
    {
        s = xr_new<CUIItemIconPart>("Scope", i->wnd()->Pictured());
        s->SetAutoDelete(true);
        InitAddon(s,object()->GetScopeName().c_str(), m_addon_offset[eScope], false);
        s->SetTextureColor(i->wnd()->GetTextureColor());
        i->wnd()->AttachChild(s);
    }

    if (GetIcon(eLauncher))
    {
        s = xr_new<CUIItemIconPart>("Grenade launcher", i->wnd()->Pictured());
        s->SetAutoDelete(true);
        InitAddon(s,object()->GetGrenadeLauncherName().c_str(), m_addon_offset[eLauncher], false);
        s->SetTextureColor(i->wnd()->GetTextureColor());
        i->wnd()->AttachChild(s);
    }
    return i;
}

bool CUIWeaponCellItem::EqualTo(CUICellItem* itm)
{
    if (!inherited::EqualTo(itm))
        return false;

    CUIWeaponCellItem* ci = smart_cast<CUIWeaponCellItem*>(itm);
    if (!ci)
        return false;

    if (object()->GetAddonsState() != ci->object()->GetAddonsState())
    {
        return false;
    }
    if (this->is_scope() && ci->is_scope())
    {
        if (object()->GetScopeName() != ci->object()->GetScopeName())
        {
            return false;
        }
    }

    return true;
}

CBuyItemCustomDrawCell::CBuyItemCustomDrawCell(LPCSTR str, CGameFont* pFont)
{
    m_pFont = pFont;
    VERIFY(xr_strlen(str) < 16);
    xr_strcpy(m_string, str);
}

void CBuyItemCustomDrawCell::OnDraw(CUICellItem* cell)
{
    Fvector2 pos;
    cell->GetAbsolutePos(pos);
    UI().ClientToScreenScaled(pos, pos.x, pos.y);
    m_pFont->Out(pos.x, pos.y, m_string);
    m_pFont->OnRender();
}
