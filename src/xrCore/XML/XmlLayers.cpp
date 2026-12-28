// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "XmlLayers.h"

namespace
{
constexpr pcstr Mark = "under_mods";

const XmlNode* told(const XmlNode* node)
{
    while (node && node->GetKind() == XmlNode::Kind::Comment)
        node = node->NextSibling();
    return node;
}

bool same_attributes(const XmlNode& a, const XmlNode& b)
{
    const auto within = [](const XmlNode& one, const XmlNode& other)
    {
        for (const XmlAttribute* own = one.Attributes(); own; own = own->next)
        {
            const pcstr value = other.Attribute(own->name);
            if (!value || xr_strcmp(value, own->value))
                return false;
        }
        return true;
    };
    return within(a, b) && within(b, a);
}

// The text of an element that has one, which is its first child.
std::string_view text_of(const XmlNode& element)
{
    const XmlNode* first = told(element.FirstChild());
    return first && first->GetKind() == XmlNode::Kind::Text ? first->Value() : std::string_view{};
}

bool same_head(const XmlNode& a, const XmlNode& b) { return same_attributes(a, b) && text_of(a) == text_of(b); }

bool alone(const XmlNode& parent, pcstr tag)
{
    const XmlNode* first = parent.FirstElement(tag);
    return !first || !first->NextElement(tag);
}

class Overlay
{
public:
    Overlay(XmlTree& ours, bool later, bool by_nodes) : m_ours(ours), m_later(later), m_by_nodes(by_nodes) {}

    // Whether both have changed the same somewhere; ours is kept there.
    bool Disputed() const { return m_disputed; }

    void LayChildren(XmlNode& ours, const XmlNode& game, const XmlNode& mod, bool top)
    {
        for (const XmlNode* theirs = mod.FirstElement(); theirs; theirs = theirs->NextElement())
        {
            const pcstr tag = theirs->Value();
            const XmlNode* was = game.FirstElement(tag);
            XmlNode* own = ours.FirstElement(tag);
            // One of a list has no name to be found by: a list is one thing.
            if (!alone(mod, tag) || !alone(game, tag) || !alone(ours, tag))
            {
                if (mod.FirstElement(tag) == theirs && !same_lists(mod, game, tag))
                    LayList(ours, game, mod, tag, top);
                continue;
            }
            if (was && XmlLayers::same(*theirs, *was))
                continue;
            if (!own)
            {
                // What ours has no use for may still be asked for by the mod's script.
                if (!was || top)
                    m_ours.Append(ours, *theirs);
            }
            else if ((was && XmlLayers::same(*own, *was)) || (top && m_by_nodes))
                Replace(*own, *theirs);
            else if (was)
                LayElement(*own, *was, *theirs);
            else
                m_disputed = true;
        }
        if (m_later && !(top && m_by_nodes))
            DropChildren(ours, game, mod);
    }

private:
    // What the mod took out of the game's window goes from ours too.
    void DropChildren(XmlNode& ours, const XmlNode& game, const XmlNode& mod)
    {
        for (const XmlNode* was = game.FirstElement(); was; was = was->NextElement())
        {
            const pcstr tag = was->Value();
            if (mod.FirstElement(tag) || !ours.FirstElement(tag))
                continue;
            if (!same_lists(ours, game, tag))
            {
                m_disputed = true;
                continue;
            }
            while (XmlNode* own = ours.FirstElement(tag))
                m_ours.Remove(*own);
        }
    }

    static bool same_lists(const XmlNode& a, const XmlNode& b, pcstr tag)
    {
        const XmlNode *one = a.FirstElement(tag), *other = b.FirstElement(tag);
        while (one && other && XmlLayers::same(*one, *other))
            one = one->NextElement(tag), other = other->NextElement(tag);
        return !one && !other;
    }

    void LayList(XmlNode& ours, const XmlNode& game, const XmlNode& mod, pcstr tag, bool top)
    {
        const bool dropped = !ours.FirstElement(tag);
        if (dropped && !top && game.FirstElement(tag))
            return;
        if (!dropped && !same_lists(ours, game, tag) && !(top && m_by_nodes))
        {
            m_disputed = true;
            return;
        }
        while (XmlNode* old = ours.FirstElement(tag))
            m_ours.Remove(*old);
        for (const XmlNode* theirs = mod.FirstElement(tag); theirs; theirs = theirs->NextElement(tag))
            m_ours.Append(ours, *theirs);
    }

    void LayElement(XmlNode& ours, const XmlNode& game, const XmlNode& mod)
    {
        if (!same_head(mod, game))
        {
            if (same_attributes(ours, game) && text_of(mod) == text_of(game))
            {
                for (const XmlAttribute* theirs = mod.Attributes(); theirs; theirs = theirs->next)
                    m_ours.SetAttribute(ours, theirs->name, theirs->value);
                for (const XmlAttribute* was = game.Attributes(); was; was = was->next)
                    if (!mod.Attribute(was->name))
                        m_ours.RemoveAttribute(ours, was->name);
            }
            else
                m_disputed = true;
        }
        LayChildren(ours, game, mod, false);
    }

    void Replace(XmlNode& ours, const XmlNode& theirs)
    {
        m_ours.InsertBefore(ours, theirs);
        m_ours.Remove(ours);
    }

    XmlTree& m_ours;
    bool m_later, m_by_nodes;
    bool m_disputed{};
};
} // namespace

XmlLayers::Kind XmlLayers::kind_of(const XmlTree& layout)
{
    const XmlNode* root = layout.Root();
    const pcstr mark = root ? root->Attribute(Mark) : nullptr;
    if (!mark)
        return Kind::Plain;
    return xr_strcmp(mark, "nodes") ? Kind::Whole : Kind::Nodes;
}

pcstr XmlLayers::script_of(const XmlTree& layout)
{
    const XmlNode* root = layout.Root();
    return root ? root->Attribute("script") : nullptr;
}

bool XmlLayers::same(const XmlNode& a, const XmlNode& b)
{
    if (a.GetKind() != b.GetKind() || xr_strcmp(a.Value(), b.Value()) || !same_attributes(a, b))
        return false;
    const XmlNode *one = told(a.FirstChild()), *other = told(b.FirstChild());
    while (one && other && same(*one, *other))
        one = told(one->NextSibling()), other = told(other->NextSibling());
    return !one && !other;
}

bool XmlLayers::lay(XmlTree& ours, const XmlTree& game, const XmlTree& mod, bool later)
{
    if (!ours.Root() || !game.Root() || !mod.Root())
        return true;
    const bool by_nodes = later && kind_of(ours) == Kind::Nodes;
    Overlay overlay{ ours, later, by_nodes };
    overlay.LayChildren(*ours.Root(), *game.Root(), *mod.Root(), true);
    return !later || !overlay.Disputed();
}

bool XmlLayers::take(XmlTree& window, pcstr path)
{
    const XmlNode* from = window.beneath ? window.beneath->Root() : nullptr;
    XmlNode* into = window.Root();
    for (std::string_view rest{ path }; from && into && !rest.empty();)
    {
        const size_t end = rest.find(':');
        const std::string_view name = rest.substr(0, end);
        rest = end == rest.npos ? std::string_view{} : rest.substr(end + 1);

        from = from->FirstElement(name);
        XmlNode* const there = into->FirstElement(name);
        if (from && !there)
        {
            window.Append(*into, *from);
            return true;
        }
        into = there;
    }
    return false;
}
