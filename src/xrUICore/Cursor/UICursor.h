#pragma once

#include "xrCore/Tuning.h"

class CUIWindow;
class CUIStatic;

struct MouseCursor
{
    xr_string picture;
    float size, height, stands_from_corner;
    u32 double_click;

    void Read(const Tuning::Section& in)
    {
        in(picture, "picture");
        in(size, "size");
        in(height, "height");
        in(stands_from_corner, "stands_from_corner", 1.f);
        in(double_click, "double_click");
    }
};
inline const Tuning::Table<MouseCursor> g_mouse_cursor{"engine_mouse_cursor"};

namespace XMS { struct CursorDecl; }

class CUICursor : public pureRender, public CDeviceResetNotifier, public CUIResetNotifier
{
    Fvector2 vPos{};
    CUIStatic* m_static{};
    const XMS::CursorDecl* m_shown{}; // a module's; null: the game's own
    Fvector2 m_point{};               // the point that clicks, from the picture's corner
    Fvector2 vPrevPos{};
    Fvector2 correction;
    bool bVisible{};
    bool m_bound_to_system_cursor{};
    // 3D PDA: the last frame in which the cursor and the hints are on the screen of the device. The ordinary fullscreen
    // OnRender leaves them alone in it.
    u32 m_rt_frame = u32(-1);
    bool m_in_rt_pass = false;

    void InitInternal();
    void SetVisible(bool visible);

public:
    void RenderToPdaScreen();
    // The texture of the device keeps them from an earlier frame.
    void StaysOnPdaScreen();
    CUICursor();
    ~CUICursor() override;

    void Show() { SetVisible(true); }
    void Hide() { SetVisible(false); }

    [[nodiscard]]
    bool IsVisible() const { return bVisible; }

    void OnRender() override;
    void OnDeviceReset() override;
    void OnUIReset() override;

    void WarpToWindow(const CUIWindow* wnd, bool center = false);
    void UpdateCursorPosition(Fvector2 pos);

    // Places are told in the space of the window the player works with (UICore::Space).
    void SetUICursorPosition(Fvector2 pos);

    [[nodiscard]]
    Fvector2 GetCursorPosition() const;

    [[nodiscard]]
    Fvector2 GetCursorPositionDelta() const;
};
