// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/Items.h"

namespace ui
{
namespace
{
bool same(const std::optional<UIModelPicture>& a, const std::optional<UIModelPicture>& b)
{
    if (!a || !b)
        return a.has_value() == b.has_value();
    return a->visual == b->visual && a->bones == b->bones && a->gun == b->gun && a->turned == b->turned &&
        a->rotation.similar(b->rotation) && fsimilar(a->scale, b->scale) && a->offset.similar(b->offset);
}
} // namespace

bool ItemView::operator==(const ItemView& o) const
{
    return id == o.id && section == o.section && name == o.name && name_short == o.name_short && icon == o.icon &&
        layers == o.layers && same(model, o.model) && size.similar(o.size) && fsimilar(condition, o.condition) &&
        uses == o.uses && uses_most == o.uses_most && fsimilar(weight, o.weight) && price == o.price &&
        stack == o.stack && category == o.category && quest == o.quest && upgraded == o.upgraded &&
        equipped == o.equipped && refused == o.refused && refusal == o.refusal && rounds == o.rounds &&
        inside == o.inside && select_mode == o.select_mode;
}

ItemQueries& items()
{
    static ItemQueries made;
    return made;
}
} // namespace ui
