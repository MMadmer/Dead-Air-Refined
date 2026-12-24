// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Texts: the configs, XML and what modules write in Lua data.
#include "../fuzz.h"

#include "xrCore/XML/XMLDocument.hpp"
#include "xrCore/XMS/xms_catalog.h"
#include "xrCore/XMS/xms_items.h"
#include "xrCore/XMS/xms_level_edits.h"
#include "xrCore/XMS/xms_level_things.h"
#include "xrCore/XMS/xms_ltx.h"
#include "xrCore/XMS/xms_luadata.h"
#include "xrCore/XMS/xms_netmark.h"
#include "xrCore/XMS/xms_tables.h"
#include "xrCore/XMS/xms_xml.h"
#include "xrCore/xr_ini.h"

namespace
{
constexpr std::string_view config = "[a]\nkey = 1, 2.5, \"three\" ; words\nbare\n[b]:a\n!key\nkey = <<END\nline\nEND\n[c]:a, b\n+list = one\n";
constexpr std::string_view window =
    "<?xml version=\"1.0\"?>\n<w>\n\t<!-- words -->\n\t<main x=\"0\" y=\"0\"><text font=\"a\">b &amp; c &#65;</text></main>\n</w>\n";

bool table_of(fuzz::Bytes bytes, XMS::LuaValue& value)
{
    const std::string text = fuzz::text(bytes);
    xr_string error;
    return XMS::ReadLuaData(text.c_str(), text.size(), value, error) && value.type == XMS::LuaValue::Table;
}
} // namespace

// Read, asked for what the engine asks a config for, and written.
FUZZ(ltx)
{
    fuzz::Stream file(bytes);
    CInifile ini(&file);
    for (const CInifile::Sect* section : ini.sections())
        for (const CInifile::Item& item : section->Data)
            if (item.second)
            {
                ini.r_float(section->Name, item.first.c_str());
                ini.r_fvector3(section->Name, item.first.c_str());
                ini.r_bool(section->Name, item.first.c_str());
                ini.r_string_wb(section->Name, item.first.c_str());
            }
    CMemoryWriter written;
    ini.save_as(written);
}
SEEDS(ltx)
{
    seeds.add(config);
    seeds.add_file("small_game/gamedata/configs/system.ltx");
    seeds.add_file("small_game/modules/first/mod.ltx");
    seeds.add("[a]\n[a]\n[b]:missing\nkey");
}

FUZZ(ltxp)
{
    const std::string text = fuzz::text(bytes);
    xr_vector<XMS::LtxDirective> directives;
    XMS::ParseLtxp(text.c_str(), text.size(), directives);
    fuzz::Stream file({reinterpret_cast<const u8*>(config.data()), config.size()});
    CInifile ini(&file);
    xr_vector<const XMS::LtxDirective*> list;
    for (const XMS::LtxDirective& directive : directives)
        list.push_back(&directive);
    XMS::DirectiveCounts counts;
    XMS::ApplyDirectives(ini, list.data(), list.size(), "foreign", 1, true, counts);
    CMemoryWriter written;
    ini.save_as(written);
}
SEEDS(ltxp)
{
    seeds.add_file("small_game/modules/first/patch/a_weapons.ltxp");
    seeds.add_file("small_game/modules/second/patch/weapons.ltxp");
    seeds.add("[a]\n+key = 4, 5\n-key = 1\n!bare\n[!b]\n[d]:a, c\nnew = 1\n#file misc\\trade.ltx\n[a]\nx\n");
}

FUZZ(luadata)
{
    XMS::LuaValue value;
    if (table_of(bytes, value))
    {
        xr_string why;
        XMS::UpgradeLuaData(value, "item", 1, nullptr, true, why);
    }
}
SEEDS(luadata)
{
    seeds.add("return { item = 1, a = 0x10, b = -1.5e3, [\"c d\"] = { 1, 2, { true, nil } }, e = [==[long]]]==], 'x\\n\\065' }");
    seeds.add_file("small_game/modules/first/items/tea.itemasset");
    seeds.add_file("small_game/modules/first/people/guide.npcasset");
    seeds.add_file("small_game/modules/first/gamedata/meshes/things/crate.meshasset");
}

FUZZ(item)
{
    XMS::LuaValue value;
    XMS::ItemPlan plan;
    xr_string why;
    if (table_of(bytes, value))
        XMS::PlanItem(value, "foreign", "a.itemasset", plan, why);
}
SEEDS(item)
{
    for (const char* name : {"tea", "z_ak", "roll", "newer", "code", "kind_of_bread"})
        seeds.add_file((std::string("small_game/modules/first/items/") + name + ".itemasset").c_str());
}

