// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/PdaPages.h"
#include "xrInterface/Views/Pda/UIPdaPage.h"
#include "xrInterface/Views/Pda/UIRows.h"
#include "xrUICore/XML/xrUIXmlParser.h"

class CUIItemIcon;

// A chapter or an article by its name; what is not open yet is a lock without a name.
class CUIArticleRow final : public CUIRow
{
public:
    CUIArticleRow() : CUIRow("CUIArticleRow") {}

    void Init(CUIXml& xml, pcstr path);
    using CUIWindow::Show;
    void Show(const ui::ArticleView& article, bool open);
    pcstr GetDebugType() override { return "CUIArticleRow"; }

private:
    CUIStatic* m_name{};
    CUIShape* m_lock{};
    CUIShape* m_mark{}; // of the one that is open
};

// The page of the encyclopaedia: the chapters, the articles of one, the words with their pictures.
class CUIEncyclopediaWnd final : public CUIPdaPage
{
    using inherited = CUIPdaPage;

public:
    CUIEncyclopediaWnd() : CUIPdaPage("CUIEncyclopediaWnd") {}

    bool Init();
    void Opened() override;
    void Update() override;
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    pcstr GetDebugType() override { return "CUIEncyclopediaWnd"; }

private:
    CUIRows* InitList(pcstr list, pcstr row, CUIRows::Show show);
    void ShowPictures();

    CUIXml m_xml;
    ui::Binder m_binder;
    CUIRows* m_chapters{};
    CUIRows* m_articles{};
    CUIRows* m_words{}; // one row as high as the words
    xr_vector<CUIStatic*> m_pictures;
    CUIItemIcon* m_find{};
};
