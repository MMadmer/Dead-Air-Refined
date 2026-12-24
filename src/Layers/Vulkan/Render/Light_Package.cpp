#include "stdafx.h"
#include "Light_Package.h"

namespace xray::render
{
void light_Package::clear()
{
    v_point.clear();
    v_spot.clear();
    v_shadowed.clear();
}

void light_Package::sort()
{
    const auto wider = [](const light* l1, const light* l2) { return l1->range > l2->range; };
    if (v_point.size() > 1)
        std::stable_sort(v_point.begin(), v_point.end(), wider);
    if (v_spot.size() > 1)
        std::stable_sort(v_spot.begin(), v_spot.end(), wider);
    if (v_shadowed.size() > 1)
        std::stable_sort(v_shadowed.begin(), v_shadowed.end(), wider);
}
} // namespace xray::render
