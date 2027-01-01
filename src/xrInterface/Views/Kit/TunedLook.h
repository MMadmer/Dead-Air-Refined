// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The signs and the colours as the data of the engine (xrCore/Tuning.h) write them.
#pragma once

#include "xrCore/Tuning.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/TunedColor.h"

namespace ui::tuned
{
// The sign called `word` (xrUICore/Static/UIShape.h); of one that is not known the log tells.
inline void Sign(const Tuning::Section& in, SUIShapeStyle::Kind& sign, pcstr key, const shared_str& word)
{
    if (word.size() && !UIShape::FindKind(word.c_str(), sign))
        Msg("! [%s] %s: there is no sign '%s'", in.name().c_str(), key, word.c_str());
}
inline void Sign(const Tuning::Section& in, SUIShapeStyle::Kind& sign, pcstr key)
{
    shared_str word;
    in(word, key);
    Sign(in, sign, key, word);
}
} // namespace ui::tuned
