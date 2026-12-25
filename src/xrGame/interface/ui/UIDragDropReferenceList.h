#pragma once
#include "interface/ui/UIDragDropListEx.h"
#include "interface/ui/UIItemPicture.h"

class CUICellItem;
class CUIStatic;
class CUIWindow;
class CUIXml;

class CInventoryOwner;

class CUIDragDropReferenceList final : public CUIDragDropListEx
{
private:
    using inherited = CUIDragDropListEx;
    using ITEMS_REFERENCES_VEC = xr_vector<CUIItemIcon*>;
    using ITEMS_REFERENCES_VEC_IT = ITEMS_REFERENCES_VEC::iterator;
    ITEMS_REFERENCES_VEC m_references;
    xr_vector<CUIStatic*> m_labels;
    pcstr m_translation_id;

public:
    CUIDragDropReferenceList();
    ~CUIDragDropReferenceList() override;
    void SetItem(CUICellItem* itm) override;
    void SetItem(CUICellItem* itm, Fvector2 abs_pos) override;
    void SetItem(CUICellItem* itm, Ivector2 cell_pos) override;
    CUICellItem* RemoveItem(CUICellItem* itm, bool force_root) override;

    void Initialize(pcstr labelSection = nullptr, pcstr translationId = nullptr, CUIXml* uiXml = nullptr);
    CUICellContainer* GetContainer() { return m_container; };
    void LoadItemTexture(LPCSTR section, Ivector2 cell_pos);
    void ReloadReferences(CInventoryOwner* pActor);
    void UpdateLabels();
    void Draw() override;

    void OnItemDBClick(CUIWindow* w, void* pData) override;
    void OnItemDrop(CUIWindow* w, void* pData) override;

    pcstr GetDebugType() override { return "CUIDragDropReferenceList"; }
};