FUZZ(table)
{
    XMS::LuaValue value;
    if (!table_of(bytes, value))
        return;
    for (const XMS::TableKind kind : {XMS::TableKind::Trade, XMS::TableKind::Loot, XMS::TableKind::Recipes})
    {
        XMS::TablePlan plan;
        xr_string why;
        XMS::PlanTable(kind, value, plan, why);
    }
}
SEEDS(table)
{
    seeds.add_file("small_game/modules/first/economy/dead.lootasset");
    seeds.add_file("small_game/modules/first/economy/kitchen.recipeasset");
    seeds.add_file("small_game/modules/first/economy/military.tradeasset");
}

FUZZ(xml)
{
    XMLDocument document;
    if (!document.Set(fuzz::text(bytes).c_str(), false))
        return;
    document.Read("main:text", 0, "");
    document.ReadAttribInt("main", 0, "x");
    document.ReadAttribFlt("main", 0, "y");
    document.GetNodesNum("", 0, "main");
}
SEEDS(xml)
{
    seeds.add(window);
    seeds.add_file("small_game/gamedata/configs/ui/window.xml");
    seeds.add("<a><![CDATA[ <b> ]]><c d='1'/><!DOCTYPE x></a>");
}

FUZZ(xml_patch)
{
    XMLDocument document;
    document.Set(std::string(window).c_str(), false);
    XMS::ApplyXmlPatchText(document, fuzz::text(bytes).c_str(), "foreign");
}
SEEDS(xml_patch)
{
    seeds.add_file("small_game/modules/first/patch/window.xmlp");
    seeds.add_file("small_game/modules/second/patch/window.xmlp");
}

FUZZ(catalog)
{
    const std::string text = fuzz::text(bytes);
    XMS::Catalog::Index index;
    xr_string error;
    XMS::Catalog::ReadIndex(text, index, error);
    XMS::Catalog::Signed parts;
    XMS::Catalog::SplitSigned(text, parts, error);
    XMS::Catalog::PublicKey key;
    XMS::Catalog::ParsePublicKey(text, key);
}
SEEDS(catalog)
{
    const std::string key = "p256:" + std::string(86, 'A');
    const std::string signature = "[signature]\nkey = " + key + "\nkey_id = 0123456789abcdef\nsignature = " + std::string(86, 'A') + "\n";
    seeds.add("[index]\nformat = 1\nserial = 1\nissued = 2026-12-24\nmirror = https://example.org/\n[virustotal]\ntrusted = a, b\n"
              "[reviews]\nsalt = x\n[mods]\nfirst = nobody/first, " + key + ", 1.0.0, 2026-12-24\n[withdrawn]\n[revoked]\nfirst = 1.0.0, bad\n" +
        signature);
    seeds.add(key);
}

FUZZ(network_mark) { XMS::NetMark::TextUsesNetwork(fuzz::text(bytes)); }
SEEDS(network_mark) { seeds.add("local a = [==[ xms.http ]==] -- xms.http\n--[[ x ]] xms.http.get('a\\'b', \"c\")\n"); }

FUZZ(level_things)
{
    fuzz::write(fuzz::module_folder() + "levels\\place\\overlay.things", bytes);
    XMS::SetLevelThingsOwner(nullptr);
    XMS::LevelThings things;
    XMS::ReadLevelThings("place", things);
}
SEEDS(level_things)
{
    seeds.add_file("small_game/modules/first/levels/l_small/overlay.things");
    seeds.add_file("small_game/modules/second/levels/l_small/overlay.things");
}

FUZZ(level_cuts)
{
    fuzz::write(fuzz::module_folder() + "levels\\place\\overlay.cut", bytes);
    XMS::LevelCuts cuts;
    XMS::ReadLevelCuts("place", cuts);
}
SEEDS(level_cuts)
{
    CMemoryWriter file;
    file.w("XCU1", 4);
    for (const u32 word : {1u, 2u, 0u})
        file.w_u32(word);
    for (const float value : {1.f, 2.f, 3.f, 4.f, 5.f, 6.f, .5f})
        file.w_float(value);
    file.w_u32(1);
    for (const float value : {10.f, 0.f, 10.f, 2.f, 1.f, 2.f, 0.f, .25f})
        file.w_float(value);
    file.w_u32(3);
    file.w_u32(2);
    for (int i = 0; i < 6; ++i)
        file.w_float(float(i) * .1f);
    seeds.add(file);
}

FUZZ(level_ai_edits)
{
    fuzz::write(fuzz::module_folder() + "levels\\place\\overlay.aiedit", bytes);
    xr_vector<XMS::AiEdit> edits;
    XMS::ReadAiEdits("place", edits);
}
SEEDS(level_ai_edits)
{
    CMemoryWriter file;
    file.w("XAE1", 4);
    file.w_u32(1);
    file.w_u32(1);
    for (const float value : {1.f, 2.f, 0.f, .5f, 0.f, 1.f, 0.f})
        file.w_float(value);
    file.w_u32(1);
    seeds.add(file);
}
