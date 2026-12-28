// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What windows drew is kept until it changes (docs/dead-air/INTERFACE.md). A surface is one window with all in it, its
// drawing in the memory of the video card. A window that changed says so (CUIWindow::Stale) and marks those it lies in; when
// the surface is shown, the marked ones draw themselves again and everything around them is copied from what the surface
// held. With nothing marked the surface is shown as it is, and no window is asked anything.
#pragma once

#include "xrUICore/ui_defs.h"
#include "Include/xrRender/UIRender.h"
#include "xrCommon/xr_vector.h"

class CUIWindow;

// Where the last drawing of a window stands.
struct UIRecord
{
    u32 stamp{};       // of the drawing; 0: there is none
    u32 around{};      // the stamp of the drawing it lies in
    UIMark from, size; // from the start of that one
    Frect rect{};      // where the window was
    Frect cut{};       // the scissor of the time
};

class UICanvas
{
public:
    // One window drawing itself; those it draws stand inside.
    class Turn
    {
    public:
        Turn(CUIWindow* window, UIRecord& record);
        ~Turn();
        Turn(const Turn&) = delete;
        Turn& operator=(const Turn&) = delete;

    private:
        friend class UICanvas;
        friend class UISurface;

        Turn* const m_outer;
        CUIWindow* const m_window;
        UIRecord& m_record;
        const u32 m_now;      // the stamp of this drawing
        u32 m_before{};       // of the one the surface held, 0: it holds none
        UIMark m_start;       // here
        UIMark m_held;        // and there
        const u32 m_unready;
        bool m_again{}; // in the next frame
    };

    // Whether a surface is being drawn: what is drawn otherwise is of one frame and not kept.
    static bool Recording() { return s_turn != nullptr; }
    // The window that draws itself now.
    static CUIWindow* Drawing() { return s_turn ? s_turn->m_window : nullptr; }
    // Puts what the window drew last time in its place. False: it has to draw itself.
    static bool Again(UIRecord& record, const Frect& rect);

    // A thing the window draws is not there yet (a picture being made, a letter): it draws itself again in the next frame.
    static void Unready() { ++s_unready; }
    // The window that draws itself now cannot tell when what it draws changes: it draws itself again in the next frame.
    static void Unsure()
    {
        if (s_turn)
            s_turn->m_again = true;
    }
    // Something inside the window that draws itself now was changed by it; `inner` is the record of its child there. One
    // that was drawn before the change is drawn again in the next frame.
    static void Touched(const UIRecord* inner)
    {
        if (inner && inner->around == s_turn->m_now)
            s_turn->m_again = true;
    }

    // Changes that every window shows: the resolution, the theme, the language, the fonts, the bindings, the device in the
    // player's hands. All surfaces are drawn anew.
    static void Restyle() { ++s_look; }
    static u32 Look() { return s_look; }
    // Once a frame before the first surface: what the engine changes without telling.
    static void Begin();

    // Drawing a surface as if it held nothing, to compare what the windows give now with what it shows.
    struct Named
    {
        u32 from, to; // commands
        shared_str name;
        pcstr type;
    };

    // Windows drawn anew since the last call, those drawn oftenest first. They are counted from the first call on.
    struct Drawn
    {
        shared_str name;
        pcstr type;
        u32 times;
    };
    static xr_vector<Drawn> TakeDrawn();

private:
    friend class UISurface;

    static Frect Cut();

    static inline Turn* s_turn{};
    static inline u32 s_stamp{}, s_look{1}, s_unready{}, s_frame{u32(-1)};
    static inline xr_vector<Named>* s_names{};
    static inline xr_vector<Drawn> s_drawn;
    static inline bool s_counting{};
};

// A window of the topmost level as the video card has it.
class UISurface
{
public:
    UISurface() = default;
    ~UISurface() { Drop(); }
    UISurface(UISurface&& other) noexcept { *this = std::move(other); }
    UISurface& operator=(UISurface&& other) noexcept;

    // Draws the window here, in the order of everything else the interface draws. True: something of it was drawn anew.
    bool Show(CUIWindow& window);
    // Whether Show would draw anything anew.
    bool Stale(const CUIWindow& window) const;
    void Drop();

private:
    void Draw(CUIWindow& window, bool from_nothing);
    void Compare(CUIWindow& window);

    u32 m_id{};
    UIRecord m_record;
    u32 m_look{};
    const CUIWindow* m_window{};
};

// The console: compares every surface with its windows now and then and names the window that changed without saying so.
extern int g_ui_compare;
