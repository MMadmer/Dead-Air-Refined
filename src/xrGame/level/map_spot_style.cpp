// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "level/map_spot_style.h"
#include "alife/map_location.h"

#include "xrCore/XML/XMLDocument.hpp"

#include <algorithm>

void MapSpotStyles::Read(const XMLDocument& map_spots, const float width_scale)
{
    m_xml = &map_spots;
    m_width_scale = width_scale;
    ++m_revision;
    m_nodes.clear();
    for (MapSpotStyle& style : m_styles)
        style = StyleOf(style.type);
}

u16 MapSpotStyles::Find(const shared_str& type)
{
    const auto found = std::ranges::find(m_styles, type, &MapSpotStyle::type);
    if (found != m_styles.end())
        return u16(found - m_styles.begin());
    m_styles.push_back(StyleOf(type));
    return u16(m_styles.size() - 1);
}

MapSpotStyle MapSpotStyles::StyleOf(const shared_str& type)
{
    MapSpotStyle style;
    style.type = type;
    if (!type.size() || !m_xml->NavigateToNode(type.c_str(), 0))
    {
        Msg("! map_spots.xml has no type [%s]: its locations are not shown on the maps", type.c_str());
        return style;
    }

    const pcstr path = type.c_str();
    const auto says = [&](const pcstr attribute) { return m_xml->ReadAttrib(path, 0, attribute, nullptr) != nullptr; };

    style.hint = m_xml->ReadAttrib(path, 0, "hint", "no hint");
    style.ttl = u32(std::max(m_xml->ReadAttribInt(path, 0, "ttl", 0), 0)) * 1000;
    style.flags.set(CMapLocation::eSerializable, says("store"));
    style.flags.set(CMapLocation::eHideInOffline, says("no_offline"));
    style.flags.set(CMapLocation::ePosToActor, says("pos_to_actor"));
    style.flags.set(CMapLocation::eTTL, style.ttl > 0);

    string512 look;
    strconcat(look, path, ":level_map");
    style.level = ReadLook(look, MapSpotKind::Plain, "level_map_spot_border");
    strconcat(look, path, ":mini_map");
    style.mini = ReadLook(look, MapSpotKind::MiniMap, "mini_map_spot_border");
    strconcat(look, path, ":complex_spot");
    style.complex = ReadLook(look, MapSpotKind::Complex, "complex_map_spot_border");

    if (style.level.spot != MapSpotLook::Nothing)
    {
        const pcstr spot = Node(style.level.spot).path.c_str();
        style.size.set(m_xml->ReadAttribFlt(spot, 0, "width", 0.f), m_xml->ReadAttribFlt(spot, 0, "height", 0.f));
        if (!m_xml->ReadAttribInt(spot, 0, "heading", 0))
            style.size.x *= m_width_scale;
    }
    return style;
}

MapSpotLook MapSpotStyles::ReadLook(const pcstr path, const MapSpotKind kind, const pcstr default_border)
{
    MapSpotLook look;
    if (!m_xml->NavigateToNode(path, 0))
        return look;

    const auto node = [&](const pcstr attribute, const pcstr by_default, const MapSpotKind node_kind) {
        const shared_str name = m_xml->ReadAttrib(path, 0, attribute, by_default);
        return name.size() ? FindNode(name, node_kind) : MapSpotLook::Nothing;
    };
    look.spot = node("spot", "", kind);
    look.pointer = node("pointer", "", MapSpotKind::Plain);
    look.border = node("spot_a", default_border, MapSpotKind::Plain);
    look.border_inactive = node("spot_na", "", MapSpotKind::Plain);
    return look;
}

u16 MapSpotStyles::FindNode(const shared_str& path, const MapSpotKind kind)
{
    const auto found = std::ranges::find_if(
        m_nodes, [&](const MapSpotNode& node) { return node.path == path && node.kind == kind; });
    if (found != m_nodes.end())
        return u16(found - m_nodes.begin());
    m_nodes.push_back({path, kind});
    return u16(m_nodes.size() - 1);
}
