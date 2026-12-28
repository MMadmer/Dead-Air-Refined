// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/Map.h"

bool ui::MarkView::operator==(const MarkView& other) const
{
    const auto same = [](const std::optional<Fvector2>& a, const std::optional<Fvector2>& b) {
        return a.has_value() == b.has_value() && (!a || a->similar(*b));
    };
    return id == other.id && order == other.order && object == other.object && level == other.level &&
        at.similar(other.at) && heading == other.heading && storey == other.storey && on_level == other.on_level &&
        on_mini == other.on_mini && followed == other.followed && faint == other.faint && of_task == other.of_task &&
        color == other.color && appeared == other.appeared && timer == other.timer && same(way_out, other.way_out);
}

ui::Map& ui::map()
{
    static Map made;
    return made;
}
