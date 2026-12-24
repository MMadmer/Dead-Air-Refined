#pragma once

#include "Include/xrRender/UIShader.h"

namespace xray::render
{
class dxUIShader : public IUIShader
{
public:
    void Copy(IUIShader& _in) override;
    void create(LPCSTR sh, LPCSTR tex = nullptr) override;
    bool inited() override { return m_shader; }
    void destroy() override;

    bool operator==(const IUIShader& other) const override;

    void Set(const ref_shader& shader);
    const ref_shader& Get() const { return m_shader; }

    // The picture of the first pass: its "s_base", or its first texture where it names none.
    CTexture* GetBaseTexture() const { return m_picture; }
    // It draws nowhere but between the corners it is given.
    bool InPlace() const { return m_in_place; }
    // It asks for the rectangle of the window it draws.
    bool Windowed() const { return m_windowed; }

    bool GetBaseTextureResolution(Fvector2& res) override;
    xrImTextureData GetImGuiTextureId() override;

private:
    ref_shader m_shader;
    // What the interface asks of it for everything it draws, worked out as the shader is set.
    CTexture* m_picture{}; // the shader holds it
    bool m_in_place{};
    bool m_windowed{};
};

// The rectangle of the window a shader draws, and of the picture in it, for shaders that name them.
inline constexpr ConstantName kUiRect{"xms_ui_rect"}, kUiUv{"xms_ui_uv"};
} // namespace xray::render
