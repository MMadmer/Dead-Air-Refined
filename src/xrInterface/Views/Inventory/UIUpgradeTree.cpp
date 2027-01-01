// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Inventory/UIUpgradeTree.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "xrUICore/ui_focus.h"

#include <limits>
#include <numeric>
#include <ranges>

namespace
{
struct BenchTreeLook
{
    float least, groups_apart, lane;
    void Read(const Tuning::Section& in)
    {
        in(least, "least", 0.01f, 1.f);
        in(groups_apart, "groups_apart");
        in(lane, "lane");
    }
};
const Tuning::Table<BenchTreeLook> g_bench_tree_look{"engine_bench_tree"};
} // namespace

void CUIUpgradeTree::Init(CUIXml& xml, pcstr path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    m_xml = &xml;
    strconcat(m_node_path, path, ":node");
    m_looks.Read(xml, m_node_path);

    const auto length = [&](pcstr name) { return xml.ReadAttribFlt(path, 0, name); };
    m_side = length("side");
    m_margin = length("margin");
    m_pair = length("pair");
    m_gap_least = length("gap_least");
    m_gap = length("gap");
    m_gap_most = length("gap_most");
    m_room = length("link_room");
    m_step = length("scroll_step");

    string256 node;
    const auto look = [&](pcstr name, float* width)
    {
        strconcat(node, path, ":", name);
        if (width)
            *width = xml.ReadAttribFlt(node, 0, "thickness");
        const auto skin = xml.NavigateToNode(node, 0) ? UIShape::ReadSkin(xml, node, 0) : nullptr;
        return skin ? skin->looks[SUIShapeSkin::Normal] : SUIShapeStyle{};
    };
    m_link = look("link", &m_link_width);
    m_thread = look("thread", &m_thread_width);
    m_focus = look("focus", nullptr);
    m_focus_out = xml.ReadAttribFlt(node, 0, "out");
}

void CUIUpgradeTree::Show(const ui::List<ui::UpgradeView>& upgrades, bool another)
{
    const size_t count = upgrades.Size();
    bool order = another || count != m_nodes.size();
    for (size_t i = 0; i < count && !order; ++i)
    {
        const ui::UpgradeView &is = upgrades[i], &was = m_nodes[i]->upgrade();
        order = is.id != was.id || is.column != was.column || is.row != was.row || is.group != was.group ||
            is.after != was.after;
    }

    while (m_nodes.size() > count)
    {
        DetachChild(m_nodes.back());
        m_nodes.pop_back();
    }
    while (m_nodes.size() < count)
    {
        auto* const node = xr_new<CUIUpgradeNode>(*this, m_looks, *m_xml, m_node_path);
        node->SetAutoDelete(true);
        AttachChild(node);
        m_nodes.push_back(node);
    }
    for (size_t i = 0; i < count; ++i)
        m_nodes[i]->Show(upgrades[i]);

    if (order)
    {
        const auto free = std::ranges::find_if(m_nodes, [](const CUIUpgradeNode* node)
        { return node->upgrade().state == ui::UpgradeState::Free; });
        m_looked = free != m_nodes.end() ? size_t(free - m_nodes.begin()) : 0;
        m_scroll = 0.f;
        Sort();
    }
    Join();
    Stale();
    if (on_look)
        on_look();
}

