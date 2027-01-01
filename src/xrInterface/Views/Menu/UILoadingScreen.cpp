////////////////////////////////////////////////////////////////////////////
//  Created     : 19.06.2018
//  Authors     : Xottab_DUTY (OpenXRay project)
//                FozeSt
//                Unfainthful
//
//  Copyright (C) GSC Game World - 2018
////////////////////////////////////////////////////////////////////////////

#include "pch.hpp"
#include "xrInterface/Views/Menu/UILoadingScreen.h"

#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrCore/Tuning.h"
#include "xrEngine/da_media.h"
#include "xrEngine/da_loading_presenter.h"
#include "xrEngine/GameFont.h"
#include "xrEngine/Load/LoadingBar.h"
#include "xrInterface/Views/Menu/UIXmsScreenLayers.h"
#include "xrInterface/Model/xms_screens.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Static/UIStaticItem.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
// configs\engine\loading_screen.ltx
struct LoadingPicture
{
    float level_size;
    shared_str level_font;
    int letters_margin, letters_under;

    void Read(const Tuning::Section& in)
    {
        in(level_size, "level_size");
        in(level_font, "level_font");
        in(letters_margin, "letters_margin", 0);
        in(letters_under, "letters_under", 0);
    }
};
const Tuning::Table<LoadingPicture> g_loading_picture{"engine_loading_picture"};
} // namespace

UILoadingScreen::UILoadingScreen()
    : CUIWindow("UILoadingScreen"),
      loadingProgress(nullptr), loadingProgressPercent(nullptr),
      loadingLogo(nullptr),     loadingStage(nullptr),
      loadingHeader(nullptr),   loadingTipNumber(nullptr), loadingTip(nullptr)
{
    alwaysShowStage = false;
    UILoadingScreen::Initialize();
}

UILoadingScreen::~UILoadingScreen() = default;

