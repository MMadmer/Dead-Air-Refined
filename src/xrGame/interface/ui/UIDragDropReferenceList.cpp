#include "StdAfx.h"
#include "interface/ui/UIDragDropReferenceList.h"
#include "interface/ui/UICellItem.h"
#include "interface/ui/UICellItemFactory.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "item/Inventory.h"
#include "item/InventoryOwner.h"
#include "player/Actor.h"
#include "base/actor_defs.h"
#include "interface/ui/UIInventoryUtilities.h"
#include "xrEngine/xr_input.h"
#include "xrUICore/Cursor/UICursor.h"
#include "interface/ui/UIHelper.h"
#include "base/item_def.h"
#include "object/Level.h"
#include "interface/ui/UIItemPicture.h"
#include "xrEngine/IGame_Level.h"
#include "base/inventory_space.h"
#include "xrUICore/Callbacks/UIWndCallback.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/UIMessages.h"
#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/XML/xrUIXmlParser.h"

CUIDragDropReferenceList::CUIDragDropReferenceList()
{
    AddCallbackStr("cell_item_reference", WINDOW_LBUTTON_DB_CLICK,
        MakeDelegate<&CUIDragDropReferenceList::OnItemDBClick>(this));
}
CUIDragDropReferenceList::~CUIDragDropReferenceList() {}
void CUIDragDropReferenceList::Initialize(pcstr labelSection /*= nullptr*/, pcstr translationId /*= nullptr*/, CUIXml* uiXml /*= nullptr*/)
{
    m_translation_id = translationId;
    R_ASSERT((labelSection && uiXml && translationId) || (!labelSection && !uiXml && !translationId)); // all or nothing

    Fvector2 listAbsPos;
    GetAbsolutePos(listAbsPos);
    const Ivector2& cellSize = m_container->CellSize();
    const Ivector2& cellSpacing = m_container->CellsSpacing();
    const Ivector2& cellsCapacity = m_container->CellsCapacity();

    m_references.reserve(cellsCapacity.x * cellsCapacity.y);
    for (int i = 0; i < cellsCapacity.x; i++)
    {
        for (int j = 0; j < cellsCapacity.y; j++)
        {
            CUIItemIcon* reference = m_references.emplace_back(xr_new<CUIItemIcon>("Item reference"));

            const Fvector2 pos = Fvector2().set((cellSize.x + cellSpacing.x) * i, (cellSize.y + cellSpacing.y) * j);
            const Fvector2 size = Fvector2().set(cellSize.x, cellSize.y);
            reference->SetWndPos(pos);
            reference->SetWndSize(size);

            reference->SetWindowName("cell_item_reference");
            reference->SetAutoDelete(true);
            AttachChild(reference);
            Register(reference);

            if (labelSection)
            {
                string32 temp;
                xr_sprintf(temp, labelSection, i + j + 1);
                auto* label = UIHelper::CreateStatic(*uiXml, temp, this, false);
                if (label)
                {
                    if (true /*!label->WndPosIsProbablyRelative()*/) // Without this, UI Frustum will cull our label
                    {
                        const Fvector2& lblPos = label->GetWndPos();
                        label->SetWndPos({ lblPos.x - listAbsPos.x, lblPos.y - listAbsPos.y });
                    }
                    m_labels.emplace_back(label);
                }
            }
        }
    }
}
void CUIDragDropReferenceList::SetItem(CUICellItem* itm) { inherited::SetItem(itm); }
void CUIDragDropReferenceList::SetItem(CUICellItem* itm, Fvector2 abs_pos)
{
    const Ivector2 dest_cell_pos = m_container->PickCell(abs_pos);
    if (m_container->ValidCell(dest_cell_pos) && m_container->IsRoomFree(dest_cell_pos, itm->GetGridSize()))
        SetItem(itm, dest_cell_pos);
    else
    {
        if (dest_cell_pos.x != -1 && dest_cell_pos.y != -1)
        {
            CUICellItem* old_itm = GetCellAt(dest_cell_pos).m_item;
            RemoveItem(old_itm, false);
            SetItem(itm, dest_cell_pos);
        }
    }
}
void CUIDragDropReferenceList::SetItem(CUICellItem* itm, Ivector2 cell_pos)
{
    CUIItemIcon* ref = m_references[m_container->CellsCapacity().x * cell_pos.y + cell_pos.x];
    ref->SetShader(itm->GetShader());
    ref->SetItem(*itm->item());
    ref->SetTextureRect(itm->GetTextureRect());
    ref->TextureOn();
    ref->SetTextureColor(color_rgba(255, 255, 255, 255));
    ref->SetStretchTexture(true);

    CUICell& C = m_container->GetCellAt(cell_pos);
    if (C.m_item != itm)
    {
        m_container->PlaceItemAtPos(itm, cell_pos);
        itm->SetWindowName("cell_item");
        Register(itm);
        itm->SetOwnerList(this);
    }
}
CUICellItem* CUIDragDropReferenceList::RemoveItem(CUICellItem* itm, bool force_root)
{
    const Ivector2 vec2 = m_container->GetItemPos(itm);
    if (vec2.x != -1 && vec2.y != -1)
    {
        u8 index = u8(m_container->CellsCapacity().x * vec2.y + vec2.x);
        xr_strcpy(ACTOR_DEFS::g_quick_use_slots[index], "");
        m_references[index]->SetTextureColor(color_rgba(255, 255, 255, 0));
    }
    inherited::RemoveItem(itm, force_root);
    return nullptr;
}