// Columns, what comes before what, and the branches that depend on nothing outside of them.
void CUIUpgradeTree::Sort()
{
    const size_t count = m_nodes.size();
    m_spots.assign(count, {});
    m_branches.clear();
    m_buses.clear();

    xr_vector<int> columns;
    for (const CUIUpgradeNode* node : m_nodes)
        columns.push_back(node->upgrade().column);
    std::ranges::sort(columns);
    columns.erase(std::ranges::unique(columns).begin(), columns.end());
    m_columns = columns.size();

    xr_vector<size_t> branch_of(count);
    std::iota(branch_of.begin(), branch_of.end(), size_t{});
    const auto join = [&](size_t a, size_t b)
    {
        const size_t from = branch_of[b], to = branch_of[a];
        std::ranges::replace(branch_of, from, to);
    };
    for (size_t i = 0; i < count; ++i)
    {
        const ui::UpgradeView& upgrade = m_nodes[i]->upgrade();
        Spot& spot = m_spots[i];
        spot.column = size_t(std::ranges::lower_bound(columns, upgrade.column) - columns.begin());
        for (size_t j = 0; j < count; ++j)
        {
            const ui::UpgradeView& other = m_nodes[j]->upgrade();
            if (j != i && std::ranges::find(upgrade.after, other.id) != upgrade.after.end())
            {
                spot.parents.push_back(j);
                join(j, i);
            }
            else if (j < i && other.group == upgrade.group)
                join(j, i);
        }
        if (spot.parents.empty())
            continue;
        const auto bus = std::ranges::find_if(m_buses, [&](const Bus& b)
        { return m_nodes[b.members.front()]->upgrade().group == upgrade.group && b.parents == spot.parents; });
        if (bus != m_buses.end())
            bus->members.push_back(i);
        else
            m_buses.push_back({spot.parents, {i}});
    }

    for (size_t name = 0; name < count; ++name)
    {
        Branch branch;
        for (size_t i = 0; i < count; ++i)
        {
            if (branch_of[i] == name)
                branch.nodes.push_back(i);
        }
        if (branch.nodes.empty())
            continue;
        std::ranges::stable_sort(branch.nodes, {}, [&](size_t i)
        { return std::pair(m_spots[i].column, m_nodes[i]->upgrade().row); });
        branch.first = m_spots[branch.nodes.front()].column;
        branch.last = m_spots[branch.nodes.back()].column;
        m_branches.push_back(std::move(branch));
    }
    // From the top as the schemes have them: by the highest cell, of a row by the leftmost.
    std::ranges::stable_sort(m_branches, {}, [&](const Branch& branch)
    {
        int row = std::numeric_limits<int>::max();
        for (const size_t i : branch.nodes)
            row = _min(row, m_nodes[i]->upgrade().row);
        return std::pair(row, branch.first);
    });
}

// Puts the branches one under another, those of different columns side by side. The answer is the height of all.
float CUIUpgradeTree::Pack(float gap)
{
    xr_vector<float> filled(m_columns, 0.f);
    float whole = 0.f;
    for (Branch& branch : m_branches)
    {
        // Of one group closer than of two.
        const auto between = [&](size_t above, size_t below)
        { return m_nodes[above]->upgrade().group == m_nodes[below]->upgrade().group ? m_pair : m_pair * g_bench_tree_look->groups_apart; };
        xr_vector<float> heights(m_columns, 0.f);
        for (size_t n = 0; n < branch.nodes.size(); ++n)
        {
            const size_t i = branch.nodes[n];
            float& height = heights[m_spots[i].column];
            m_spots[i].y = height > 0.f ? height + between(branch.nodes[n - 1], i) : 0.f;
            height = m_spots[i].y + m_height;
        }
        branch.height = *std::ranges::max_element(heights);

        float top = 0.f;
        for (size_t c = branch.first; c <= branch.last; ++c)
            top = _max(top, filled[c] > 0.f ? filled[c] + gap : 0.f);
        for (const size_t i : branch.nodes)
            m_spots[i].y += top + (branch.height - heights[m_spots[i].column]) * .5f;
        for (size_t c = branch.first; c <= branch.last; ++c)
            filled[c] = top + branch.height;
        whole = _max(whole, top + branch.height);
    }
    return whole;
}

