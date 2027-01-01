// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the windows of the services share: signs that change, buttons of a layout old or new, scales. A node a layout
// does not have gives nothing, and the window does without that part.

#pragma once

#include "xrCommon/xr_vector.h"
#include "xrUICore/Static/UIShapeStyle.h"
#include "xrUICore/Static/UIStatic.h"

namespace ui
{
enum class ModSign : u8;
}
class CUIButton;
class CUIProgressBar;
class CUIScrollView;
class CUIXml;

namespace ServiceParts
{
// A shape of a layout: a static with a <shape>, or the shape written on the node itself as the first layouts had it.
CUIStatic* CreateSign(CUIXml& xml, pcstr path, CUIWindow* parent);
void SetSign(CUIWindow& sign, SUIShapeStyle::Kind kind, u32 color);
// What is the matter with a mod: its sign and the colour of it; hidden when nothing is.
void SetSign(CUIWindow& sign, ui::ModSign state);
// Of a star or a scale: the part that is lit.
void SetPart(CUIWindow& sign, float from, float to);

// Five stars in a row from the one of the layout, `step` apart.
class Stars
{
public:
    void Init(CUIXml& xml, pcstr path, CUIWindow* parent);
    void Set(float average);
    void Show(bool shown);
    void SetTop(float y);

private:
    CUIStatic* m_stars[5]{};
};

// Drawn by a style of the theme or by looks of its own.
CUIButton* CreateButton(CUIXml& xml, pcstr path, CUIWindow* parent);
// A tab that is open, a filter that is on.
void SetOn(CUIButton& button, bool on);

u32 Color(pcstr name);

// Of the words in the letters of `owner`, in units of the interface.
float WordsWidth(CUIStatic& owner, pcstr words);
// The words of a string table, set when they are others.
void SetWords(CUIStatic* owner, pcstr id);

// A module or a release without a picture shows the first letter of its name in its place.
xr_string Initial(const xr_string& name);
// The picture of a module, or the letter in its place. None: the texture is let go.
void SetPicture(CUIStatic* picture, CUIStatic* initial, const xr_string& texture, const xr_string& name);

// A scale of a work whose length nobody knows: a lit part runs along it. Called every frame.
void RunScale(CUIProgressBar& scale);
// The lit part of a scale has another colour when something went wrong.
void SetScaleState(CUIProgressBar& scale, bool failed);

// Lines of text one under another: those that are shown stand from `top` on, each as tall as its words. Returns where
// the last one ends.
float Flow(std::initializer_list<CUIStatic*> lines, float top, float gap);

// The parts of a window that come, go or grow with their text. What lies below a part moves, the steel round it follows
// and the window keeps its middle.
class Folds
{
public:
    // Of the window as its layout made it, with every child in its place.
    void Init(CUIWindow& window);
    // A strip across the window, from edge to edge.
    size_t Add(float top, float bottom);
    [[nodiscard]] float Height(size_t part) const { return m_parts[part].natural; }
    // 0: folded away; the children inside are hidden by the window.
    void Size(size_t part, float height) { m_parts[part].height = height; }
    void Apply();

private:
    struct Part
    {
        float top, natural, height;
    };
    struct Child
    {
        CUIWindow* window;
        float top, bottom;
    };
    [[nodiscard]] float Moved(float y) const;

    CUIWindow* m_window{};
    float m_top{}, m_height{};
    xr_vector<Part> m_parts;
    xr_vector<Child> m_children;
};

// Two buttons side by side: one alone takes the place of both.
class ButtonPair
{
public:
    void Init(CUIWindow* left, CUIWindow* right);
    void Show(bool left, bool right);

private:
    CUIWindow* m_left{};
    CUIWindow* m_right{};
    float m_x{}, m_width{}, m_leftWidth{}, m_rightX{}, m_rightWidth{};
    bool m_row{}; // they do stand in one row
};

// What a release brings: a mark before each line that begins with a dash. The layout has the scroll (changes), the look
// of its words (changes_text) and, if it wants them, that of the marks (changes_mark).
class ChangeList
{
public:
    void Init(CUIXml& xml, CUIWindow* parent);
    void Set(const xr_string& changes);
    [[nodiscard]] CUIScrollView* View() const { return m_view; }

private:
    void Add(std::string_view line);

    CUIScrollView* m_view{};
    CUIStatic m_words{"changes_text"};
    CUIStatic m_mark{"changes_mark"};
    bool m_marked{};
};
} // namespace ServiceParts
