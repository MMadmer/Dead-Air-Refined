// file:		UITextureMaster.h
// description:	holds info about shared textures. able to initialize external
//				through IUITextureControl interface
// created:		11.05.2005
// author:		Serge Vynnychenko
// mail:		narrator@gsc-game.kiev.ua
//
// copyright 2005 GSC Game World

#pragma once

class CUIXml;
class CUIStaticItem;
#include "xrCommon/xr_hash_map.h"
#include "xrUICore/ui_defs.h"

struct TEX_INFO
{
    shared_str file;
    Frect rect;
    pcstr get_file_name() const { return file.c_str(); }
    Frect get_rect() { return rect; }
};

struct sh_pair
{
    shared_str texture_name;
    shared_str shader_name;
    bool operator==(const sh_pair&) const = default;

    struct hash
    {
        size_t operator()(const sh_pair& pair) const noexcept
        {
            const size_t first = std::hash<shared_str>{}(pair.texture_name);
            return first ^ (std::hash<shared_str>{}(pair.shader_name) + 0x9e3779b97f4a7c15ull + (first << 6) + (first >> 2));
        }
    };
};

class CUITextureMaster
{
public:
    static void ParseShTexInfo(pcstr xml_file);
    static void ParseShTexInfo(pcstr path, pcstr xml_file);
    static void ParseShTexInfo(CUIXml& xml, bool override);
    static void ParseTextures(CUIXml& xml, class XmlNode* parent, const shared_str& file, bool override);
    static void FreeTexInfo();
    static void FreeCachedShaders();

    static bool InitTexture(
        const shared_str& texture_name, CUIStaticItem* tc, const shared_str& shader_name = "hud" DELIMITER "default");
    static bool InitTexture(
        const shared_str& texture_name, const shared_str& shader_name, ui_shader& out_shader, Frect& out_rect);
    static float GetTextureHeight(const shared_str& texture_name);
    static float GetTextureWidth(const shared_str& texture_name);
    static bool GetTextureHeight(const shared_str& texture_name, float& outValue);
    static bool GetTextureWidth(const shared_str& texture_name, float& outValue);
    static Frect GetTextureRect(const shared_str& texture_name);
    static pcstr GetTextureFileName(pcstr texture_name);
    static void GetTextureShader(const shared_str& texture_name, ui_shader& sh);
    static TEX_INFO FindItem(const shared_str& texture_name, pcstr default_texture = nullptr);
    static bool FindItem(const shared_str& texture_name, TEX_INFO& outValue);
    static bool FindItem(const shared_str& texture_name, pcstr default_texture, TEX_INFO& outValue);
    static bool ItemExist(const shared_str& texture_name);

protected:
    IC static bool IsSh(const shared_str& texture_name);

    static xr_flat_hash_map<shared_str, TEX_INFO> m_textures;
    static xr_flat_hash_map<sh_pair, ui_shader, sh_pair::hash> m_shaders;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};