float CUIUpgradeTree::Arrange(float height, float least, float most, float under)
{
    const float width = GetWidth() / UICore::get_current_kx();
    const float full = m_looks.size.x / UICore::get_current_kx();
    const float columns = float(_max(m_columns, size_t(1)));
    m_scale = clampr((width - m_side * 2.f - m_room * (columns - 1.f)) / (columns * full), g_bench_tree_look->least, 1.f);
    m_width = full * m_scale;
    m_height = m_looks.size.y * m_scale;

    // Two columns stand as far apart as three would.
    const float step = m_columns > 1 ? (width - m_side * 2.f - m_width) / _max(columns - 1.f, 2.f) : 0.f;
    const float left = (width - m_width - step * (columns - 1.f)) * .5f;
    for (Spot& spot : m_spots)
        spot.x = left + step * float(spot.column);

    const auto free = [&](float picture) { return height - under - m_margin * 2.f - picture; };
    float gap = m_gap;
    float tall = Pack(gap);
    float picture = free(tall);
    if (picture > most || picture < least)
    {
        picture = picture > most ? most : least;
        // The widest gap that fits: the tree grows with it evenly.
        float narrow = m_gap_least, wide = m_gap_most;
        for (int i = 0; i < 8; ++i)
        {
            gap = (narrow + wide) * .5f;
            (Pack(gap) <= free(picture) ? narrow : wide) = gap;
        }
        tall = Pack(narrow);
    }

    SetWndRect(Frect().set(GetWndPos().x, picture + under, GetWndPos().x + GetWidth(), height));
    m_top = m_margin + _max(free(picture) - tall, 0.f) * .5f;
    m_content = tall + m_margin * 2.f;
    Route();
    Place();
    Join();
    if (Scrolls() && m_looked < m_nodes.size())
        Reveal(*m_nodes[m_looked]);
    return picture;
}

// The steel between the nodes. Two uprights between the same columns that would lie on each other stand side by side.
void CUIUpgradeTree::Route()
{
    m_links.clear();
    const float half = m_link_width * .5f;
    xr_vector<std::pair<float, float>> spans(m_buses.size());
    for (size_t b = 0; b < m_buses.size(); ++b)
    {
        Bus& bus = m_buses[b];
        float from = flt_max, to = -flt_max;
        for (const xr_vector<size_t>* ends : {&bus.parents, &bus.members})
        {
            for (const size_t i : *ends)
            {
                from = _min(from, Middle(i));
                to = _max(to, Middle(i));
            }
        }
        spans[b] = {from, to};

        // The upright stands in the gap at the left of the members.
        const float right = m_spots[bus.members.front()].x;
        float left = _max(right - m_room, 0.f);
        for (const Spot& spot : m_spots)
        {
            if (spot.x + m_width <= right)
                left = _max(left, spot.x + m_width);
        }
        const float middle = (left + right) * .5f;
        bus.x = middle;
        for (int lane = 1; lane < 8; ++lane)
        {
            const bool taken = std::ranges::any_of(std::views::iota(size_t{}, b), [&](size_t other)
            {
                return _abs(m_buses[other].x - bus.x) < m_link_width && spans[other].first < to + half &&
                    spans[other].second > from - half;
            });
            if (!taken)
                break;
            const float aside = m_link_width * g_bench_tree_look->lane * float((lane + 1) / 2) * (lane & 1 ? -1.f : 1.f);
            bus.x = clampr(middle + aside, left + half, right - half);
        }

        const auto across = [&](float x0, float x1, float y)
        {
            if (x1 > x0)
                m_links.push_back(Frect().set(x0, y - half, x1, y + half));
        };
        for (const size_t i : bus.parents)
        {
            // A parent in the column of its child or after it is reached from the same gap.
            const float end = m_spots[i].x + m_width;
            end <= bus.x ? across(end, bus.x + half, Middle(i)) : across(bus.x - half, m_spots[i].x, Middle(i));
        }
        for (const size_t i : bus.members)
            across(bus.x - half, m_spots[i].x, Middle(i));
        if (to - from > .5f)
            m_links.push_back(Frect().set(bus.x - half, from - half, bus.x + half, to + half));
    }
}

// The thread from one installed upgrade to the next, and to the one looked at.
void CUIUpgradeTree::Join()
{
    m_threads.clear();
    const float half = m_thread_width * .5f;
    for (const Bus& bus : m_buses)
    {
        for (const size_t parent : bus.parents)
        {
            if (m_nodes[parent]->upgrade().state != ui::UpgradeState::Installed)
                continue;
            for (const size_t member : bus.members)
            {
                if (m_nodes[member]->upgrade().state != ui::UpgradeState::Installed && member != m_looked)
                    continue;
                const float y0 = Middle(parent), y1 = Middle(member);
                const float end = m_spots[parent].x + m_width;
                m_threads.push_back(end <= bus.x ? Frect().set(end, y0 - half, bus.x + half, y0 + half) :
                    Frect().set(bus.x - half, y0 - half, m_spots[parent].x, y0 + half));
                m_threads.push_back(Frect().set(bus.x - half, _min(y0, y1) - half, bus.x + half, _max(y0, y1) + half));
                m_threads.push_back(Frect().set(bus.x - half, y1 - half, m_spots[member].x, y1 + half));
            }
        }
    }
    Stale();
}

