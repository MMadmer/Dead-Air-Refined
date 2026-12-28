// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Inventory/UIInvUpgrade.h"

#include "xrInterface/Views/Inventory/UIUpgradeTree.h"
#include "xrInterface/Views/Items/UIItemPicture.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/UITextureMaster.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "xrUICore/ui_focus.h"

void SUpgradeNodeLooks::Read(CUIXml& xml, pcstr path)
{
    string256 node;
    const auto part = [&](pcstr name, Frect* at)
    {
        strconcat(node, path, ":", name);
        SUIShapeStyle style;
        if (!xml.NavigateToNode(node, 0))
            return style;
        if (at)
            *at = CUIXmlInit::GetFRect(xml, node, 0);
        if (const auto skin = UIShape::ReadSkin(xml, node, 0))
            style = skin->looks[SUIShapeSkin::Normal];
        return style;
    };

    size.set(xml.ReadAttribFlt(path, 0, "width"), xml.ReadAttribFlt(path, 0, "height"));
    back = part("back", nullptr);
    post = part("post", &post_at);
    lamp = part("lamp", &lamp_at);
    lamp_on = part("lamp_on", nullptr);
    cross = part("cross", &sign_at);
    wrench = part("wrench", nullptr);
    part("kit", &kit_at);
    part("picture", &picture_at);

    strconcat(node, path, ":picture");
    cut_left = xml.ReadAttribFlt(node, 0, "cut_left");
    cut = xml.ReadAttribFlt(node, 0, "cut");
    // by the order of ui::UpgradeState
    constexpr pcstr names[States]{"free", "installed", "closed", "taken", "tools", "money", "refused", "unknown"};
    for (size_t i = 0; i < States; ++i)
        tints[i] = UIShape::ReadColor(xml, node, names[i], 0xFFFFFFFF);
}

CUIUpgradeNode::CUIUpgradeNode(CUIUpgradeTree& tree, const SUpgradeNodeLooks& looks, CUIXml& xml, pcstr path)
    : CUIWindow("CUIUpgradeNode"), m_tree(tree), m_looks(looks)
{
    SetWndSize(looks.size);
    string256 node;
    strconcat(node, path, ":money");
    m_money = UIHelper::CreateStatic(xml, node, this, false);
    if (m_money)
        m_money->SetText(StringTable().GetCurrency().c_str());
    m_picture.SetOwner(this);
    UI().Focus().RegisterFocusable(this);
}

CUIUpgradeNode::~CUIUpgradeNode() { UI().Focus().UnregisterFocusable(this); }

void CUIUpgradeNode::Show(const ui::UpgradeView& upgrade)
{
    if (m_upgrade == upgrade)
        return;
    if (m_upgrade.picture != upgrade.picture)
    {
        CUITextureMaster::InitTexture(upgrade.picture.c_str(), &m_picture);
        Frect piece = m_picture.GetTextureRect();
        const float w = piece.width(), h = piece.height();
        piece.lt.x += w * m_looks.cut_left;
        piece.rb.x -= w * m_looks.cut;
        piece.lt.y += h * m_looks.cut;
        piece.rb.y -= h * m_looks.cut;
        m_picture.SetTextureRect(piece);
    }
    m_kit = upgrade.kit.empty() ? ui::ItemView{} : ui::items().of_section(upgrade.kit).value_or(ui::ItemView{});
    m_upgrade = upgrade;
    m_picture.SetTextureColor(m_looks.tints[size_t(upgrade.state)]);
    if (m_money)
        m_money->Show(upgrade.state == ui::UpgradeState::Money);
    Stale();
}

void CUIUpgradeNode::Place(const Fvector2& at, float scale)
{
    SetWndRect(Frect().set(at.x, at.y, at.x + m_looks.size.x * scale, at.y + m_looks.size.y * scale));
    const Frect& picture = m_looks.picture_at;
    if (m_money)
    {
        m_money->SetWndRect(
            Frect().set(picture.lt.x * scale, picture.lt.y * scale, picture.rb.x * scale, picture.rb.y * scale));
    }
}

void CUIUpgradeNode::Draw()
{
    const Frect& at = AbsoluteRect();
    const float sx = at.width() / m_looks.size.x, sy = at.height() / m_looks.size.y;
    const auto part = [&](const Frect& place)
    {
        return Frect().set(at.lt.x + place.lt.x * sx, at.lt.y + place.lt.y * sy, at.lt.x + place.rb.x * sx,
            at.lt.y + place.rb.y * sy);
    };

    UIShape::Draw(at, m_looks.back);
    if (!m_upgrade.picture.empty())
    {
        const Frect picture = part(m_looks.picture_at);
        m_picture.SetPos(picture.lt.x, picture.lt.y);
        m_picture.SetSize({picture.width(), picture.height()});
        m_picture.Render();
    }
    UIShape::Draw(part(m_looks.post_at), m_looks.post);
    UIShape::Draw(
        part(m_looks.lamp_at), m_upgrade.state == ui::UpgradeState::Installed ? m_looks.lamp_on : m_looks.lamp);

    switch (m_upgrade.state)
    {
    case ui::UpgradeState::Taken: UIShape::Draw(part(m_looks.sign_at), m_looks.cross); break;
    case ui::UpgradeState::Tools:
        if (!m_kit.section.empty())
            ItemPicture::Draw(m_kit, ItemPicture::Fit(m_kit, part(m_looks.kit_at), false), false, 0xFFFFFFFF);
        break;
    case ui::UpgradeState::Refused:
    case ui::UpgradeState::Unknown: UIShape::Draw(part(m_looks.sign_at), m_looks.wrench); break;
    default: break;
    }
    inherited::Draw();
}

bool CUIUpgradeNode::OnMouseDown(int button)
{
    if (button != MOUSE_1 || !m_tree.InSight())
        return false;
    m_tree.Press(*this);
    return true;
}

void CUIUpgradeNode::OnFocusReceive()
{
    // A part of a high tree lies outside of its window, where something else is under the cursor.
    if (!m_tree.InSight())
        return;
    inherited::OnFocusReceive();
    m_tree.LookAt(*this);
}
