// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Stage/InputRow.h"
#include "xrUICore/Static/UIShapeStyle.h"
#include "xrUICore/Windows/UIWindow.h"

class CUIDialogWnd;
class CUIFrameWindow;
class CUIShape;
class CUIStatic;
class CUIXml;

namespace ui
{
enum class Attitude : u8;
struct PersonView;
} // namespace ui

// A page of the PDA: while it is the one that is seen, the window it lies in reads its buttons. A page of a script lies
// in the script's own window, which is shown and hidden without a word to it, so the page finds out by itself.
class CUIPdaPage : public CUIWindow
{
    using inherited = CUIWindow;

public:
    void Update() override;

    // None of the pages is seen: the window shows something else, and a button of theirs would do nothing there.
    [[nodiscard]] static bool Closed();
    static void TakeBackRows(CUIDialogWnd& window);

protected:
    explicit CUIPdaPage(pcstr name) : CUIWindow(name) { StayAwake(true); }

    // What the buttons do on the page.
    virtual xr_vector<SInputRow> Inputs() { return {}; }
    // The page has come into sight.
    virtual void Opened() {}

    [[nodiscard]] bool IsOpen() const;
    // The rows are told by themselves when the page opens, and once more when their words have changed.
    void OfferInputs();

private:
    // Rows stay in a window that may outlive the page, or be outlived by it.
    std::shared_ptr<bool> m_alive{std::make_shared<bool>(true)};
};

// The words about what stands under the cursor, beside it.
class CUIPdaHint final : public CUIWindow
{
public:
    CUIPdaHint() : CUIWindow("CUIPdaHint") {}

    // The window of `path` with <background/> and <text/>, grown to its words.
    void Init(CUIXml& xml, pcstr path);
    // None: nothing is said.
    void Tell(const CUIWindow* owner, const shared_str& words);
    pcstr GetDebugType() override { return "CUIPdaHint"; }

private:
    CUIFrameWindow* m_background{};
    CUIStatic* m_text{};
};

// Somebody in a row or on a card, by the parts the layout has.
struct SPersonParts
{
    CUIStatic* portrait{};
    CUIStatic* name{};
    CUIStatic* rank{};
    CUIStatic* faction{}; // the sign
    CUIShape* hand{};     // of the reputation
    CUIShape* attitude{};

    void Init(CUIXml& xml, pcstr path, CUIWindow* parent);
    void Show(const ui::PersonView* person) const;
};

namespace pda
{
// The path of a child of a node.
struct Node
{
    string512 path;
    Node(const pcstr parent, const pcstr child) { strconcat(path, parent, ":", child); }
    operator pcstr() const { return path; }
};

// A shape the layout may leave out.
CUIShape* make_shape(CUIXml& xml, pcstr path, CUIWindow* parent);

// Puts a sheet beside a window, whole on the page.
void put_beside(CUIWindow& sheet, const CUIWindow& owner, bool left);
// Shows a texture by its name; none: nothing.
void show_picture(CUIStatic* picture, const shared_str& texture);
// The same across the whole width: what is too high for the place is cut from below, nothing is drawn out.
void show_cut(CUIStatic* picture, const shared_str& texture);
// Sets the words of a static the layout may leave out.
void write(CUIStatic* place, pcstr words);
inline void write(CUIStatic* place, const shared_str& words) { write(place, words.c_str()); }
void write(CUIStatic* place, int number);
// 12345 as `12 345`.
shared_str with_spaces(int number);
// A colour of the theme.
u32 color(pcstr name);
// The colour of an attitude, and its sign: a circle, a square, a triangle.
u32 attitude_color(ui::Attitude attitude);
const SUIShapeSkin* attitude_skin(ui::Attitude attitude); // none: no sign
void set_attitude(CUIShape* sign, ui::Attitude attitude);
void set_sign(CUIShape* sign, SUIShapeStyle::Kind kind, u32 color);

// The pages the scripts put into their windows (CScriptXmlInit::InitPdaPage). Null: there is none of the name.
CUIWindow* make_page(pcstr name);
} // namespace pda
