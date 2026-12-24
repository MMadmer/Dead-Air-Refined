#include "stdafx.h"
#include "dxUIShader.h"

namespace xray::render
{
namespace
{
// The vertex shaders of the interface that put a corner where it is given and nowhere else.
bool keeps_corners(const SPass& pass)
{
    if ((pass.gs && pass.gs->sh) || (pass.hs && pass.hs->sh) || (pass.ds && pass.ds->sh) || !pass.vs || !pass.vs->source)
        return false;
    for (const pcstr name : {"stub_notransform_t", "stub_notransform_t_m2", "stub_notransform_t_m4", "hud_crosshair",
             "xms_ui_shape"})
        if (!xr_strcmp(pass.vs->source, name))
            return true;
    return false;
}

CTexture* picture_of(const SPass& pass)
{
    if (!pass.T || pass.T->empty())
        return nullptr;

    const ref_constant base = pass.constants ? pass.constants->get("s_base") : ref_constant{};
    if (!base)
        return pass.T->front().second._get();
    for (const auto& [stage, texture] : *pass.T)
        if (stage == base->samp.index)
            return texture._get();
    return nullptr;
}
} // namespace

const shared_str& ui_rect_name()
{
    static const shared_str name("xms_ui_rect");
    return name;
}

const shared_str& ui_uv_name()
{
    static const shared_str name("xms_ui_uv");
    return name;
}

void dxUIShader::Set(const ref_shader& shader)
{
    m_shader = shader;
    m_picture = nullptr;
    m_in_place = m_windowed = false;
    if (!m_shader || !m_shader->E[0] || m_shader->E[0]->passes.empty())
        return;
    const SPass& pass = *m_shader->E[0]->passes[0];
    m_picture = picture_of(pass);
    m_in_place = keeps_corners(pass);
    m_windowed = pass.constants && (pass.constants->get(ui_rect_name()) || pass.constants->get(ui_uv_name()));
}

void dxUIShader::Copy(IUIShader& _in) { *this = *((dxUIShader*)&_in); }
void dxUIShader::create(LPCSTR sh, LPCSTR tex)
{
    ref_shader shader;
    shader.create(sh, tex);
    Set(shader);
}
void dxUIShader::destroy() { Set({}); }

bool dxUIShader::operator==(const IUIShader& other) const
{
    return m_shader == static_cast<const dxUIShader&>(other).m_shader;
}

xrImTextureData dxUIShader::GetImGuiTextureId()
{
    const auto texture = GetBaseTexture();
    if (!texture)
        return {};

    return
    {
        texture->GetImTextureID(),
        {
            (float)texture->get_Width(),
            (float)texture->get_Height()
        }
    };
}

bool dxUIShader::GetBaseTextureResolution(Fvector2& res)
{
    const auto texture = GetBaseTexture();
    if (!texture)
    {
        res = {};
        return false;
    }

    // A picture has a size once it was bound: its file is read there, a film makes its surface there.
    if (!texture->get_Width())
        RCache.set_Shader(m_shader);

    res = { float(texture->get_Width()), float(texture->get_Height()) };
    return true;
}
} // namespace xray::render
