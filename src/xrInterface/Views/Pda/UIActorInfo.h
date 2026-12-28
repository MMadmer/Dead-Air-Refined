// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/PdaPages.h"
#include "xrInterface/Views/Pda/UIPdaPage.h"
#include "xrInterface/Views/Pda/UIRows.h"
#include "xrUICore/XML/xrUIXmlParser.h"

class CUICharacterInfo;
class CUIFrameLineWnd;
class CUIScrollView;

// A section of the numbers of the player with its points.
class CUIActorStaticticHeader final : public CUIRow
{
public:
    CUIActorStaticticHeader() : CUIRow("CUIActorStaticticHeader") {}

    // The node with the texts is the local root.
    void Init(CUIXml& xml);
    using CUIWindow::Show;
    void Show();
    // The caption of the list and the sum under it have nothing inside.
    [[nodiscard]] bool Opens() const { return m_id != "total" && m_id != "foo"; }
    [[nodiscard]] const shared_str& Section() const { return m_id; }
    pcstr GetDebugType() override { return "CUIActorStaticticHeader"; }

private:
    CUIStatic* m_name{};
    CUIStatic* m_points{};
    shared_str m_id;
};

// A line of the open section.
class CUIActorStaticticDetail final : public CUIWindow
{
public:
    CUIActorStaticticDetail() : CUIWindow("CUIActorStaticticDetail") {}

    void Init(CUIXml& xml);
    using CUIWindow::Show;
    void Show(int number, const ui::DeedView& deed);
    pcstr GetDebugType() override { return "CUIActorStaticticDetail"; }

private:
    CUIStatic* m_number{};
    CUIStatic* m_name{};
    CUIStatic* m_count{};
    CUIStatic* m_points{};
    u32 m_color{};
    float m_height{};
};

// The numbers of the player by sections, in the layouts of the first games.
class CUIActorInfoWnd final : public CUIPdaPage
{
    using inherited = CUIPdaPage;

public:
    CUIActorInfoWnd() : CUIPdaPage("CUIActorInfoWnd") {}

    bool Init();
    void Show(bool status) override;
    void Update() override;
    pcstr GetDebugType() override { return "CUIActorInfoWnd"; }

private:
    void Open(CUIActorStaticticHeader& section);

    CUIXml m_xml;
    ui::Binder m_binder;

    CUIFrameLineWnd* m_caption{};
    CUICharacterInfo* m_character{};
    CUIScrollView* m_sections{};
    CUIRows* m_details{};

    shared_str m_detail; // the node of the lines of the open section
    xr_vector<ui::DeedView> m_deeds;
};
