// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Menu/UISaveShot.h"

#include "Include/xrRender/UIShader.h"
#include "xrCore/Tuning.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
// configs\engine\saves.ltx
struct SavePicture
{
    shared_str noise;
    float cross;

    void Read(const Tuning::Section& in)
    {
        in(noise, "noise");
        in(cross, "cross");
    }
};
const Tuning::Table<SavePicture> g_save_picture{"engine_save_picture"};
} // namespace

void CUISaveShot::InitFromXml(CUIXml& xml, pcstr path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    m_quiet = xml.ReadAttribInt(path, 0, "quiet", 0) != 0;
}

void CUISaveShot::SetSave(pcstr name)
{
    m_name = name;
    m_line = m_name.empty() ? ui::SaveLine{} : ui::menu().save(name);
    SetPicture(m_line.pictured ? name : nullptr);
    StayAwake(!m_name.empty() && m_line.state == ui::SaveLine::State::Reading);
}

void CUISaveShot::SetFrame()
{
    m_name = nullptr;
    m_line = {};
    SetPicture("$user$game_frame");
    StayAwake(false);
}

void CUISaveShot::SetPicture(pcstr texture)
{
    m_texture = texture;
    m_picture.GetShader()->destroy();
    m_loaded = false;
    Stale();
}

void CUISaveShot::Update()
{
    CUIWindow::Update();
    if (m_line.state != ui::SaveLine::State::Reading || m_name.empty())
        return;
    if (Change(m_line, ui::menu().save(m_name.c_str())) && m_line.state != ui::SaveLine::State::Reading)
        StayAwake(false);
}

// The picture fills the window: what does not fit is cut off, on both sides of a row, on the left of the background, where the
// window with the list stands.
bool CUISaveShot::DrawPicture(const Frect& rect)
{
    if (m_texture.empty())
        return false;
    // Read from the disk only when it is seen: a list may have hundreds.
    if (!std::exchange(m_loaded, true))
        m_picture.CreateShader(m_texture.c_str());
    Fvector2 size{};
    if (!m_picture.GetShader()->inited() || !m_picture.GetShader()->GetBaseTextureResolution(size) || size.x < 1.f || size.y < 1.f)
        return false;

    Fvector2 part = size;
    // A square one holds the whole frame.
    if (!fsimilar(size.x, size.y))
    {
        Fvector2 seen;
        UI().ClientToScreenScaled(seen, rect.width(), rect.height());
        const float aspect = seen.x / _max(seen.y, 1.f);
        part = {_min(size.x, size.y * aspect), _min(size.y, size.x / aspect)};
    }
    else if (m_quiet)
        return false;
    const Fvector2 at{(size.x - part.x) * (m_quiet ? 1.f : 0.5f), (size.y - part.y) * 0.5f};
    m_picture.SetTextureRect(Frect().set(at.x, at.y, at.x + part.x, at.y + part.y));
    m_picture.SetPos(rect.lt.x, rect.lt.y);
    m_picture.SetSize({rect.width(), rect.height()});
    m_picture.Render();
    return true;
}

void CUISaveShot::Draw()
{
    const bool damaged = m_line.state == ui::SaveLine::State::Damaged;
    Frect rect;
    GetAbsoluteRect(rect);
    if ((damaged || !DrawPicture(rect)) && !m_quiet && !m_name.empty())
    {
        if (!m_noise.GetShader()->inited())
            m_noise.CreateShader(g_save_picture->noise.c_str());
        m_noise.SetPos(rect.lt.x, rect.lt.y);
        m_noise.SetSize({rect.width(), rect.height()});
        m_noise.Render();

        const SUIShapeSkin* cross = damaged ? UITheme::Skin("save_damaged") : nullptr;
        if (cross)
        {
            const float side = rect.height() * g_save_picture->cross, half = side * 0.5f;
            Fvector2 unit;
            UI().ClientToScreenScaled(unit, 1.f, 1.f);
            const Fvector2 centre{(rect.lt.x + rect.rb.x) * 0.5f, (rect.lt.y + rect.rb.y) * 0.5f};
            const float wide = half * unit.y / unit.x;
            UIShape::Draw(Frect().set(centre.x - wide, centre.y - half, centre.x + wide, centre.y + half),
                cross->looks[SUIShapeSkin::Normal]);
        }
    }
    CUIWindow::Draw();
}
