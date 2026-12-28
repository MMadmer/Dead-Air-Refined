// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/xrCore.h"

#include "xrCore/XML/XmlLayers.h"

#include "check.h"

#include <memory>
#include <string>

// Two versions of one layout, ours and a mod's, both made of the game's (XmlLayers.h).
namespace
{
constexpr pcstr game = R"(<w>
    <frame x="0" y="0" width="100"><title x="5"/><old x="1"/></frame>
    <music random="0"><track>menu</track></music>
    <hint x="10"/>
    <row a="1"/><row a="2"/>
</w>)";

constexpr pcstr ours_whole = R"(<w under_mods="whole">
    <frame x="7" y="0" width="300"><title x="9"/><plate/></frame>
    <music random="0"><!-- the same --><track>menu</track></music>
    <hint x="20"/>
    <row a="1"/><row a="2"/>
</w>)";

struct Laid
{
    XmlTree tree;
    bool ours{};

    const XmlNode* at(std::initializer_list<pcstr> path) const
    {
        const XmlNode* node = tree.Root();
        for (const pcstr tag : path)
            node = node ? node->FirstElement(tag) : nullptr;
        return node;
    }
    std::string value(std::initializer_list<pcstr> path, pcstr attribute) const
    {
        const XmlNode* node = at(path);
        const pcstr text = node ? node->Attribute(attribute) : nullptr;
        return text ? text : "none";
    }
};

std::unique_ptr<Laid> lay(pcstr ours, pcstr mod, bool later)
{
    auto laid = std::make_unique<Laid>();
    XmlTree was, theirs;
    CHECK(laid->tree.Parse(ours) && was.Parse(game) && theirs.Parse(mod));
    laid->ours = XmlLayers::lay(laid->tree, was, theirs, later);
    return laid;
}

std::string with(std::string text, std::string_view from, std::string_view to)
{
    return text.replace(text.find(from), from.size(), to);
}
} // namespace

TEST(xml_layers, what_a_mod_adds_lies_over_ours)
{
    const std::string mod = with(with(game, "<hint", "<oxygen x=\"3\"/>\n<hint"), "<old", "<mask y=\"4\"/><old");
    for (const bool later : {false, true})
    {
        const auto laid = lay(ours_whole, mod.c_str(), later);
        CHECK(laid->ours);
        CHECK(laid->value({"oxygen"}, "x") == "3");
        CHECK(laid->value({"frame", "mask"}, "y") == "4");
        CHECK(laid->value({"frame"}, "width") == "300");
        CHECK(laid->at({"frame", "plate"}));
        CHECK(!laid->at({"frame", "old"}));
    }
}

TEST(xml_layers, what_ours_left_alone_is_the_mods)
{
    const std::string mod = with(with(game, "<track>menu</track>", "<track>one</track><track>two</track>"), "a=\"2\"", "a=\"5\"");
    const auto laid = lay(ours_whole, mod.c_str(), true);
    CHECK(laid->ours);
    const XmlNode* track = laid->at({"music", "track"});
    CHECK(track && track->FirstChild() && !xr_strcmp(track->FirstChild()->Value(), "one") && track->NextElement("track"));
    const XmlNode* row = laid->at({"row"});
    CHECK(row && row->NextElement("row") && !xr_strcmp(row->NextElement("row")->Attribute("a"), "5"));
    CHECK(laid->value({"hint"}, "x") == "20");
}

TEST(xml_layers, the_later_window_is_right_as_a_whole)
{
    const std::string mod = with(game, "<hint x=\"10\"", "<hint x=\"99\"");
    CHECK(!lay(ours_whole, mod.c_str(), true)->ours);

    const auto before = lay(ours_whole, mod.c_str(), false);
    CHECK(before->ours);
    CHECK(before->value({"hint"}, "x") == "20");
}

TEST(xml_layers, things_of_their_own_are_judged_one_by_one)
{
    const std::string ours = with(ours_whole, "whole", "nodes");
    const std::string mod = with(game, "<hint x=\"10\"", "<hint x=\"99\"");
    const auto laid = lay(ours.c_str(), mod.c_str(), true);
    CHECK(laid->ours);
    CHECK(laid->value({"hint"}, "x") == "99");
    CHECK(laid->value({"frame"}, "width") == "300");
    CHECK(lay(ours.c_str(), mod.c_str(), false)->value({"hint"}, "x") == "20");
}

TEST(xml_layers, the_same_file_changes_nothing)
{
    XmlTree untouched;
    CHECK(untouched.Parse(ours_whole));
    const std::string mod = with(game, "<hint x=\"10\"/>", "<!-- moved --><hint  x='10' ></hint>");
    const auto laid = lay(ours_whole, mod.c_str(), true);
    CHECK(laid->ours);
    CHECK(XmlLayers::same(*laid->tree.Root(), *untouched.Root()));
}

TEST(xml_layers, what_a_mod_took_out_is_gone)
{
    // Ours had left it alone: it goes. Ours had changed it: the window is the mod's.
    const std::string no_music = with(game, "<music random=\"0\"><track>menu</track></music>", "");
    const auto laid = lay(ours_whole, no_music.c_str(), true);
    CHECK(laid->ours);
    CHECK(!laid->at({"music"}));
    CHECK(laid->at({"frame", "plate"}));
    CHECK(lay(ours_whole, no_music.c_str(), false)->at({"music"}));

    const std::string no_hint = with(game, "<hint x=\"10\"/>", "");
    CHECK(!lay(ours_whole, no_hint.c_str(), true)->ours);
    const std::string ours = with(ours_whole, "whole", "nodes");
    CHECK(lay(ours.c_str(), no_hint.c_str(), true)->at({"hint"}));

    const std::string no_attribute = with(game, "<music random=\"0\">", "<music>");
    const std::string changed = with(ours_whole, "<track>menu</track>", "<track>ours</track>");
    CHECK(lay(changed.c_str(), no_attribute.c_str(), true)->value({"music"}, "random") == "none");
}

TEST(xml_layers, what_is_missing_comes_from_beneath)
{
    Laid window;
    const auto beneath = std::make_shared<XmlTree>();
    CHECK(window.tree.Parse(with(game, "<title x=\"5\"/>", "").c_str()) && beneath->Parse(ours_whole));
    CHECK(!XmlLayers::take(window.tree, "frame:title"));

    window.tree.beneath = beneath;
    CHECK(XmlLayers::take(window.tree, "frame:title"));
    CHECK(window.value({"frame", "title"}, "x") == "9");
    CHECK(window.value({"frame"}, "width") == "100");
    CHECK(!XmlLayers::take(window.tree, "frame:title"));
    CHECK(!XmlLayers::take(window.tree, "frame:none"));

    // A copy to be edited stands over the same.
    XmlTree copy;
    copy.CopyFrom(window.tree);
    CHECK(copy.beneath == beneath);
}
