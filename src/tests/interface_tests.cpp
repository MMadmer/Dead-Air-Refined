// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the windows of the interface are made of: the pictures its XML describes and the frames of the animated ones. No
// screen is asked.
#include "ui_paper.h"

#include "xrUICore/ui_base.h"
#include "xrUICore/Static/UIAnimatedStatic.h"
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

TEST(interface, the_frames_of_a_picture_follow_its_rows)
{
    CUIFrames frames;
    frames.offset.set(4.f, 8.f);
    frames.size.set(32.f, 16.f);
    frames.count = 16;
    frames.columns = 8;
    frames.duration = 1000; // 63 ms a frame

    CHECK(frames.At(0) == 0 && frames.At(62) == 0 && frames.At(63) == 1);
    CHECK(frames.At(945) == 15 && frames.At(1000) == 15);
    const Frect first = frames.Rect(0), eighth = frames.Rect(7), ninth = frames.Rect(8);
    CHECK(first.x1 == 4.f && first.y1 == 8.f && first.x2 == 36.f && first.y2 == 24.f);
    CHECK(eighth.x1 == 4.f + 7 * 32.f && eighth.y1 == 8.f);
    CHECK(ninth.x1 == 4.f && ninth.y1 == 24.f && ninth.y2 == 40.f);

    // More frames than there are milliseconds.
    frames.duration = 10;
    for (u32 elapsed = 0; elapsed <= 10; ++elapsed)
        CHECK(frames.At(elapsed) == elapsed);
}
