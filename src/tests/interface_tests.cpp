// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the windows of the interface are made of: the layouts they share, the pictures the XML describes, the frames of the
// animated ones, the colours. No screen is asked.
#include "ui_paper.h"

#include "xrCore/XMS/xms_xml.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/Static/UIAnimatedStatic.h"
#include "xrUICore/XML/UITextureMaster.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
pcstr layout_line(const CUIXml& layout) { return layout.Read("line", 0, "none"); }

bool load_layout(CUIXml& layout, pcstr file = "layout.xml", bool once = false)
{
    return once ? layout.LoadOnce(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, file, false) :
                  layout.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, file, false);
}
} // namespace

TEST(interface, windows_of_one_layout_read_one_tree)
{
    const tests::Configs configs;
    configs.Lay("ui\\", "layout.xml", "<w><line>first</line><box a=\"1\"/></w>");

    CUIXml one, other, alone;
    CHECK(load_layout(one) && load_layout(other) && load_layout(alone, "layout.xml", true));
    CHECK(one.GetRoot() && one.GetRoot() == other.GetRoot() && alone.GetRoot() != one.GetRoot());
    CHECK(!xr_strcmp(other.m_xml_file_name, one.m_xml_file_name) && other.m_xml_file_name[0]);
    CHECK(!load_layout(alone, "nobody_wrote_it.xml"));

    // A place in the document is of its reader alone.
    one.SetLocalRoot(one.NavigateToNode("box"));
    CHECK(!other.GetLocalRoot());
    CUIXml later;
    CHECK(load_layout(later) && !later.GetLocalRoot());
    CHECK(load_layout(one) && !one.GetLocalRoot());
    CUIXml::ForgetLayouts();
}

TEST(interface, a_layout_changed_by_one_window_stays_for_the_others)
{
    const tests::Configs configs;
    configs.Lay("ui\\", "layout.xml", "<w><!-- of a file --><line>first</line><box a=\"1\" b=\"2\"><line>inner</line></box></w>");

    CUIXml reader, writer;
    CHECK(load_layout(reader) && load_layout(writer));
    XMS::ApplyXmlPatchText(writer,
        "<xms-patch target=\"ui\\layout.xml\"><set-attr node=\"box\" name=\"a\" value=\"7\"/>"
        "<append into=\"box\"><extra/></append></xms-patch>", "test");
    CHECK(writer.ReadAttribInt("box", 0, "a", 0) == 7 && writer.NavigateToNode("box:extra"));
    // The rest of it is a copy.
    CHECK(writer.ReadAttribInt("box", 0, "b", 0) == 2 && !xr_strcmp(layout_line(writer), "first"));
    CHECK(!xr_strcmp(writer.Read("box:line", 0, ""), "inner"));

    CUIXml later;
    CHECK(load_layout(later));
    for (const CUIXml* layout : {&reader, &later})
        CHECK(layout->ReadAttribInt("box", 0, "a", 0) == 1 && !layout->NavigateToNode("box:extra"));

    // A tree of its own is changed where it stands.
    const XML_NODE root = writer.GetRoot();
    writer.EditTree().SetAttribute(*root, "own", "1");
    CHECK(writer.GetRoot() == root);
    CUIXml::ForgetLayouts();
}

TEST(interface, a_layout_is_read_again_after_a_reset_and_when_the_configs_are)
{
    const tests::Configs configs;
    configs.Lay("ui\\", "layout.xml", "<w><line>first</line></w>");
    CUIXml before;
    CHECK(load_layout(before));

    // Read again with the folder.
    configs.Lay("ui\\", "layout.xml", "<w><line>the second</line></w>");
    CUIXml after;
    CHECK(load_layout(after) && !xr_strcmp(layout_line(after), "the second"));
    CHECK(!xr_strcmp(layout_line(before), "first"));

    // Files written elsewhere are no reason.
    tests::lay_game_file("sounds\\", "note.txt", "x");
    CUIXml same;
    CHECK(load_layout(same) && same.GetRoot() == after.GetRoot());

    CUIXml::ForgetLayouts();
    CHECK(load_layout(same) && same.GetRoot() != after.GetRoot() && !xr_strcmp(layout_line(same), "the second"));
    CUIXml::ForgetLayouts();
}

TEST(interface, a_texture_nobody_describes_is_an_empty_record)
{
    CUIXml xml;
    CHECK(xml.Set("<w><file name='ui\\ui_sheet'><texture id='ui_known' x='10' y='20' width='30' height='40'/></file></w>"));
    CUITextureMaster::ParseShTexInfo(xml, true);

    const TEX_INFO known = CUITextureMaster::FindItem("ui_known");
    CHECK(!xr_strcmp(known.get_file_name(), "ui\\ui_sheet"));
    CHECK(known.rect.lt.x == 10.f && known.rect.lt.y == 20.f && known.rect.rb.x == 40.f && known.rect.rb.y == 60.f);
    const TEX_INFO instead = CUITextureMaster::FindItem("ui_nobody", "ui_known");
    CHECK(instead.file == known.file && instead.rect.rb.x == known.rect.rb.x);

    for (const pcstr other : {pcstr(nullptr), "ui_nobody_either"})
    {
        const TEX_INFO nothing = CUITextureMaster::FindItem("ui_nobody", other);
        CHECK(!nothing.file.size() && !nothing.rect.width() && !nothing.rect.height() && !nothing.rect.lt.x);
    }
    CUITextureMaster::FreeTexInfo();
}

TEST(interface, an_unknown_colour_is_the_default)
{
    const tests::Configs configs;
    configs.Lay("ui\\", "color_defs.xml", "<colors><color name=\"known\" r=\"1\" g=\"2\" b=\"3\"/></colors>");
    CUIXmlInitBase::InitColorDefs();

    CUIXml xml;
    CHECK(xml.Set("<w><c color='known'/><c color='#0A0B0C0D'/><c color='#0A0B0C'/><c g='9'/>"
                  "<c color='nobody'/><c color='#0A0B'/><c color='#0A0B0G'/><c color=''/></w>"));
    constexpr u32 fallback = color_rgba(5, 6, 7, 8);
    const u32 expected[]{color_rgba(1, 2, 3, 255), color_rgba(10, 11, 12, 13), color_rgba(10, 11, 12, 255),
        color_rgba(5, 9, 7, 8), fallback, fallback, fallback, fallback};
    for (int i = 0; i < int(std::size(expected)); ++i)
        CHECK(CUIXmlInitBase::GetColor(xml, "c", i, fallback) == expected[i], "colour %d", i);
    // Asked again, a name nobody knows is still nobody's.
    u32 color = fallback;
    CHECK(!CUIXmlInitBase::GetColor("nobody", color) && color == fallback);
    CUIXmlInitBase::DeleteColorDefs();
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
    CHECK(first.lt.x == 4.f && first.lt.y == 8.f && first.rb.x == 36.f && first.rb.y == 24.f);
    CHECK(eighth.lt.x == 4.f + 7 * 32.f && eighth.lt.y == 8.f);
    CHECK(ninth.lt.x == 4.f && ninth.lt.y == 24.f && ninth.rb.y == 40.f);

    // More frames than there are milliseconds.
    frames.duration = 10;
    for (u32 elapsed = 0; elapsed <= 10; ++elapsed)
        CHECK(frames.At(elapsed) == elapsed);
}