void UILoadingScreen::Initialize()
{
    m_screen = xr_new<CUIXmsScreenLayers>();
    m_screen->SetAutoDelete(true);
    AttachChild(m_screen);

    // A mod's layout that cannot be read takes only what it draws: the game starts without it.
    if (CUIXml uiXml; uiXml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_mm_loading_screen.xml", false))
        InitLayout(uiXml);
    else
        Msg("! ui_mm_loading_screen.xml cannot be read: the loading screen has no layout");

    // The game's start screen: a layout of its own over the rest, hidden but while the game starts
    CUIXml startXml;
    if (startXml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_mm_start_screen.xml", false) && startXml.NavigateToNode("background"))
    {
        m_start = xr_new<CUIWindow>("UIStartScreen");
        m_start->SetAutoDelete(true);
        AttachChild(m_start);
        CUIXmlInit::InitWindow(startXml, "background", 0, m_start);
        m_start->Show(false);
    }
}

void UILoadingScreen::InitLayout(CUIXml& uiXml)
{
    pcstr xmlNode = "background";

    string64 temp;
    strconcat(temp, "background_", StringTable().GetCurrentLanguage().c_str());
    if (uiXml.NavigateToNode(temp))
        xmlNode = temp;

    const auto init_background = [&] {
        const size_t before = GetChildWndList().size();
        CUIXmlInit::InitWindow(uiXml, xmlNode, 0, this);
        m_stock_background.assign(std::next(GetChildWndList().begin(), before), GetChildWndList().end());
    };

    // The bar is the screen's one progress, its place, size and form the layout's (a shader of its own over the
    // whole bar with <progress whole="1">).
    if (uiXml.ReadAttribInt("loading_progress", 0, "under_background", 1))
    {
        loadingProgress = UIHelper::CreateProgressBar(uiXml, "loading_progress", this, false);
        init_background();
    }
    else
    {
        init_background();
        loadingProgress = UIHelper::CreateProgressBar(uiXml, "loading_progress", this, false);
    }

    alwaysShowStage = uiXml.ReadAttribInt("loading_stage", 0, "always_show");

    xmlNode = "loading_logo";
    strconcat(temp, "loading_logo_", StringTable().GetCurrentLanguage().c_str());
    if (uiXml.NavigateToNode(temp))
        xmlNode = temp;

    loadingLogo = UIHelper::CreateStatic(uiXml, xmlNode, this, false);

    loadingProgressPercent = UIHelper::CreateStatic(uiXml, "loading_progress_percent", this, false);
    loadingStage = UIHelper::CreateStatic(uiXml, "loading_stage", this, false);
    loadingHeader = UIHelper::CreateStatic(uiXml, "loading_header", this, false);
    loadingTipNumber = UIHelper::CreateStatic(uiXml, "loading_tip_number", this, false);
    loadingTip = UIHelper::CreateStatic(uiXml, "loading_tip", this, false);

    loadingLevel = UIHelper::CreateStatic(uiXml, "loading_level", this, false);
    if (loadingLevel)
    {
        m_level_face = uiXml.ReadAttrib("loading_level:text", 0, "face", "");
        m_level_size = uiXml.ReadAttribFlt("loading_level:text", 0, "size", g_loading_picture->level_size);
        m_level_shader = uiXml.ReadAttrib("loading_level:text", 0, "shader", "");
    }
}

void UILoadingScreen::Update(const int stagesCompleted, const int stagesTotal)
{
    ScopeLock scope(&loadingLock);

    g_da_ui_shader.progress = stagesTotal > 0 ? std::clamp(float(stagesCompleted) / float(stagesTotal), 0.f, 1.f) : 0.f;
    da_loading_presenter_progress(g_da_ui_shader.progress);
    CUIWindow::Update();
}

void UILoadingScreen::Draw()
{
    ScopeLock scope(&loadingLock);

    // The loading moves in steps; what shows it eases after them in every frame drawn, between the steps too.
    const u32 now = da_media_time();
    const float dt = std::min(float(now - m_eased_at) * 0.001f, g_loading_bar->step);
    m_eased_at = now;
    float& eased = g_da_ui_shader.progress_eased;
    eased += (g_da_ui_shader.progress - eased) * (1.f - std::exp(-dt * g_loading_bar->ease));
    if (loadingProgress)
        loadingProgress->ForceSetProgressPos(eased * loadingProgress->GetRange_max());
    if (loadingProgressPercent)
    {
        string16 buf;
        xr_sprintf(buf, "%.0f%%", eased * 100.f);
        loadingProgressPercent->SetText(buf);
    }

    CUIWindow::Draw();
}

void UILoadingScreen::SetLevelLogo(const char* name)
{
    ScopeLock scope(&loadingLock);

    if (loadingLogo)
        loadingLogo->InitTexture(name);
    m_dirty = true;
}

void UILoadingScreen::SetLevelName(const char* name)
{
    m_level = name ? name : "";
    if (m_screen_waits && IsShown() && !m_level.empty())
        ChooseScreen();
    ShowLevelName();
}

void UILoadingScreen::ShowLevelName()
{
    if (!loadingLevel)
        return;
    ScopeLock scope(&loadingLock);

    shared_str name;
    if (m_level.empty() || !StringTable().translate(m_level.c_str(), name))
        name = "";
    if (m_level_face.size())
    {
        // made anew: the language and the size of the screen may have changed since
        m_level_font = std::make_unique<CGameFont>(g_loading_picture->level_font.c_str());
        m_level_font->SetInterval(1.f, 1.f);
        const float size = m_level_size * float(Device.dwHeight) / UI_BASE_HEIGHT;
        const float room = loadingLevel->GetWidth() * float(Device.dwWidth) / UI_BASE_WIDTH;
        m_level_font->UseFace(m_level_face.c_str(), size);
        if (const float width = m_level_font->SizeOf_(name.c_str()); width > room)
            m_level_font->UseFace(m_level_face.c_str(), size * room / width);
        loadingLevel->SetFont(m_level_font.get());
    }
    loadingLevel->SetText(name.c_str());
    m_dirty = true;
}

void UILoadingScreen::SetMainMenuLoading(const char* name)
{
    ScopeLock scope(&loadingLock);
    m_main_menu = true;
    m_level = name ? name : "";
}

// Which screen and music this loading gets. A screen limited to levels or game modes needs them known, and they are
// not at the first frame of a new game or a save: nothing is shown until then rather than a picture that changes.
void UILoadingScreen::ChooseScreen()
{
    ScopeLock scope(&loadingLock);

    m_screen_waits = m_level.empty() && XmsScreens::WaitsForLevel();
    XmsScreens::Choice choice;
    if (!m_screen_waits)
        choice = XmsScreens::Choose(XMS::ScreenLoading, m_level.c_str(), m_starting && m_start);

    const bool own = choice.module && choice.screen;
    // the game starting: its start screen, where no module's screen is made for this very level
    const bool start = !own && !m_screen_waits && m_starting && m_start;
    if (!m_screen_waits)
        Msg("* [screens] loading: %s.%s, level [%s]", own ? choice.module->id.c_str() : "game",
            own ? choice.screen->id.c_str() : start ? "start" : "own", m_level.c_str());
    if (own)
        m_screen->Build(*choice.module, *choice.screen, choice.video_sound);
    else
        m_screen->Clear();
    for (CUIWindow* w : m_stock_background)
        w->Show(!own && !start && !m_screen_waits);
    if (m_start)
        m_start->Show(start);
    if (loadingLogo)
        loadingLogo->Show(!start);

    // the start screen is the screen alone: no bar, per cent, stage or tip
    const u32 hide = own ? choice.screen->hide : start ? ~0u : 0;
    const auto keep = [&](CUIWindow* w, u32 what) {
        if (w)
            w->Show(!(hide & what));
    };
    keep(loadingProgress, XMS::ScreenHideBar);
    keep(loadingProgressPercent, XMS::ScreenHidePercent);
    keep(loadingStage, XMS::ScreenHideStage);
    keep(loadingLevel, XMS::ScreenHideStage);
    keep(loadingHeader, XMS::ScreenHideTip);
    keep(loadingTipNumber, XMS::ScreenHideTip);
    keep(loadingTip, XMS::ScreenHideTip);

    // with no music of its own the screen leaves the menu's playing
    if (choice.music.tracks.empty() && !choice.music_claimed)
        GEnv.Sound->keep_music(this);
    else
        GEnv.Sound->play_music(this, choice.music);

    m_published.clear();
    m_dirty = true;
}

void UILoadingScreen::SetStageTitle(const char* title)
{
    // Only if enabled by user or forced to be displayed by XML
    // And if exist at all
    if ((s_options.test(flStages) || alwaysShowStage) && loadingStage)
    {
        ScopeLock scope(&loadingLock);

        loadingStage->SetText(title);
        m_dirty = true;
    }
}

void UILoadingScreen::SetStageTip(const char* header, const char* tipNumber, const char* tip)
{
    ScopeLock scope(&loadingLock);

    if (loadingHeader)
        loadingHeader->SetText(header);
    if (loadingTipNumber)
        loadingTipNumber->SetText(tipNumber);
    if (loadingTip)
        loadingTip->SetText(tip);
    m_dirty = true;
}

void UILoadingScreen::Show(bool show)
{
    // A loading starts its bar and its shaders' clock from nothing.
    // a window starts out shown, so the first loading of a session is told by this and not by IsShown()
    if (show && !m_loading)
    {
        m_loading = true;
        // the game starts: the first loading of the run brings up the main menu's world
        m_starting = m_first && m_main_menu;
        m_first = false;
        g_da_ui_shader.opened = m_eased_at = da_media_time();
        g_da_ui_shader.progress = g_da_ui_shader.progress_eased = 0.f;
        da_loading_presenter_progress(0.f);
        m_published.clear();
        m_dirty = true;
        ChooseScreen();
        ShowLevelName();
    }
    CUIWindow::Show(show);
    if (!show)
    {
        m_loading = false;
        // the game's frames are the screen again
        da_loading_presenter_hide();
        xr_release(m_published);
        GEnv.Sound->stop_music(this);
        m_screen->Clear();
        m_level.clear();
        m_screen_waits = false;
        m_main_menu = m_starting = false;
        if (m_start)
            m_start->Show(false);
        if (loadingLogo)
            loadingLogo->GetStaticItem()->GetShader()->destroy();
        if (loadingStage)
            loadingStage->SetText(nullptr);
        SetStageTip(nullptr, nullptr, nullptr);
    }
}

bool UILoadingScreen::IsShown() const
{
    return CUIWindow::IsShown();
}

namespace
{
// One thing the loading screen draws, in its order: what the game draws into a picture, or what the presenter
// draws itself because it moves.
struct ScreenItem
{
    DaLoadingLayer::Kind kind{};
    bool text{}; // a static's text: a picture of its own, made again when the text changes
    std::function<void()> draw;
    Frect window{}; // UI units
    CUIStatic* st{};
    CUIProgressBar* bar{};
    xr_string signature;
    shared_str text_shader; // draws the text's picture
    bool silent{};
};

Irect to_screen(const Frect& r)
{
    Fvector2 lt, rb;
    UI().ClientToScreenScaled(lt, r.lt.x, r.lt.y);
    UI().ClientToScreenScaled(rb, r.rb.x, r.rb.y);
    Irect out;
    out.set(iFloor(lt.x), iFloor(lt.y), iCeil(rb.x), iCeil(rb.y));
    return out;
}

xr_string describe(const Frect& r, u32 color, pcstr what)
{
    string512 buf;
    xr_sprintf(buf, "%s %.2f %.2f %.2f %.2f %08x;", what, r.lt.x, r.lt.y, r.rb.x, r.rb.y, color);
    return buf;
}

// A static's texture that moves - a video, a GIF, a Theora video - or one drawn by a shader of a mod's.
DaLoadingLayer::Kind texture_kind(CUIStatic* st)
{
    const CUIStaticItem* item = st->GetStaticItem();
    if (!item->TextureName().size())
        return DaLoadingLayer::Kind::Picture;
    const pcstr shader = item->ShaderName().c_str();
    if (shader && xr_strcmp(shader, "hud" DELIMITER "default") && xr_strcmp(shader, "hud" DELIMITER "movie"))
        return DaLoadingLayer::Kind::Shader;
    string_path fn;
    switch (da_media_resolve(item->TextureName().c_str(), fn))
    {
    case DaMediaKind::Gif:
    case DaMediaKind::Video:
    case DaMediaKind::Theora: return DaLoadingLayer::Kind::Media;
    default: return DaLoadingLayer::Kind::Picture;
    }
}

struct ScreenParts
{
    CUIStatic* percent{};
    CUIStatic* level{};
    shared_str level_shader;
    const CUIXmsScreenLayers* layers{};
};

void collect(CUIWindow* parent, const ScreenParts& parts, xr_vector<ScreenItem>& items)
{
    for (CUIWindow* w : parent->GetChildWndList())
    {
        if (!w->IsShown() || w->GetCustomDraw())
            continue;
        Frect r;
        w->GetAbsoluteRect(r);

        // A bar draws its track and its fill and nothing of its children (CUIProgressBar::Draw).
        if (auto* bar = smart_cast<CUIProgressBar*>(w))
        {
            items.push_back({ DaLoadingLayer::Kind::Picture, false,
                [bar] {
                    if (!bar->IsShownBackground())
                        return;
                    Frect b;
                    bar->GetAbsoluteRect(b);
                    UI().PushScissor(b);
                    bar->m_UIBackgroundItem.Draw();
                    UI().PopScissor();
                },
                r, nullptr, bar, describe(r, bar->m_UIBackgroundItem.GetTextureColor(), "track") });
            Frect fill;
            bar->m_UIProgressItem.GetAbsoluteRect(fill);
            // a whole fill shows the progress by its own shader: drawn as a static is
            if (bar->IsFillWhole())
            {
                CUIStatic* st = &bar->m_UIProgressItem;
                items.push_back({ texture_kind(st), false,
                    [bar] {
                        Frect b;
                        bar->GetAbsoluteRect(b);
                        UI().PushScissor(b);
                        bar->m_UIProgressItem.Draw();
                        UI().PopScissor();
                    },
                    fill, st, nullptr, describe(fill, st->GetTextureColor(), st->GetStaticItem()->TextureName().c_str()) });
                continue;
            }
            items.push_back({ DaLoadingLayer::Kind::Fill, false,
                [bar] {
                    // the whole fill, untinted: the presenter cuts and tints it by the progress
                    const u32 color = bar->m_UIProgressItem.GetTextureColor();
                    Fcolor a, b, c;
                    bool middle;
                    if (bar->GetFillTint(a, b, c, middle))
                        bar->m_UIProgressItem.SetTextureColor(0xFFFFFFFF);
                    bar->m_UIProgressItem.Draw();
                    bar->m_UIProgressItem.SetTextureColor(color);
                },
                fill, nullptr, bar, describe(fill, 0, "fill") });
            continue;
        }

        if (auto* st = smart_cast<CUIStatic*>(w))
        {
            items.push_back({ texture_kind(st), false, [st] { st->DrawTexture(); }, r, st, nullptr,
                describe(r, st->GetTextureColor(), st->GetStaticItem()->TextureName().c_str()) });
            items.back().silent = parts.layers->Silent(st);
            collect(st, parts, items);
            items.push_back({ st == parts.percent ? DaLoadingLayer::Kind::Percent : DaLoadingLayer::Kind::Picture, true,
                [st] {
                    st->DrawText();
                    UI().RenderFont();
                },
                r, st, nullptr, describe(r, st->GetTextColor(), st->GetText() ? st->GetText() : "") });
            if (st == parts.level && parts.level_shader.size())
            {
                items.back().kind = DaLoadingLayer::Kind::Shader;
                items.back().text_shader = parts.level_shader;
            }
            continue;
        }

        if (w->GetShapeSkin())
            items.push_back({ DaLoadingLayer::Kind::Picture, false, [w] { w->DrawShapeSkinAlone(); }, r, nullptr, nullptr,
                describe(r, 0, "skin") });
        collect(w, parts, items);
    }
}

DaPicture rasterize(const Irect& rect, const std::function<void()>& draw)
{
    auto pixels = std::make_shared<xr_vector<u32>>();
    if (!GEnv.Render->RenderUIPicture(rect, draw, *pixels))
        return {};
    return pixels;
}

// A text's picture is kept, so it is made of all its letters: those that were not drawn yet are, and it is made again.
DaPicture rasterize_text(const Irect& rect, const std::function<void()>& draw, CUIStatic* st)
{
    DaPicture pixels = rasterize(rect, draw);
    return st->GetFont() && st->GetFont()->FinishLetters() ? rasterize(rect, draw) : pixels;
}

Irect clamp_to_screen(Irect r)
{
    r.set(std::max(r.lt.x, 0), std::max(r.lt.y, 0), std::min(r.rb.x, int(Device.dwWidth)), std::min(r.rb.y, int(Device.dwHeight)));
    return r;
}

bool still(const ScreenItem& item) { return item.kind == DaLoadingLayer::Kind::Picture && !item.text; }
} // namespace

// The screen's layers for the loading screen's own presenter: a run of what does not move drawn by the game into
// one picture, a text into a picture of its own (it changes), what moves handed over as it is. A layer keeps its
// place, and its picture while its description stays the same.
bool UILoadingScreen::Publish()
{
    ScopeLock scope(&loadingLock);
    m_dirty = false;

    xr_vector<ScreenItem> items;
    if (GetShapeSkin())
    {
        Frect r;
        GetAbsoluteRect(r);
        items.push_back({ DaLoadingLayer::Kind::Picture, false, [this] { DrawShapeSkinAlone(); }, r, nullptr, nullptr,
            describe(r, 0, "skin") });
    }
    collect(this, { loadingProgressPercent, loadingLevel, m_level_shader, m_screen }, items);

    // the layers: items [first, last), a run of still pictures one, anything else one of its own
    xr_vector<std::pair<size_t, size_t>> runs;
    for (size_t i = 0; i < items.size(); ++i)
    {
        if (still(items[i]) && !runs.empty() && runs.back().second == i && still(items[runs.back().first]))
            runs.back().second = i + 1;
        else
            runs.emplace_back(i, i + 1);
    }
    if (m_published.size() != runs.size())
        m_published.assign(runs.size(), {});

    DaLoadingScene scene;
    scene.reserve(runs.size());
    for (size_t l = 0; l < runs.size(); ++l)
    {
        const auto [first, last] = runs[l];
        const ScreenItem& head = items[first];
        DaLoadingLayer layer;
        layer.kind = head.kind;
        layer.id = u32(l);

        xr_string signature;
        Frect window = head.window;
        for (size_t i = first; i < last; ++i)
        {
            signature += items[i].signature;
            const Frect& w = items[i].window;
            window.set(std::min(window.lt.x, w.lt.x), std::min(window.lt.y, w.lt.y), std::max(window.rb.x, w.rb.x),
                std::max(window.rb.y, w.rb.y));
        }
        Irect rect = to_screen(window);
        // a text may reach past its window: a margin round it, a few lines below
        if (head.text)
        {
            const int margin = g_loading_picture->letters_margin;
            rect.set(rect.lt.x - margin, rect.lt.y - margin, rect.rb.x + margin,
                rect.rb.y + std::max(g_loading_picture->letters_under, rect.height()));
        }
        rect = clamp_to_screen(rect);
        layer.rect = rect;

        Published& was = m_published[l];
        const bool same = was.signature == signature && (was.pixels || was.percents);
        if (!same)
        {
            was.signature = signature;
            was.revision = ++m_revisions;
            was.pixels.reset();
            was.percents.reset();
            if (head.kind == DaLoadingLayer::Kind::Percent)
            {
                // every per cent the bar can show, drawn by the game once
                auto pictures = std::make_shared<xr_vector<DaPicture>>();
                pictures->reserve(101);
                const xr_string text = head.st->GetText() ? head.st->GetText() : "";
                for (int p = 0; p <= 100; ++p)
                {
                    string16 buf;
                    xr_sprintf(buf, "%d%%", p);
                    head.st->SetText(buf);
                    pictures->push_back(rasterize_text(rect, head.draw, head.st));
                }
                head.st->SetText(text.c_str());
                was.percents = pictures;
            }
            else
            {
                const auto draw = [&items, first, last] {
                    for (size_t i = first; i < last; ++i)
                        items[i].draw();
                };
                was.pixels = head.text ? rasterize_text(rect, draw, head.st) : rasterize(rect, draw);
                if (!was.pixels && rect.width() > 0 && rect.height() > 0)
                    return false;
            }
        }
        layer.revision = was.revision;
        layer.pixels = was.pixels;
        layer.percents = was.percents;

        if (head.text_shader.size())
        {
            layer.shader = head.text_shader;
            layer.letters = head.st->GetFont()->Em();
        }
        else if (head.kind == DaLoadingLayer::Kind::Media || head.kind == DaLoadingLayer::Kind::Shader)
        {
            // Where and how the static draws its texture (CUIStaticItem::RenderInternal says it, into the
            // interface's shader state, as the picture above was drawn) and what of: the presenter draws it the same.
            if (!same)
            {
                was.uv = g_da_ui_shader.uv;
                was.drawn.set(iFloor(g_da_ui_shader.rect.x), iFloor(g_da_ui_shader.rect.y), iCeil(g_da_ui_shader.rect.z),
                    iCeil(g_da_ui_shader.rect.w));
            }
            const CUIStaticItem* item = head.st->GetStaticItem();
            layer.texture = item->TextureName();
            layer.shader = item->ShaderName();
            layer.color = item->GetTextureColor();
            layer.silent = head.silent;
            layer.uv = was.uv;
            layer.rect = was.drawn;
        }
        else if (head.kind == DaLoadingLayer::Kind::Fill)
        {
            Frect bar;
            head.bar->GetAbsoluteRect(bar);
            const Irect b = to_screen(bar);
            layer.bar.set(float(b.lt.x), float(b.lt.y), float(b.rb.x), float(b.rb.y));
            layer.orient = head.bar->GetOrientMode();
            layer.tinted = head.bar->GetFillTint(layer.tint_min, layer.tint_mid, layer.tint_max, layer.tint_middle);
        }
        scene.push_back(std::move(layer));
    }

    da_loading_presenter_publish(scene);
    return true;
}
