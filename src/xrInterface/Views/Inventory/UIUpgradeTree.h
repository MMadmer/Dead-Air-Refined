// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The upgrades of a thing as a tree: a column for every step, thin steel from what comes first to what it opens and a
// light thread along what is installed. It is laid out from what the configs say of the upgrades, so the trees of mods,
// with any number of columns, branches and nodes, stand as those of the game do; one that is too high scrolls after the
// focus.
#pragma once

#include "xrInterface/Views/Inventory/UIInvUpgrade.h"

#include <functional>

class CUIUpgradeTree final : public CUIWindow
{
    using inherited = CUIWindow;

public:
    CUIUpgradeTree() : CUIWindow("CUIUpgradeTree") {}

    void Init(CUIXml& xml, pcstr path);

    // `another`: another thing lies on the bench, and the look goes to its first upgrade that can be installed.
    void Show(const ui::List<ui::UpgradeView>& upgrades, bool another);
    using inherited::Show;

    // Shares a pane `height` high with the picture of the thing above: the picture gets what the tree leaves, no less
    // than `least` and no more than `most`. The answer is the height of the picture; the tree stands `under` below it.
    float Arrange(float height, float least, float most, float under);

    // The upgrade the card tells of; none in a tree without nodes.
    [[nodiscard]] const ui::UpgradeView* Looked() const
    {
        return m_looked < m_nodes.size() ? &m_nodes[m_looked]->upgrade() : nullptr;
    }
    [[nodiscard]] CUIWindow* LookedNode() const { return m_looked < m_nodes.size() ? m_nodes[m_looked] : nullptr; }
    // Those installed on the way to it.
    void ForEachBefore(const std::function<void(const ui::UpgradeView&)>& call) const;

    void LookAt(const CUIUpgradeNode& node);
    void Press(const CUIUpgradeNode& node);
    // The cursor stands over the tree, not over a part of it that is scrolled away.
    [[nodiscard]] bool InSight() const;

    std::function<void()> on_look;
    std::function<void(const ui::UpgradeView&)> on_press;

    void Draw() override;
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool ScrollAt(const Fvector2& at, float by) override;
    bool Scrolls() const override { return m_content > GetHeight() + .5f; }
    void Reveal(const CUIWindow& inner) override;
    pcstr GetDebugType() override { return "CUIUpgradeTree"; }

private:
    // Where a node stands; the units are those of height, so that a square is a square until it is placed.
    struct Spot
    {
        size_t column{};
        float x{}, y{};
        xr_vector<size_t> parents;
    };
    // Nodes that depend on each other and the columns they take.
    struct Branch
    {
        size_t first{}, last{};
        float height{};
        xr_vector<size_t> nodes; // from the left, each column from the top
    };
    // What leads from the parents of a group to its members: the upright between their columns.
    struct Bus
    {
        xr_vector<size_t> parents, members;
        float x{};
    };

    void Sort();
    float Pack(float gap);
    void Route();
    void Join();
    void Place();
    void ScrollTo(float at);
    [[nodiscard]] float Middle(size_t node) const { return m_spots[node].y + m_height * .5f; }

    SUpgradeNodeLooks m_looks;
    SUIShapeStyle m_link, m_thread, m_focus;
    CUIXml* m_xml{};
    string256 m_node_path{};

    float m_side{}, m_margin{}, m_pair{}, m_gap_least{}, m_gap{}, m_gap_most{}, m_room{};
    float m_link_width{}, m_thread_width{}, m_focus_out{}, m_step{};

    xr_vector<CUIUpgradeNode*> m_nodes; // as the upgrades of the model
    xr_vector<Spot> m_spots;
    xr_vector<Branch> m_branches;
    xr_vector<Bus> m_buses;
    xr_vector<Frect> m_links, m_threads;
    size_t m_columns{};
    size_t m_looked{};
    float m_scale{1.f}, m_width{}, m_height{}; // of a node
    float m_top{}; // of the first branch
    float m_content{}, m_scroll{};
};
