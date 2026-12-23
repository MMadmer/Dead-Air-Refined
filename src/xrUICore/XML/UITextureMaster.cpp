// file:		UITextureMaster.h
// description:	holds info about shared textures. able to initialize external controls
//				through IUITextureControl interface
// created:		11.05.2005
// author:		Serge Vynnychenko
// mail:		narrator@gsc-game.kiev.ua
//
// copyright 2005 GSC Game World

#include "pch.hpp"
#include "UITextureMaster.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "Static/UIStaticItem.h"
#include "uiabstract.h"
#include "xrUIXmlParser.h"
#include "Include/xrRender/UIShader.h"
#include "xrCore/Threading/Lock.hpp"
#include "xrCore/Threading/ScopeLock.hpp"
#include <iostream>

xr_flat_hash_map<shared_str, TEX_INFO> CUITextureMaster::m_textures;
xr_flat_hash_map<sh_pair, ui_shader, sh_pair::hash> CUITextureMaster::m_shaders;

void CUITextureMaster::FreeTexInfo()
{
    m_textures.clear();
    FreeCachedShaders();
}

void CUITextureMaster::FreeCachedShaders() { m_shaders.clear(); }
void CUITextureMaster::ParseShTexInfo(pcstr path, pcstr xml_file)
{
    CUIXml xml;
    xml.Load(CONFIG_PATH, path, xml_file);

    ParseShTexInfo(xml, true);
}

void CUITextureMaster::ParseShTexInfo(pcstr xml_file)
{
    CUIXml xml;
    if (!xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, xml_file, false))
        return;
    ParseTextures(xml, xml.GetRoot(), xml.Read("file_name", 0, ""), true);
}

void CUITextureMaster::ParseShTexInfo(CUIXml& xml, bool override)
{
    const XML_NODE root = xml.GetLocalRoot() ? xml.GetLocalRoot() : xml.GetRoot();
    for (XML_NODE file = root ? root->FirstChild("file") : nullptr; file; file = file->NextSibling("file"))
        ParseTextures(xml, file, xml.ReadAttrib(file, "name", ""), override);
}

void CUITextureMaster::ParseTextures(CUIXml& xml, XML_NODE parent, const shared_str& file, bool override)
{
    for (XML_NODE node = parent ? parent->FirstChild("texture") : nullptr; node; node = node->NextSibling("texture"))
    {
        TEX_INFO info;
        info.file = file;
        info.rect.x1 = xml.ReadAttribFlt(node, "x");
        info.rect.x2 = xml.ReadAttribFlt(node, "width") + info.rect.x1;
        info.rect.y1 = xml.ReadAttribFlt(node, "y");
        info.rect.y2 = xml.ReadAttribFlt(node, "height") + info.rect.y1;

        const shared_str id = xml.ReadAttrib(node, "id", "");
        if (override)
            m_textures.insert_or_assign(id, info);
        else
            m_textures.try_emplace(id, info);
    }
}

bool CUITextureMaster::IsSh(const shared_str& texture_name)
{
    return strchr(texture_name.c_str(), _DELIMITER) == nullptr;
}

bool CUITextureMaster::InitTexture(
    const shared_str& texture_name, const shared_str& shader_name, ui_shader& out_shader, Frect& out_rect)
{
    const auto it = m_textures.find(texture_name);
    if (it != m_textures.end())
    {
        sh_pair p = {it->second.file, shader_name};
        const auto [shader, added] = m_shaders.try_emplace(p);
        if (added)
            shader->second->create(shader_name.c_str(), it->second.file.c_str());

        out_shader = shader->second;
        out_rect = (*it).second.rect;
        return true;
    }

    out_shader->create(shader_name.c_str(), texture_name.c_str());
    return false;
}

bool CUITextureMaster::InitTexture(const shared_str& texture_name, CUIStaticItem* tc, const shared_str& shader_name)
{
    const auto it = m_textures.find(texture_name);
    if (it != m_textures.end())
    {
        sh_pair p = {it->second.file, shader_name};
        const auto [shader, added] = m_shaders.try_emplace(p);
        if (added)
            shader->second->create(shader_name.c_str(), it->second.file.c_str());

        tc->SetShader(shader->second);
        tc->SetTextureRect((*it).second.rect);
        tc->SetSize(Fvector2().set(it->second.rect.width(), it->second.rect.height()));
        return true;
    }

    tc->CreateShader(texture_name.c_str(), shader_name.c_str());
    return false;
}

Frect CUITextureMaster::GetTextureRect(const shared_str& texture_name)
{
    TEX_INFO info = FindItem(texture_name);
    return info.rect;
}

pcstr CUITextureMaster::GetTextureFileName(pcstr texture_name)
{
    TEX_INFO info = FindItem(texture_name);
    return info.file.c_str();
}

float CUITextureMaster::GetTextureHeight(const shared_str& texture_name)
{
    TEX_INFO info = FindItem(texture_name);
    return info.rect.height();
}

float CUITextureMaster::GetTextureWidth(const shared_str& texture_name)
{
    TEX_INFO info = FindItem(texture_name);
    return info.rect.width();
}

bool CUITextureMaster::GetTextureHeight(const shared_str& texture_name, float& outValue)
{
    TEX_INFO info;
    if (FindItem(texture_name, info))
    {
        outValue = info.rect.height();
        return true;
    }
    return false;
}

bool CUITextureMaster::GetTextureWidth(const shared_str& texture_name, float& outValue)
{
    TEX_INFO info;
    if (FindItem(texture_name, info))
    {
        outValue = info.rect.width();
        return true;
    }
    return false;

}

TEX_INFO CUITextureMaster::FindItem(const shared_str& texture_name, pcstr default_texture /*= nullptr*/)
{
    TEX_INFO info;

    VERIFY4(FindItem(texture_name, default_texture, info),
        "Can't find texture", texture_name.c_str(), default_texture);

    return info;
}

bool CUITextureMaster::FindItem(const shared_str& texture_name, TEX_INFO& outValue)
{
    return FindItem(texture_name, nullptr, outValue);
}

bool CUITextureMaster::FindItem(const shared_str& texture_name, pcstr default_texture, TEX_INFO& outValue)
{
    auto it = m_textures.find(texture_name);

    if (it != m_textures.end())
    {
        outValue = it->second;
        return true;
    }

    it = m_textures.find(default_texture);
    if (it != m_textures.end())
    {
        outValue = it->second;
        return true;
    }

    return false;
}

bool CUITextureMaster::ItemExist(const shared_str& texture_name)
{
    const auto it = m_textures.find(texture_name);
    return it != m_textures.end();
}

void CUITextureMaster::GetTextureShader(const shared_str& texture_name, ui_shader& sh)
{
    const auto it = m_textures.find(texture_name);
    R_ASSERT3(it != m_textures.end(), "can't find texture", texture_name.c_str());

    sh->create("hud\\default", it->second.file.c_str());
}
