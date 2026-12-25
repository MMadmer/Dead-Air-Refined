// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/ui/UIItemPicture.h"

#include "item/CustomOutfit.h"
#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/UIRender.h"
#include "item/Weapon.h"
#include "item/WeaponBinoculars.h"
#include "item/WeaponKnife.h"
#include "item/inventory_item.h"
#include "xrCommon/xr_set.h"
#include "xrCommon/xr_unordered_map.h"
#include "object/GameObject.h"
#include "Include/xrRender/UIModelPicture.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/Windows/UIWindow.h"

int g_ui_icons_3d = 1;

namespace
{
constexpr pcstr ATLAS = "ui" DELIMITER "ui_icon_equipment";

struct SectionPicture
{
    bool pictured{};
    bool chosen{}; // the section asks for the picture itself
    bool layered{}; // the icon is put together from several (Nicon_layer)
    bool own_model{}; // icon_3d_visual, not the model the object wears
    UIModelPicture model;
};

const CInifile* g_ini{}; // the configs everything below was read from
bool g_atlas_replaced{};
xr_set<xr_string> g_shared_models; // worn by sections with different icons
xr_unordered_map<shared_str, SectionPicture> g_sections;

xr_string model_name(pcstr visual)
{
    xr_string name = visual;
    for (char& c : name)
        c = c == '/' ? '\\' : char(tolower(u8(c)));
    if (name.ends_with(".ogf"))
        name.resize(name.size() - 4);
    return name;
}

// The atlas from anywhere but the game's own archives is a mod's, and its pictures are what the mod wants to be seen.
bool atlas_replaced()
{
    string_path path;
    if (!FS.exist_newest(path, "$game_textures$", ATLAS, {".dds", ".ktx2"}))
        return false;
    const CLocatorAPI::file* file = FS.GetFileDesc(path);
    if (!file || file->vfs >= FS.m_archives.size())
        return true;
    const std::string_view archive = FS.m_archives[file->vfs].path.c_str();
    const std::string_view name = archive.substr(archive.find_last_of("\\/") + 1);
    return std::ranges::none_of(std::initializer_list<std::string_view>{"textures.", "xtra.", "xtra_dar2.", "xtra_dead_air_x64"},
        [name](std::string_view own) { return name.starts_with(own); });
}

// Many sections wear a stand-in for their model - one box for a dozen foods -, and only their icons tell them apart. The
// picture of such a model is the section's that is named like it.
bool tells_apart(const shared_str& section, pcstr visual)
{
    const xr_string model = model_name(visual);
    if (!g_shared_models.contains(model))
        return true;
    const auto letters = [](std::string_view text) {
        xr_string out;
        for (const char c : text)
            if (isalnum(u8(c)))
                out += char(tolower(u8(c)));
        return out;
    };
    return letters(section.c_str()) == letters(std::string_view(model).substr(model.find_last_of('\\') + 1));
}

SectionPicture read_section(const shared_str& section)
{
    const CInifile& ini = *pSettings;
    SectionPicture p;
    p.own_model = ini.line_exist(section, "icon_3d_visual");
    p.chosen = ini.read_if_exists<bool>(section, "icon_3d", p.own_model);
    const pcstr visual = ini.read_if_exists<pcstr>(section, p.own_model ? "icon_3d_visual" : "visual", nullptr);
    if (!visual || !visual[0])
        return p;

    const pcstr texture = ini.read_if_exists<pcstr>(section, "icons_texture", nullptr);
    const bool own_icon = texture && texture[0] ? xr_stricmp(texture, ATLAS) != 0 : g_atlas_replaced;
    p.pictured = p.chosen || (!ini.line_exist(section, "icon_3d") && !own_icon && tells_apart(section, visual));
    p.layered = ini.line_exist(section, "0icon_layer") || ini.line_exist(section, "1icon_layer");

    p.model.visual = visual;
    p.model.turned = ini.read_if_exists(p.model.rotation, section, "icon_3d_rotation");
    p.model.scale = std::clamp(ini.read_if_exists<float>(section, "icon_3d_scale", 1.f), 0.1f, 5.f);
    ini.read_if_exists(p.model.offset, section, "icon_3d_offset");
    return p;
}

const SectionPicture& section_picture(const shared_str& section)
{
    if (g_ini != pSettings)
        ItemPicture::ReadSections();
    const auto [it, fresh] = g_sections.try_emplace(section);
    if (fresh)
        it->second = read_section(section);
    return it->second;
}

// Whether the model has the bone the attachment hangs on: without it the picture would not show what the icon shows.
bool shows_attachments(CWeapon& weapon, IKinematics* skeleton)
{
    const auto shows = [skeleton](std::initializer_list<pcstr> bones) {
        return skeleton && std::ranges::any_of(bones, [skeleton](pcstr bone) { return skeleton->LL_BoneID(bone) != BI_NONE; });
    };
    return (!weapon.ScopeAttachable() || !weapon.IsScopeAttached() || shows({"wpn_scope"})) &&
        (!weapon.SilencerAttachable() || !weapon.IsSilencerAttached() || shows({"wpn_silencer"})) &&
        (!weapon.GrenadeLauncherAttachable() || !weapon.IsGrenadeLauncherAttached() ||
            shows({"wpn_launcher", "wpn_grenade_launcher"}));
}
} // namespace

