// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "SkinSlices.h"

namespace xray::render
{
SkinSlice SkinSlice::plain()
{
    SkinSlice slice;
    slice.bones.push_back({0.f, 0.f, g_torn_limb->plain_bone, g_torn_limb->plain_bone});
    return slice;
}

void SkinSlices::load(const CInifile& settings)
{
    constexpr pcstr section = "gore_slices";
    const u32 across = g_torn_limb->slices_across, down = g_torn_limb->slices_down;
    m_known.clear();
    m_any = SkinSlice::plain();
    if (!settings.section_exist(section))
        return;
    for (const auto& line : settings.r_section(section).Data)
    {
        const pcstr text = line.second.c_str();
        const int items = text ? _GetItemCount(text) : 0;
        if (items < 2)
            continue;
        string128 item;
        SkinSlice slice;
        const u32 picture = u32(atoi(_GetItem(text, 0, item))) % (across * down);
        slice.size.set(1.f / float(across), 1.f / float(down));
        slice.corner.set(float(picture % across) / float(across), float(picture / across) / float(down));
        slice.palm = !xr_strcmp(_GetItem(text, 1, item), "palm");
        for (int i = 2; i < items; ++i)
        {
            _GetItem(text, i, item);
            const int numbers = _GetItemCount(item, ':');
            const auto number = [&](const int at) {
                string32 one;
                return float(atof(_GetItem(item, at, one, ':')));
            };
            if (numbers >= 3 && number(2) > 0.f && number(numbers - 1) > 0.f)
                slice.bones.push_back({number(0), number(1), number(2), number(numbers > 3 ? 3 : 2)});
            else
                Msg("! [%s] %s: '%s' is not a bone, which is its place, x and y, and its radius", section, line.first.c_str(), item);
        }
        if (!xr_strcmp(line.first, "any"))
            m_any = std::move(slice);
        else
            m_known.emplace_back(line.first, std::move(slice));
    }
}

const SkinSlice& SkinSlices::of(const pcstr bone) const
{
    const auto known = std::ranges::find_if(m_known, [bone](const auto& one) { return strstr(bone, one.first.c_str()); });
    return known != m_known.end() ? known->second : m_any;
}
} // namespace xray::render
