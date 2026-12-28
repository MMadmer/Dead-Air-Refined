#pragma once

#include "xrInterface/Model/ViewModel.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Windows/UIWindow.h"

class CMMSound;
class CUIScrollView;
class CUIXml;

// A line of the menu: a word on the picture itself, its colours from the page it is of.
class CUIMenuLine final : public CUIStatic
{
public:
    CUIMenuLine();
    ~CUIMenuLine() override;

    void SetColors(u32 usual, u32 chosen, u32 dim) { m_usual = usual, m_chosen = chosen, m_dim = dim; }
    void ShowChosen(bool chosen) { SetTextColor(!IsEnabled() ? m_dim : chosen ? m_chosen : m_usual); }

    bool held{}; // the script has nothing for it to do

    pcstr GetDebugType() override { return "CUIMenuLine"; }

private:
    u32 m_usual{}, m_chosen{}, m_dim{};
};

// The lines of the main menu, of the pause and of the death, and the mark that slides to the one chosen. A layout has as
// many pages and lines as it likes; what the engine does not know by name is the script's.
class CUIMMShniaga final : public CUIWindow
{
public:
    enum enum_page_id
    {
        epi_main = 0x00,
        epi_new_game,
        epi_new_network_game,
        epi_none
    };

    CUIMMShniaga();
    ~CUIMMShniaga() override;

    void InitShniaga(CUIXml& xml_doc, pcstr path);
    void Update() override;

    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    bool OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action) override;
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData = nullptr) override;

    void SetVisibleMagnifier(bool f);
    void SetPage(enum_page_id page_id, pcstr xml_file, pcstr xml_path);
    void ShowPage(enum_page_id page_id);
    // A line with nothing to do now is dim, and is passed by.
    void EnableLine(pcstr name, bool enabled);

    pcstr GetDebugType() override { return "CUIMMShniaga"; }

private:
    struct Page
    {
        xr_vector<CUIMenuLine*> lines;
        shared_str left_at; // the line it was left from
        bool centered{};
    };

    void ReadPage(Page& page, CUIXml& xml_doc, pcstr path, bool required = true);
    void DropPage(Page& page);
    void DimLines();

    CUIMenuLine* Line(pcstr name);
    CUIMenuLine* LineAt(const Fvector2& cursor);
    CUIMenuLine* NextLine(CUIMenuLine* from, int way, bool round);
    // Neither a line nor nothing: a link in the corner, or what a script added.
    [[nodiscard]] bool FocusIsElsewhere() const;

    void Select(CUIMenuLine* line, bool slide = true);
    bool Step(int way);
    void Act();

    [[nodiscard]] float MarkPlace() const;
    void PlaceMark(float y);
    void MarkBackdrop();

    CUIScrollView* m_view;
    CUIStatic* m_shniaga;
    CUIStatic* m_magnifier;
    CUIStatic* m_anims[2]{};
    std::unique_ptr<CMMSound> m_sound;

    Page m_pages[epi_none];
    enum_page_id m_page{epi_none};
    CUIMenuLine* m_selected{};

    ui::Binder m_shown;

    // the slide of the mark
    bool m_sliding{};
    u32 m_start_time{};
    u32 m_run_time{};
    float m_origin{};
    float m_offset{};
    float m_view_top{};
    float m_mag_pos{};

    u32 m_repeat_at{};
    bool m_behind{}; // another window is over the menu
    bool m_backdrop_marked{};
};
