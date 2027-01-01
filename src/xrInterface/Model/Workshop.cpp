// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/Workshop.h"

ui::Workshop& ui::workshop()
{
    static Workshop model;
    return model;
}

shared_str ui::sum_words(u32 sum)
{
    string32 digits;
    xr_sprintf(digits, "%u", sum);
    const size_t count = xr_strlen(digits);
    xr_string words;
    for (size_t i = 0; i < count; ++i)
    {
        if (i && (count - i) % 3 == 0)
            words += ' ';
        words += digits[i];
    }
    return words.append(" ").append(StringTable().GetCurrency().c_str()).c_str();
}

shared_str ui::change_words(int sum) { return xr_string(sum < 0 ? "-" : "+").append(sum_words(u32(std::abs(sum))).c_str()).c_str(); }
