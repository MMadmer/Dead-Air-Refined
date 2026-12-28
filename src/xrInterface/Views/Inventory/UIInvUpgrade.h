// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// An upgrade in the tree: a strip of steel with a lamp and its picture. How bright the picture is and the sign over it
// tell how the upgrade stands, without a word.
#pragma once

#include "xrInterface/Model/Workshop.h"
#include "xrUICore/Static/UIShapeStyle.h"
#include "xrUICore/Static/UIStaticItem.h"
#include "xrUICore/Windows/UIWindow.h"

class CUIStatic;
class CUIUpgradeTree;
class CUIXml;

// How every node of a tree is drawn, read from the layout once. The places are those of a node of its full size.
struct SUpgradeNodeLooks
{
    static constexpr size_t States = size_t(ui::UpgradeState::Unknown) + 1;

    Fvector2 size{};
    SUIShapeStyle back, post, lamp, lamp_on, cross, wrench;
    Frect post_at{}, lamp_at{}, picture_at{}, sign_at{}, kit_at{};
    // What the pictures of upgrades have at their edges, in shares of their size: the strip for the lamp at the left.
    float cut_left{}, cut{};
    u32 tints[States]{}; // of the picture

    void Read(CUIXml& xml, pcstr path);
};

class CUIUpgradeNode final : public CUIWindow
{
    using inherited = CUIWindow;

public:
    CUIUpgradeNode(CUIUpgradeTree& tree, const SUpgradeNodeLooks& looks, CUIXml& xml, pcstr path);
    ~CUIUpgradeNode() override;

    using inherited::Show;
    void Show(const ui::UpgradeView& upgrade);
    [[nodiscard]] const ui::UpgradeView& upgrade() const { return m_upgrade; }
    // `scale`: a tree of many columns has smaller nodes.
    void Place(const Fvector2& at, float scale);

    void Draw() override;
    bool OnMouseDown(int button) override;
    void OnFocusReceive() override;
    pcstr GetDebugType() override { return "CUIUpgradeNode"; }

private:
    CUIUpgradeTree& m_tree;
    const SUpgradeNodeLooks& m_looks;
    CUIStatic* m_money{}; // the sign of a price that is too high
    CUIStaticItem m_picture;
    ui::UpgradeView m_upgrade;
    ui::ItemView m_kit;
};
