// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/ItemDetails.h"

namespace ui
{
ItemDetails& item_details()
{
    static ItemDetails made;
    return made;
}

Comparison& comparison()
{
    static Comparison made;
    return made;
}

xr_string decimal(float value, int decimals, bool sign)
{
    string64 text;
    xr_sprintf(text, sign ? "%+.*f" : "%.*f", decimals, value);
    if (pstr mark = strchr(text, '.'))
    {
        pstr end = text + xr_strlen(text);
        while (end[-1] == '0')
            --end;
        *(end[-1] == '.' ? end - 1 : end) = 0;
        if (*mark)
            *mark = StringTable().translate("st_ui_decimal_mark").c_str()[0];
    }
    return xr_strcmp(text + (text[0] == '-' || text[0] == '+'), "0") ? text : "0";
}
} // namespace ui
