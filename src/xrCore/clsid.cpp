#include "stdafx.h"
#pragma hdrstop

void CLSID2TEXT(CLASS_ID id, pstr text)
{
    text[8] = 0;
    for (int i = 7; i >= 0; i--)
    {
        text[i] = char(id & 0xff);
        id >>= 8;
    }
}

CLASS_ID TEXT2CLSID(pcstr text)
{
    VERIFY3(xr_strlen(text) <= 8, "Beer from creator CLASS_ID:", text);
    char buf[8];
    std::ranges::fill(buf, ' ');
    std::memcpy(buf, text, std::min(xr_strlen(text), std::size(buf)));
    return xray::make_clsid(buf[0], buf[1], buf[2], buf[3], buf[4], buf[5], buf[6], buf[7]);
}
