// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "Layers/Vulkan/Render/UserConstants.h"

#include "xrEngine/ShaderNumbers.h"

#include <array>

namespace xray::render
{
namespace
{
class UserNumber final : public R_frame_setup
{
public:
    void setup(CBackend& cmd_list, R_constant* C) override { cmd_list.set_c(C, ShaderNumbers::Get(m_slot)); }
    void take(u32 slot) { m_slot = slot; }

private:
    u32 m_slot{};
};

// One of every number: passes are one pass while their constants have one setup.
UserNumber& setup_of(u32 slot)
{
    static std::array<UserNumber, ShaderNumbers::most> setups = [] {
        std::array<UserNumber, ShaderNumbers::most> made;
        for (u32 i = 0; i < ShaderNumbers::most; ++i)
            made[i].take(i);
        return made;
    }();
    return setups[slot];
}

bool is_vector(R_constant& constant)
{
    if (constant.type != RC_float)
        return false;
    bool everywhere = true;
    constant.each_place([&](gvk::Stage, u32, const R_constant_load& load)
        { everywhere = everywhere && (load.cls == RC_1x4 || load.cls == RC_1x3 || load.cls == RC_1x2); });
    return everywhere;
}
} // namespace

void bind_user_constants(R_constant_table& table)
{
    for (const ref_constant& constant : table.table)
    {
        const std::string_view name = constant->name.c_str();
        // (A texture and its sampler may have such a name: they are no numbers.)
        if (!name.starts_with(ShaderNumbers::prefix) || constant->type >= RC_sampler)
            continue;
        if (!is_vector(*constant))
            Msg("! shader constant %s: only float4, float3 and float2 take the numbers of a module", name.data());
        else if (const auto slot = ShaderNumbers::Slot(name.substr(ShaderNumbers::prefix.size())))
            constant->handler = &setup_of(*slot);
        else
            Msg("! shader constant %s: a name is up to %zu of a-z, 0-9 and _, and there are %u of them at most", name.data(),
                ShaderNumbers::longest_name, ShaderNumbers::most);
    }
}
} // namespace xray::render
