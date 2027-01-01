// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Photo.h"
#include "xrInterface/Stage/UIDialogWnd.h"

class CUIPhotoFrame;
class CUIPhotoRow;
class CUIShape;
class CUIStatic;
class CUIXml;

// The window of the photo mode (docs/dead-air/PHOTO_MODE.md): the panel with the rows of a page, and what is laid over the
// picture, its cut edges, guides and the mark of the focus. Who flies the camera is not its business.
class CUIPhotoWnd final : public CUIDialogWnd
{
public:
    CUIPhotoWnd();
    ~CUIPhotoWnd() override;

    bool Init();

    void Update() override;
    bool OnKeyboardAction(int key, EUIMessages action) override;
    bool OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages action) override;
    bool OnMouseAction(float x, float y, EUIMessages action) override;

    bool TakesAllInput() const override { return true; }
    bool NeedCursor() const override;
    pcstr GetDebugType() override { return "CUIPhotoWnd"; }

    // The cursor is over the panel, and the wheel is for its rows.
    [[nodiscard]] bool OverPanel() const;
    void Choose(size_t row);

private:
    void MakePages(const CUIXml& xml);
    void ShowRows();
    void ShowPage();
    void ShowPanel();
    void ShowHints();
    void Turn(int pages);
    void Step(int rows);
    void Change(int by);
    void Act();
    // What the chosen row says, aloud for who listens.
    void Tell() const;
    bool Press(int key);
    bool PressPad(int key);

    ui::Binder m_shown;
    CUIPhotoFrame* m_frame{};
    CUIWindow* m_panel{};
    CUIStatic *m_page_name{}, *m_pace{}, *m_notice{};
    CUIWindow *m_clock{}, *m_back{}, *m_on{};
    xr_vector<CUIShape*> m_pages;
    xr_vector<CUIPhotoRow*> m_rows;

    size_t m_chosen{};
    int m_held{}; // the key that repeats
    u32 m_repeat_at{};
    u32 m_shots{};
    u32 m_notice_till{};
    bool m_pad{};
};
