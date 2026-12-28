// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Kit/Icons.h"

namespace
{
xr_map<shared_str, ui_shader>& shaders()
{
    static xr_map<shared_str, ui_shader> made;
    return made;
}
} // namespace

const ui_shader& ui::icons::Of(const shared_str& texture)
{
    const shared_str name = texture.size() ? texture : shared_str(Equipment);
    const auto [it, first] = shaders().try_emplace(name);
    if (first)
        it->second->create("hud" DELIMITER "default", name.c_str());
    return it->second;
}

void ui::icons::Drop() { shaders().clear(); }
