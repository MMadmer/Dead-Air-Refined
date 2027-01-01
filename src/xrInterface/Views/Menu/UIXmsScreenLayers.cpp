// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Menu/UIXmsScreenLayers.h"
#include "xrInterface/Views/Services/CommunityHtmlCanvas.h"

#include "xrEngine/da_media.h"
#include "xrLocalization/Languages.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrCore/DiskFiles.h"
#include "xrCore/Tuning.h"
#include "xrUICore/ui_defs.h"

namespace
{
u32 s_serial = 0;

// configs\engine\screen_layers.ltx
struct ScreenLayers
{
    shared_str picture;

    void Read(const Tuning::Section& in) { in(picture, "picture"); }
};
const Tuning::Table<ScreenLayers> g_screen_layers{"engine_screen_layers"};

bool read_text(const xr_string& path, xr_string& out) { return ReadDiskFile(path.c_str(), out) == DiskRead::Done; }
} // namespace

CUIXmsScreenLayers::CUIXmsScreenLayers() : CUIWindow("CUIXmsScreenLayers")
{
    SetWndRect(Frect().set(0.f, 0.f, UI_BASE_WIDTH, UI_BASE_HEIGHT));
}

CUIXmsScreenLayers::~CUIXmsScreenLayers() { Clear(); }

void CUIXmsScreenLayers::Clear()
{
    DetachAll();
    for (const xr_string& id : m_pictures)
        da_media_forget(id.c_str());
    m_pictures.clear();
    m_heard.clear();
    m_module = nullptr;
    m_screen = nullptr;
}

void CUIXmsScreenLayers::Build(const XMS::Module& module, const XMS::ScreenDecl& screen, bool video_sound)
{
    Clear();
    m_module = &module;
    m_screen = &screen;
    m_video_sound = video_sound;
    m_width = Device.dwWidth;
    m_height = Device.dwHeight;
    if (screen.game_frame)
        AddGameFrame(screen.game_frame_blur);
    for (const XMS::ScreenLayer& layer : screen.layers)
        AddLayer(module, layer, video_sound);
}

void CUIXmsScreenLayers::FollowDisplay()
{
    if (m_screen && (m_width != Device.dwWidth || m_height != Device.dwHeight))
        Build(*m_module, *m_screen, m_video_sound);
}

bool CUIXmsScreenLayers::Silent(const CUIWindow* window) const
{
    return m_screen && window->GetParent() == this && std::find(m_heard.begin(), m_heard.end(), window) == m_heard.end();
}

// The frame the menu took as it opened (CMainMenu::Activate). It covers whatever is under it, so its colour is free to
// tell da_game_frame.ps how strongly to blur.
void CUIXmsScreenLayers::AddGameFrame(float blur)
{
    auto* st = xr_new<CUIStatic>("xms game frame");
    st->SetAutoDelete(true);
    st->SetStretchTexture(true);
    st->InitTextureEx("$user$game_frame", "da_game_frame");
    st->SetWndRect(Frect().set(0.f, 0.f, UI_BASE_WIDTH, UI_BASE_HEIGHT));
    const u32 strength = u32(iFloor(blur * 255.f + 0.5f));
    st->SetTextureColor(color_argb(255, strength, strength, strength));
    AttachChild(st);
}

