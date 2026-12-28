#pragma once

#include "ui_defs.h"
#include "ui_debug.h"
#include "ui_focus.h"
#include "FontManager/FontManager.h"

#include "xrEngine/pure.h"
#include "xrEngine/device.h"

#include "xrCommon/xr_vector.h"
#include "xrCommon/xr_stack.h"

class CUICursor;
class CGameUI;

// How large the interface is shown, in hundredths (ui_scale). A layout keeps its own units: its windows and the pieces of
// the HUD are drawn in another size about their place, as far as the screen has room for them (UICore::SpaceOf).
extern int g_ui_scale;

class UICore : public CDeviceResetNotifier, public CUIResetNotifier
{
    C2DFrustum m_2DFrustum;
    C2DFrustum m_2DFrustumPP;
    C2DFrustum m_FrustumLIT;

    bool m_bPostprocess;

    CFontManager* m_pFontManager;
    CUICursor* m_pUICursor;
    CUIDebugger m_debugger;
    CUIFocusSystem m_focusSystem;

    // the xms_ui_shape shader every skinned window draws with (UIShape::Draw)
    ui_shader* m_shapeShader{};

    // what the cursor was over when it was last looked for
    Fvector2 m_cursor_at{};
    u32 m_cursor_arrangement{};
    u32 m_cursor_stamp{1};
    bool m_cursor_shown{};

    // of the window the player works with
    UISpace m_space;

    static inline bool s_narrow{};
    Fvector2 m_narrow_scale;
    Fvector2 m_pp_scale_;
    Fvector2 m_scale_;
    Fvector2* m_current_scale;

public:
    xr_stack<Frect> m_Scissors;

    UICore();
    ~UICore();
    void ReadTextureInfo();
    CFontManager& Font() { return *m_pFontManager; }
    ui_shader& ShapeShader();
    CUICursor& GetUICursor() { return *m_pUICursor; }
    // Another number when the cursor may stand over another window than before: it moved, or the windows did.
    u32 CursorStamp();
    auto& Focus() { return m_focusSystem; }
    auto& Debugger() { return m_debugger; }
    IC float ClientToScreenScaledX(float left) const { return left * m_current_scale->x; };
    IC float ClientToScreenScaledY(float top) const { return top * m_current_scale->y; };
    void ClientToScreenScaled(Fvector2& dest, float left, float top) const;
    void ClientToScreenScaled(Fvector2& src_and_dest) const;
    void ClientToScreenScaledWidth(float& src_and_dest) const;
    void ClientToScreenScaledHeight(float& src_and_dest) const;
    void AlignPixel(float& src_and_dest) const;

    const C2DFrustum& ScreenFrustum() const { return (m_bPostprocess) ? m_2DFrustumPP : m_2DFrustum; }
    C2DFrustum& ScreenFrustumLIT() { return m_FrustumLIT; }
    void PushScissor(const Frect& r, bool overlapped = false);
    void PopScissor();

    // Where a window of this rectangle is shown: one at an edge of the screen keeps to it, one of the whole screen never
    // grows.
    static UISpace SpaceOf(const Frect& window);
    // The space the cursor is told in, and what follows the cursor is drawn in: the hints, an open list, a carried thing.
    void SetSpace(const UISpace& space) { m_space = space; }
    const UISpace& Space() const { return m_space; }
    // What the screen shows of that space.
    Frect Room() const
    {
        const Fvector2 lt = m_space.In({0.f, 0.f}), rb = m_space.In({UI_BASE_WIDTH, UI_BASE_HEIGHT});
        return {lt, rb};
    }

    void pp_start();
    void pp_stop();
    void RenderFont();

    virtual void OnDeviceReset() override;
    void OnUIReset() override;
    // Lays the interface out for a surface of 4:3 and back (UINarrowCanvas). Returns what it was.
    bool SetNarrow(bool narrow);
    static bool is_widescreen();
    static float get_current_kx();
    static shared_str get_xml_name(pcstr path, pcstr fn);

    IUIRender::ePointType m_currentPointType;
};

extern CUICursor& GetUICursor();
extern UICore& UI();

// A window that lies on a surface of 4:3 and not on a wide screen, as the PDA does on the device in the hands, is made,
// updated, drawn and pressed while one of these lives: its layouts, letters and cursor are those of such a screen. The
// surface is as high as the target and lies at its left edge.
class UINarrowCanvas
{
public:
    explicit UINarrowCanvas(const bool narrow = true) : m_before(UI().SetNarrow(narrow)) {}
    ~UINarrowCanvas() { UI().SetNarrow(m_before); }
    UINarrowCanvas(const UINarrowCanvas&) = delete;
    UINarrowCanvas& operator=(const UINarrowCanvas&) = delete;

private:
    const bool m_before;
};
