// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// A value of an enumeration as a save holds it. A number past the last one names nothing: it is said in the log and read
// as the given value.
template <typename T>
T saved_value(pcstr what, s32 number, T last, T otherwise)
{
    if (number >= 0 && number <= s32(last))
        return T(number);

    Msg("! The save holds %d for %s, a number that means nothing: %d is taken", number, what, s32(otherwise));
    return otherwise;
}
