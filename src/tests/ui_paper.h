// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The interface without a device: a renderer that keeps what it is given, and the files fonts are made of.
#pragma once

#include "xrEngine/stdafx.h"
#include "xrEngine/Render.h"
#include "Include/xrAPI/xrAPI.h"
#include "Include/xrRender/RenderFactory.h"
#include "Include/xrRender/UIRender.h"
#include "Include/xrRender/UIShader.h"
#include "xrEngine/Text/FontFaces.h"

#include "check.h"

#include <filesystem>
#include <fstream>

namespace tests
{
class PaperShader final : public IUIShader
{
    bool m_made{};

public:
    inline static bool bare{}; // the shaders sample no texture

    void Copy(IUIShader& other) override { m_made = other.inited(); }
    void create(pcstr, pcstr) override { m_made = true; }
    bool inited() override { return m_made; }
    void destroy() override { m_made = false; }
    bool operator==(const IUIShader& other) const override { return this == &other; }
    bool GetBaseTextureResolution(Fvector2& size) override
    {
        size = bare ? Fvector2{} : Fvector2{1024.f, 1024.f};
        return m_made && !bare;
    }
    xrImTextureData GetImGuiTextureId() override { return {}; }
};

#define NOTHING_OF(Class) \
    I##Class* Create##Class() override { return nullptr; } \
    void Destroy##Class(I##Class*) override {}

class PaperFactory final : public IRenderFactory
{
public:
    IUIShader* CreateUIShader() override { return xr_new<PaperShader>(); }
    void DestroyUIShader(IUIShader* shader) override { xr_delete(shader); }
    NOTHING_OF(UISequenceVideoItem)
    NOTHING_OF(StatGraphRender)
    NOTHING_OF(WallMarkArray)
    NOTHING_OF(EnvironmentRender)
    NOTHING_OF(LensFlareRender)
    NOTHING_OF(ImGuiRender)
    NOTHING_OF(ThunderboltRender)
    NOTHING_OF(FlareRender)
};
#undef NOTHING_OF

// The renderer of the interface for as long as it stands.
class Paper final : public IUIRender
{
    PaperFactory m_factory;
    IUIRender* m_render_before = GEnv.UIRender;
    IRenderFactory* m_factory_before = GEnv.RenderFactory;

public:
    xr_vector<xr_vector<Irect>> pages; // what is written on each
    u32 pages_at_most{64};
    bool neat{true}; // nothing was written past a page or over what the page held
    xr_vector<UIVertex> corners;

    Paper()
    {
        GEnv.UIRender = this;
        GEnv.RenderFactory = &m_factory;
    }
    ~Paper()
    {
        GEnv.UIRender = m_render_before;
        GEnv.RenderFactory = m_factory_before;
    }

    bool MakePages(pcstr, u32, u32 count) override
    {
        if (count > pages_at_most)
            return false;
        pages.resize(std::max(pages.size(), size_t(count)));
        return true;
    }
    void UpdatePage(pcstr, u32 page, const Irect& rect, std::span<const u32> texels) override
    {
        if (page >= pages.size())
        {
            neat = false;
            return;
        }
        xr_vector<Irect>& written = pages[page];
        if (!rect.lt.x && !rect.lt.y)
            written.clear(); // the page is filled anew
        neat &= rect.lt.x >= 0 && rect.lt.y >= 0 && rect.rb.x <= int(FontFaces::PageSide) && rect.rb.y <= int(FontFaces::PageSide);
        neat &= texels.size() == size_t(rect.rb.x - rect.lt.x) * size_t(rect.rb.y - rect.lt.y);
        for (const Irect& other : written)
            neat &= rect.lt.x >= other.rb.x || other.lt.x >= rect.rb.x || rect.lt.y >= other.rb.y || other.lt.y >= rect.rb.y;
        written.push_back(rect);
    }

    void DrawQuads(IUIShader&, std::span<const UIVertex> quads, ePointType) override
    {
        corners.insert(corners.end(), quads.begin(), quads.end());
    }
    void DrawLines(IUIShader&, std::span<const UIVertex>, ePointType) override {}
    void DrawShapes(IUIShader&, std::span<const UIShapeQuad>) override {}
    void CreateUIGeom() override {}
    void DestroyUIGeom() override {}
    void SetScissor(const Irect*) override {}
    void SetWorld(const Fmatrix&) override {}
    pcstr UpdateShaderName(pcstr, pcstr shader) override { return shader; }
};

// Writes gamedata\<folder><name> of this run.
inline void lay_game_file(pcstr folder, const std::string& name, std::string_view bytes)
{
    start_file_system();
    string_path path;
    FS.update_path(path, "$game_data$", folder);
    std::filesystem::create_directories(on_disk(path));
    std::ofstream(on_disk(path + name), std::ios::binary).write(bytes.data(), std::streamsize(bytes.size()));
    FS.rescan_path(path, true);
}

// Configs of a test's own, for as long as it stands; other tests find none.
class Configs
{
    static constexpr pcstr nowhere = "no_configs_for_a_test";
    FS_Path* m_path;
    std::string m_before;

public:
    Configs()
    {
        start_file_system();
        if (!FS.path_exist("$game_config$"))
            FS.append_path("$game_config$", nowhere, nullptr, false);
        m_path = FS.get_path("$game_config$");
        m_before = m_path->m_Root;
        m_path->_set_root((scratch_folder() + "\\interface_configs").c_str());
    }
    ~Configs() { m_path->_set_root(m_before.c_str()); }

    void Lay(pcstr folder, const std::string& name, std::string_view text) const
    {
        string_path path;
        FS.update_path(path, "$game_config$", folder);
        std::filesystem::create_directories(on_disk(path));
        std::ofstream(on_disk(path + name), std::ios::binary).write(text.data(), std::streamsize(text.size()));
        FS.rescan_path(path, true);
    }
};
} // namespace tests