void CUIXmsScreenLayers::AddLayer(const XMS::Module& module, const XMS::ScreenLayer& layer, bool video_sound)
{
    using Layer = XMS::ScreenLayer;
    if (layer.kind == Layer::Empty)
        return;

    Frect place;
    place.set(layer.x * 0.01f * UI_BASE_WIDTH, layer.y * 0.01f * UI_BASE_HEIGHT, (layer.x + layer.w) * 0.01f * UI_BASE_WIDTH,
        (layer.y + layer.h) * 0.01f * UI_BASE_HEIGHT);

    auto* st = xr_new<CUIStatic>("xms screen layer");
    st->SetAutoDelete(true);
    st->SetStretchTexture(true);

    switch (layer.kind)
    {
    case Layer::Texture:
    {
        st->InitTextureEx(layer.name.c_str(), "hud" DELIMITER "default");
        u32 w = 0, h = 0;
        if (layer.fit != Layer::Stretch && da_media_size(layer.name.c_str(), w, h) && w && h)
        {
            const float box_w = place.width() / UI_BASE_WIDTH * float(Device.dwWidth);
            const float box_h = place.height() / UI_BASE_HEIGHT * float(Device.dwHeight);
            if (layer.fit == Layer::Cover)
            {
                const float k = std::max(box_w / float(w), box_h / float(h));
                const float shown_w = box_w / k, shown_h = box_h / k;
                st->SetTextureRect(Frect().set((float(w) - shown_w) * 0.5f, (float(h) - shown_h) * 0.5f, (float(w) + shown_w) * 0.5f,
                    (float(h) + shown_h) * 0.5f));
            }
            else
            {
                const float k = std::min(box_w / float(w), box_h / float(h));
                const float inset_x = (box_w - float(w) * k) * 0.5f / float(Device.dwWidth) * UI_BASE_WIDTH;
                const float inset_y = (box_h - float(h) * k) * 0.5f / float(Device.dwHeight) * UI_BASE_HEIGHT;
                place.set(place.lt.x + inset_x, place.lt.y + inset_y, place.rb.x - inset_x, place.rb.y - inset_y);
                st->SetTextureRect(Frect().set(0.f, 0.f, float(w), float(h)));
            }
        }
        if (video_sound && layer.sound)
            m_heard.push_back(st);
        break;
    }
    case Layer::Shader:
        st->InitTextureEx(layer.base.empty() ? g_screen_layers->picture.c_str() : layer.base.c_str(), layer.name.c_str());
        break;
    case Layer::Page:
        if (!AddPage(module, layer, st, place))
        {
            xr_delete(st);
            return;
        }
        break;
    default: break;
    }

    st->SetWndRect(place);
    st->SetTextureColor(color_argb(iFloor(layer.opacity * 255.f + 0.5f), 255, 255, 255));
    AttachChild(st);
}

bool CUIXmsScreenLayers::AddPage(const XMS::Module& module, const XMS::ScreenLayer& layer, CUIStatic* st, const Frect& place)
{
    const u32 w = u32(iCeil(place.width() / UI_BASE_WIDTH * float(Device.dwWidth)));
    const u32 h = u32(iCeil(place.height() / UI_BASE_HEIGHT * float(Device.dwHeight)));
    if (!w || !h)
        return false;

    // A page of the player's language first, night.eng.html next to night.html, then of those that stand in for it; the page
    // without a language is in that of the game itself.
    const xr_string whole = module.root + layer.file;
    const size_t dot = whole.rfind('.');
    xr_string text;
    bool found = false;
    for (const xr_string& language : Localization::order())
    {
        found = read_text(whole.substr(0, dot) + "." + language + whole.substr(dot), text);
        if (found || language == Localization::native())
            break;
    }
    if (!found && !read_text(whole, text))
    {
        Msg("! [screens] %s: the page cannot be read", whole.c_str());
        return false;
    }

    CommunityHtmlCanvas canvas;
    if (!canvas.Valid())
        return false;
    // a CSS pixel is a pixel of a 1080-line screen, as on the menu's community panel
    const float scale = float(Device.dwHeight) / 1080.f;
    const float css_w = float(w) / scale, css_h = float(h) / scale;
    canvas.SetViewport(css_w, css_h, scale);
    canvas.SetLocalFolder(whole.substr(0, whole.rfind('\\') + 1).c_str());
    const litehtml::document::ptr doc = litehtml::document::createFromString(litehtml::estring(text.c_str()), &canvas);
    if (!doc)
    {
        Msg("! [screens] %s: the page does not parse", whole.c_str());
        return false;
    }
    doc->render(css_w);

    xr_vector<u8> rgba;
    if (!canvas.Rasterize(doc, litehtml::position(0.f, 0.f, css_w, css_h), w, h, rgba))
        return false;

    string64 id;
    xr_sprintf(id, "xms_screen_%u_%ux%u", ++s_serial, w, h);
    da_media_publish(id, w, h, rgba.data());
    m_pictures.emplace_back(id);
    st->CreateShader((xr_string(DA_MEDIA_PICTURE) + id).c_str(), "hud" DELIMITER "default");
    return true;
}