void CUIDragDropReferenceList::LoadItemTexture(LPCSTR section, Ivector2 cell_pos)
{
    CUIItemIcon* ref = m_references[m_container->CellsCapacity().x * cell_pos.y + cell_pos.x];
    ref->SetShader(InventoryUtilities::GetItemIconsShader(section));
    ref->SetItem(section);
    ref->SetTextureRect(item_icon(section).texture_rect());
    ref->TextureOn();
    ref->SetTextureColor(color_rgba(255, 255, 255, 255));
    ref->SetStretchTexture(true);
}

void CUIDragDropReferenceList::ReloadReferences(CInventoryOwner* pActor)
{
    if (!pActor)
        return;

    if (m_drag_item)
        DestroyDragItem();

    m_container->ClearAll(true);
    m_selected_item = nullptr;

    const Ivector2& cellsCapacity = m_container->CellsCapacity();
    for (int i = 0; i < cellsCapacity.x; i++)
    {
        for (int j = 0; j < cellsCapacity.y; j++)
        {
            CUIStatic* ref = m_references[cellsCapacity.x * j + i];
            LPCSTR item_name = ACTOR_DEFS::g_quick_use_slots[cellsCapacity.x * j + i];
            if (item_name && xr_strlen(item_name))
            {
                PIItem itm = pActor->inventory().GetQuick(item_name);
                if (itm)
                {
                    SetItem(create_cell_item(itm), Ivector2().set(i, j));
                }
                else
                {
                    LoadItemTexture(item_name, Ivector2().set(i, j));
                    ref->SetTextureColor(color_rgba(255, 255, 255, 100));
                }
            }
            else
            {
                ref->SetTextureColor(color_rgba(255, 255, 255, 0));
            }
        }
    }
}

void CUIDragDropReferenceList::UpdateLabels()
{
    for (size_t i = 0; i < m_labels.size(); i++)
    {
        string32 tmp;
        xr_sprintf(tmp, m_translation_id, i + 1);
        const shared_str str = StringTable().translate(tmp);
        xr_strncpy(tmp, sizeof(tmp), str.c_str(), 3);
        if (tmp[2] == ',')
            tmp[2] = '\0';
        m_labels[i]->SetTextST(tmp);
    }
}

void CUIDragDropReferenceList::Draw()
{
    const bool pad = UIPadGlyph::InUse();
    for (CUIStatic* label : m_labels)
        label->Show(!pad);
    inherited::Draw();
    if (pad)
        for (size_t i = 0; i < m_labels.size(); ++i)
            UIPadGlyph::DrawInPlaceOf(*m_labels[i], GetActionDik(EGameActions(kQUICK_USE_1 + i), 2));
}

void CUIDragDropReferenceList::OnItemDBClick(CUIWindow* w, void* pData)
{
    CUIStatic* ref = smart_cast<CUIStatic*>(w);
    ITEMS_REFERENCES_VEC_IT it = std::find(m_references.begin(), m_references.end(), ref);
    if (it != m_references.end())
    {
        u8 index = u8(it - m_references.begin());
        CActor* actor = smart_cast<CActor*>(Level().CurrentViewEntity());
        if (actor)
        {
            PIItem itm = actor->inventory().GetQuick(ACTOR_DEFS::g_quick_use_slots[index]);
            if (itm)
                inherited::RemoveItem(GetCellIdx(index).m_item, false);
        }
        xr_strcpy(ACTOR_DEFS::g_quick_use_slots[index], "");
        (*it)->SetTextureColor(color_rgba(255, 255, 255, 0));
    }
}

void CUIDragDropReferenceList::OnItemDrop(CUIWindow* w, void* pData)
{
    OnItemSelected(w, pData);
    CUICellItem* itm = smart_cast<CUICellItem*>(w);
    VERIFY(itm->OwnerList() == itm->OwnerList());

    if (m_f_item_drop && m_f_item_drop(itm))
    {
        DestroyDragItem();
        return;
    }

    CUIDragDropListEx* old_owner = itm->OwnerList();
    CUIDragDropListEx* new_owner = m_drag_item->BackList();
    if (old_owner && new_owner && old_owner != new_owner)
    {
        inherited::OnItemDrop(w, pData);
        return;
    }

    CActor* actor = smart_cast<CActor*>(Level().CurrentViewEntity());
    if (actor)
    {
        const Ivector2 vec = PickCell(GetUICursor().GetCursorPosition());
        if (vec.x != -1 && vec.y != -1)
        {
            const Ivector2 vec2 = m_container->GetItemPos(itm);
            if (vec2.x != -1 && vec2.y != -1)
            {
                const int capX = m_container->CellsCapacity().x;

                const u8 index = u8(capX * vec.y + vec.x);
                const u8 index2 = u8(capX * vec2.y + vec2.x);
                shared_str tmp = ACTOR_DEFS::g_quick_use_slots[index];
                xr_strcpy(ACTOR_DEFS::g_quick_use_slots[index], ACTOR_DEFS::g_quick_use_slots[index2]);
                xr_strcpy(ACTOR_DEFS::g_quick_use_slots[index2], tmp.c_str());
                ReloadReferences(actor);
                return;
            }
        }
    }
    DestroyDragItem();
}
