// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

namespace xray::render
{
class R_constant_table;

// The constants xms_user_<name> of a pass take the numbers of the modules (xrEngine/ShaderNumbers.h).
void bind_user_constants(R_constant_table& table);
} // namespace xray::render
