// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UIEncyclopediaWnd.h"

#include "xrInterface/Model/Items.h"
#include "xrInterface/Views/Items/UIItemPicture.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Windows/UIFrameWindow.h"

// ---- a row
void CUIArticleRow::Init(CUIXml& xml, const pcstr path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    m_name = UIHelper::CreateStatic(xml, pda::Node(path, "name"), this, false);
    m_lock = pda::make_shape(xml, pda::Node(path, "lock"), this);
    m_mark = pda::make_shape(xml, pda::Node(path, "mark"), this);
}

void CUIArticleRow::Show(const ui::ArticleView& article, const bool open)
{
    pda::write(m_name, article.name);
    if (m_lock)
        m_lock->SetVisible(article.locked);
    if (m_mark)
        m_mark->SetVisible(open);
    chosen = open;
    // The focus passes a locked one by.
    Enable(!article.locked);
}

// ---- the page
bool CUIEncyclopediaWnd::Init()
{
    if (!m_xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "pda_encyclopedia.xml", false))
        return false;
    CUIXmlInit::InitWindow(m_xml, "main_wnd", 0, this);
    std::ignore = UIHelper::CreateFrameWindow(m_xml, "frame1", this, false);
    std::ignore = UIHelper::CreateStatic(m_xml, "frame1:caption", this, false);
    std::ignore = UIHelper::CreateFrameWindow(m_xml, "frame2", this, false);
    std::ignore = UIHelper::CreateFrameWindow(m_xml, "border", this, false);

    m_chapters = InitList("category_list", "category_item", [](CUIWindow& window, const int number) {
        const ui::Encyclopedia& book = ui::encyclopedia();
        if (size_t(number) >= book.chapters.Size())
            return;
        auto& row = static_cast<CUIArticleRow&>(window);
        row.Show(book.chapters[number], number == book.chapter.Get());
        row.act = [number] {
            ui::encyclopedia().open_chapter(number);
            ui::encyclopedia().Expire();
        };
    });
    m_articles = InitList("article_list", "article_item", [](CUIWindow& window, const int number) {
        const ui::Encyclopedia& book = ui::encyclopedia();
        if (size_t(number) >= book.articles.Size())
            return;
        auto& row = static_cast<CUIArticleRow&>(window);
        row.Show(book.articles[number], number == book.article.Get());
        row.act = [number] {
            ui::encyclopedia().open_article(number);
            ui::encyclopedia().Expire();
        };
    });
    if (m_xml.NavigateToNode("description:scrollbar") && m_xml.NavigateToNode("description:information"))
    {
        m_words = xr_new<CUIRows>();
        m_words->SetAutoDelete(true);
        AttachChild(m_words);
        m_words->InitRows(m_xml, "description:scrollbar");
        m_words->SetRows(
            [this]() -> CUIWindow* {
                auto* const words = xr_new<CUIStatic>("Words of the article");
                CUIXmlInit::InitStatic(m_xml, "description:information", 0, words);
                return words;
            },
            [](CUIWindow& window, int) {
                auto& words = static_cast<CUIStatic&>(window);
                words.SetText(ui::encyclopedia().words.Get().c_str());
                words.AdjustHeightToText();
            });
    }

    const XML_NODE root = m_xml.GetLocalRoot();
    if (const XML_NODE pictures = m_xml.NavigateToNode("pictures"))
    {
        m_xml.SetLocalRoot(pictures);
        const int count = m_xml.GetNodesNum(pictures, "picture");
        for (int i = 0; i < count; ++i)
            m_pictures.push_back(UIHelper::CreateStatic(m_xml, "picture", i, this));
        m_xml.SetLocalRoot(root);
    }
    if (m_xml.NavigateToNode("find"))
    {
        m_find = xr_new<CUIItemIcon>("Find of the article");
        m_find->SetAutoDelete(true);
        AttachChild(m_find);
        CUIXmlInit::InitStatic(m_xml, "find", 0, m_find);
    }

    ui::Encyclopedia& book = ui::encyclopedia();
    const auto fill_chapters = [this] {
        if (m_chapters)
            m_chapters->Fill(int(ui::encyclopedia().chapters.Size()));
    };
    const auto fill_articles = [this] {
        if (m_articles)
            m_articles->Fill(int(ui::encyclopedia().articles.Size()));
    };
    m_binder.Watch(book.chapters, fill_chapters);
    m_binder.Watch(book.chapter, [this, fill_chapters] {
        fill_chapters();
        if (m_articles)
            m_articles->ScrollToBegin();
    });
    m_binder.Watch(book.articles, fill_articles);
    m_binder.Watch(book.article, [this, fill_articles] {
        fill_articles();
        const int article = ui::encyclopedia().article.Get();
        // One that was opened from elsewhere may be out of sight.
        if (m_articles && article >= 0)
            m_articles->ScrollToRow(article);
    });
    m_binder.Watch(book.words, [this] {
        if (!m_words)
            return;
        m_words->ScrollToBegin();
        m_words->Fill(ui::encyclopedia().words.Get().size() ? 1 : 0);
    });
    m_binder.Watch(book.pictures, [this] { ShowPictures(); });
    m_binder.Watch(book.find, [this] { ShowPictures(); });
    return true;
}

CUIRows* CUIEncyclopediaWnd::InitList(const pcstr list, const pcstr row, CUIRows::Show show)
{
    if (!m_xml.NavigateToNode(list) || !m_xml.NavigateToNode(row))
        return nullptr;
    auto* const rows = xr_new<CUIRows>();
    rows->SetAutoDelete(true);
    AttachChild(rows);
    rows->InitRows(m_xml, list);
    rows->SetRows(
        [this, row]() -> CUIWindow* {
            auto* const made = xr_new<CUIArticleRow>();
            made->Init(m_xml, row);
            return made;
        },
        std::move(show));
    return rows;
}

void CUIEncyclopediaWnd::ShowPictures()
{
    const ui::Encyclopedia& book = ui::encyclopedia();
    const xr_vector<shared_str>& pictures = book.pictures.Get();
    for (size_t i = 0; i < m_pictures.size(); ++i)
        pda::show_picture(m_pictures[i], i < pictures.size() ? pictures[i] : shared_str());
    if (!m_find)
        return;
    const shared_str& section = book.find.Get();
    const std::optional<ui::ItemView> find = section.size() ? ui::items().of_section(section) : std::nullopt;
    m_find->SetVisible(find.has_value());
    if (find)
        m_find->Show(*find);
}

void CUIEncyclopediaWnd::Opened()
{
    ui::encyclopedia().renew();
    ui::encyclopedia().Expire();
}

void CUIEncyclopediaWnd::Update()
{
    m_binder.Show(ui::encyclopedia());
    inherited::Update();
}

bool CUIEncyclopediaWnd::OnMouseAction(const float x, const float y, const EUIMessages mouse_action)
{
    // The right stick reads the article, wherever the focus is.
    const bool wheel = mouse_action == WINDOW_MOUSE_WHEEL_UP || mouse_action == WINDOW_MOUSE_WHEEL_DOWN;
    if (!wheel || !m_words || !UIPadGlyph::InUse())
        return inherited::OnMouseAction(x, y, mouse_action);
    m_words->ScrollBy(mouse_action == WINDOW_MOUSE_WHEEL_UP ? -m_words->Step() : m_words->Step());
    return true;
}