void CUIUpgradeTree::Place()
{
    m_scroll = clampr(m_scroll, 0.f, _max(m_content - GetHeight(), 0.f));
    const float kx = UICore::get_current_kx();
    for (size_t i = 0; i < m_nodes.size(); ++i)
        m_nodes[i]->Place({m_spots[i].x * kx, m_spots[i].y + m_top - m_scroll}, m_scale);
    Stale();
}

void CUIUpgradeTree::ScrollTo(float at)
{
    const float before = m_scroll;
    m_scroll = at;
    Place();
    if (!fsimilar(before, m_scroll))
        UI().Focus().Update(GetTop());
}

void CUIUpgradeTree::Reveal(const CUIWindow& inner)
{
    const Frect at = inner.GetWndRect();
    if (at.lt.y < m_margin)
        ScrollTo(m_scroll + at.lt.y - m_margin);
    else if (at.rb.y > GetHeight() - m_margin)
        ScrollTo(m_scroll + at.rb.y - GetHeight() + m_margin);
}

void CUIUpgradeTree::ForEachBefore(const std::function<void(const ui::UpgradeView&)>& call) const
{
    if (m_looked >= m_nodes.size())
        return;
    xr_vector<size_t> way{m_looked};
    xr_vector<bool> seen(m_nodes.size(), false);
    seen[m_looked] = true;
    while (!way.empty())
    {
        const size_t node = way.back();
        way.pop_back();
        for (const size_t parent : m_spots[node].parents)
        {
            if (seen[parent])
                continue;
            seen[parent] = true;
            way.push_back(parent);
            if (m_nodes[parent]->upgrade().state == ui::UpgradeState::Installed)
                call(m_nodes[parent]->upgrade());
        }
    }
}

void CUIUpgradeTree::LookAt(const CUIUpgradeNode& node)
{
    const auto it = std::ranges::find(m_nodes, &node);
    const size_t index = size_t(it - m_nodes.begin());
    if (it == m_nodes.end() || index == m_looked)
        return;
    m_looked = index;
    Join();
    if (on_look)
        on_look();
}

void CUIUpgradeTree::Press(const CUIUpgradeNode& node)
{
    LookAt(node);
    if (on_press)
        on_press(node.upgrade());
}

bool CUIUpgradeTree::InSight() const
{
    const Fvector2 at = UI().GetUICursor().GetCursorPosition();
    return AbsoluteRect().in(at.x, at.y);
}

bool CUIUpgradeTree::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    if (inherited::OnMouseAction(x, y, mouse_action))
        return true;
    if (!Scrolls() || (mouse_action != WINDOW_MOUSE_WHEEL_UP && mouse_action != WINDOW_MOUSE_WHEEL_DOWN))
        return false;
    ScrollTo(m_scroll + (mouse_action == WINDOW_MOUSE_WHEEL_UP ? -m_step : m_step));
    return true;
}

bool CUIUpgradeTree::ScrollAt(const Fvector2& /*at*/, const float by)
{
    if (!Scrolls())
        return false;
    ScrollTo(m_scroll + by);
    return true;
}

void CUIUpgradeTree::Draw()
{
    const Frect& at = AbsoluteRect();
    const float kx = UICore::get_current_kx();
    const Fvector2 from{at.lt.x, at.lt.y + m_top - m_scroll};
    const auto draw = [&](const xr_vector<Frect>& rects, const SUIShapeStyle& style)
    {
        for (const Frect& r : rects)
        {
            UIShape::Draw(Frect().set(from.x + r.lt.x * kx, from.y + r.lt.y, from.x + r.rb.x * kx, from.y + r.rb.y),
                style);
        }
    };

    UI().PushScissor(at);
    draw(m_links, m_link);
    draw(m_threads, m_thread);
    inherited::Draw();
    if (m_looked < m_nodes.size())
    {
        Frect frame = m_nodes[m_looked]->AbsoluteRect();
        frame.grow(m_focus_out * kx, m_focus_out);
        UIShape::Draw(frame, m_focus);
    }
    UI().PopScissor();
}