void ItemPicture::ReadSections()
{
    g_ini = pSettings;
    g_sections.clear();
    g_shared_models.clear();
    g_atlas_replaced = atlas_replaced();

    using Cell = std::array<xr_string, 5>;
    xr_unordered_map<xr_string, Cell> first;
    const CInifile& ini = *pSettings;
    for (const CInifile::Sect* section : ini.sections())
    {
        const shared_str& name = section->Name;
        const pcstr visual = ini.read_if_exists<pcstr>(name, "visual", nullptr);
        if (!visual || !visual[0] || !ini.line_exist(name, "inv_grid_x"))
            continue;
        Cell cell;
        constexpr pcstr keys[] = {"icons_texture", "inv_grid_x", "inv_grid_y", "inv_grid_width", "inv_grid_height"};
        for (u32 i = 0; i < std::size(keys); ++i)
            if (const pcstr value = ini.read_if_exists<pcstr>(name, keys[i], nullptr))
                cell[i] = value;
        xr_string model = model_name(visual);
        if (const auto [it, fresh] = first.try_emplace(model, cell); !fresh && it->second != cell)
            g_shared_models.insert(std::move(model));
    }
}

std::optional<UIModelPicture> ItemPicture::Of(const shared_str& section)
{
    const SectionPicture& p = section_picture(section);
    if (!p.pictured || (p.layered && !p.chosen))
        return {};
    return p.model;
}

std::optional<UIModelPicture> ItemPicture::Of(CInventoryItem& item)
{
    const SectionPicture& p = section_picture(item.m_section_id);
    if (!p.pictured)
        return {};

    CWeapon* weapon = item.cast_weapon();
    // An outfit on the ground is the same crumpled bundle for all of them; the icon shows the suit.
    if (!p.chosen && ((p.layered && !weapon) || smart_cast<CCustomOutfit*>(&item)))
        return {};

    UIModelPicture model = p.model;
    model.gun = weapon && !smart_cast<CWeaponKnife*>(weapon) && !smart_cast<CWeaponBinoculars*>(weapon);
    if (p.own_model)
        return model;

    CGameObject& object = item.object();
    IRenderVisual* visual = object.Visual();
    IKinematics* skeleton = visual ? visual->dcast_PKinematics() : nullptr;
    if (weapon && !p.chosen && !shows_attachments(*weapon, skeleton))
        return {};
    if (object.cNameVisual().size())
        model.visual = object.cNameVisual();
    if (skeleton)
        model.bones = skeleton->LL_GetBonesVisible();
    return model;
}

bool ItemPicture::Draw(CUIStatic& window, const UIModelPicture& model)
{
    const u32 color = window.GetTextureColor();
    if (!g_ui_icons_3d || !color_get_A(color) || UI().m_currentPointType == IUIRender::pttLIT)
        return false;

    // The size apart from the place: equal cells share one picture wherever the pixels of the screen cut them.
    Frect rect;
    window.GetAbsoluteRect(rect);
    Fvector2 at, size;
    UI().ClientToScreenScaled(at, rect.lt.x, rect.lt.y);
    UI().ClientToScreenScaled(size, rect.width(), rect.height());
    Irect pixels;
    pixels.lt.set(iFloor(at.x + 0.5f), iFloor(at.y + 0.5f));
    pixels.rb.set(pixels.lt.x + iFloor(size.x + 0.5f), pixels.lt.y + iFloor(size.y + 0.5f));
    return GEnv.UIRender->DrawModelPicture(model, pixels, window.Heading(), color);
}

void CUIItemIcon::DrawTexture()
{
    m_pictured = m_bTextureEnable && m_model && ItemPicture::Draw(*this, *m_model);
    if (!m_pictured)
        inherited::DrawTexture();
}
