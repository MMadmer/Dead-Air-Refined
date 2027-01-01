// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The bench of a technician in the window of things: the thing with lamps where its upgrades sit, the tree of them,
// what the one under the focus does and costs, the wear and the repair. A thing without upgrades has the bench to
// itself.
#pragma once

#include "xrInterface/Model/Workshop.h"
#include "xrUICore/Static/UIShapeStyle.h"
#include "xrUICore/Windows/UIWindow.h"

class CUI3tButton;
class CUIBenchPicture;
class CUIBenchQuestion;
class CUIShape;
class CUIStatic;
class CUIUpgradeCard;
class CUIUpgradeTree;
class CUIXml;

class CUIInventoryUpgradeWnd final : public CUIWindow
{
    using inherited = CUIWindow;

public:
    explicit CUIInventoryUpgradeWnd(ui::Workshop& model = ui::workshop());
    ~CUIInventoryUpgradeWnd() override;

    // False: there is no layout, and the window of things does without the bench.
    bool Init();

    void Show(bool status) override;
    void Update() override;
    void Draw() override;
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool ScrollAt(const Fvector2& at, float by) override;
    void SendMessage(CUIWindow* window, s16 msg, void* data) override;

    // What is under the focus, as the button does.
    void Install();
    // Where the gamepad begins on the bench; none: nothing there can be chosen.
    [[nodiscard]] CUIWindow* PadEntry() const;
    pcstr GetDebugType() override { return "CUIInventoryUpgradeWnd"; }

private:
    // The scale of the wear with the wrench and the button; one stands beside the tree, another under a thing without
    // it.
    struct Repair
    {
        CUIWindow* pane{};
        CUIShape *wrench{}, *scale{};
        CUIStatic* percent{};
        CUI3tButton* button{};
        u32 whole{}, broken{}; // the colours of the wrench
        void Read(CUIXml& xml, pcstr path, CUIWindow* parent, CUIWindow* target);
        void Show(const ui::BenchView& bench) const;
    };
    struct Point
    {
        Ivector2 cell;
        Fvector2 at;
    };

    void ReadSchemes();
    void ShowTechnician(const ui::PersonView& technician);
    void ShowBench();
    void ShowLooked();
    void TakeFocus() const;
    void ShowQuestion(const std::optional<ui::BenchQuestion>& question);
    // The button of the gamepad that installs is written on the button while it would do so.
    void SyncAccept();
    void AddLamp(const ui::UpgradeView& upgrade, const SUIShapeStyle& style);

    ui::Workshop& m_model;
    ui::Binder m_binder;
    std::unique_ptr<CUIXml> m_xml; // the nodes and the rows of the card are made of it as they are needed

    CUIWindow *m_thing_pane{}, *m_plain_pane{}, *m_open_pane{};
    CUIWindow *m_whole_steel{}, *m_joined_steel{};
    CUIStatic *m_name{}, *m_plain_name{};
    CUIBenchPicture *m_picture{}, *m_plain_picture{};
    CUIWindow* m_rail{};
    CUIUpgradeTree* m_tree{};
    CUIUpgradeCard* m_card{};
    Repair m_work, m_plain_work;
    CUIWindow* m_foot{};
    CUIStatic* m_price{};
    CUI3tButton* m_install{};
    u32 m_price_color{}, m_price_short{};

    CUIWindow* m_technician{};
    CUIStatic *m_portrait{}, *m_technician_name{}, *m_faction{};
    float m_name_room{}; // the most the name takes
    CUIShape* m_attitude{};
    u32 m_attitudes[size_t(ui::Attitude::Worst) + 1]{};

    CUIBenchQuestion* m_question{};

    // Where the upgrades of a scheme sit on the picture of its thing, by their cells.
    xr_map<shared_str, xr_vector<Point>> m_schemes;
    struct Lamp
    {
        Fvector2 at; // on the picture
        const SUIShapeStyle* style;
    };
    xr_vector<Lamp> m_lamps;
    SUIShapeStyle m_lamp_on, m_lamp_looked;
    float m_lamp_size{};
    float m_picture_least{}, m_picture_most{}, m_picture_room{}, m_rail_height{};
    float m_picture_top{}, m_picture_head{}, m_picture_low{}; // the free edges; `head` is of a large picture
    u16 m_laid{ui::ItemView::NoObject};
    bool m_accept{};
};
