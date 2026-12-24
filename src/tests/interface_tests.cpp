// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the windows of the interface are made of: the pictures its XML describes. No screen is asked.
#include "ui_paper.h"

#include "xrUICore/ui_base.h"
#include "xrUICore/XML/UITextureMaster.h"
#include "xrUICore/XML/xrUIXmlParser.h"

TEST(interface, a_texture_nobody_describes_is_an_empty_record)
{
    CUIXml xml;
    CHECK(xml.Set("<w><file name='ui\\ui_sheet'><texture id='ui_known' x='10' y='20' width='30' height='40'/></file></w>"));
    CUITextureMaster::ParseShTexInfo(xml, true);

    const TEX_INFO known = CUITextureMaster::FindItem("ui_known");
    CHECK(!xr_strcmp(known.get_file_name(), "ui\\ui_sheet"));
    CHECK(known.rect.x1 == 10.f && known.rect.y1 == 20.f && known.rect.x2 == 40.f && known.rect.y2 == 60.f);
    const TEX_INFO instead = CUITextureMaster::FindItem("ui_nobody", "ui_known");
    CHECK(instead.file == known.file && instead.rect.x2 == known.rect.x2);

    for (const pcstr other : {pcstr(nullptr), "ui_nobody_either"})
    {
        const TEX_INFO nothing = CUITextureMaster::FindItem("ui_nobody", other);
        CHECK(!nothing.file.size() && !nothing.rect.width() && !nothing.rect.height() && !nothing.rect.x1);
    }
    CUITextureMaster::FreeTexInfo();
}
