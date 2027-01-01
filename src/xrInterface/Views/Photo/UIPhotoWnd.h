// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Photo.h"
#include "xrInterface/Stage/UIDialogWnd.h"

class CUIPhotoFrame;
class CUIPhotoKeys;
class CUIPhotoRow;
class CUIStatic;
class CUITabControl;
class CUIXml;

// The window of the photo mode (docs/dead-air/PHOTO_MODE.md): the panel with the tabs and the rows of a page, the keys beside
// it, and what is laid over the picture, its cut edges, guides and the mark of the focus. Who flies the camera is not its
// business.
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
    void SendMessage(CUIWindow* from, s16 message, void* data) override;

    bool TakesAllInput() const override { return true; }
    bool NeedCursor() const override;
    pcstr GetDebugType() override { return "CUIPhotoWnd"; }

    void Choose(size_t row);

private:
    void MakeTabs(CUIXml& xml);
    void LayTabs(const CUIXml& xml);
    void ShowRows();
    void ShowPage();
    void ShowPanel();
    void ShowKeys();
    void Turn(bool next);
    void Step(int rows);
    // The rows from there on, as the scroll bar is held at this height of the screen.
    void Scroll(float y);
    [[nodiscard]] bool OverPanel() const;
    void Change(int by);
    void Act();
    // What the chosen row says, aloud for who listens.
    void Tell() const;
    bool Press(int key);
    bool PressPad(int key);

    ui::Binder m_shown;
    CUIPhotoFrame* m_frame{};
    CUIWindow* m_panel{};
    CUITabControl* m_tabs{};
    CUIPhotoKeys *m_before{}, *m_after{}; // that turn the tabs
    CUIPhotoKeys* m_keys{};
    CUIStatic* m_notice{};
    CUIWindow *m_track{}, *m_thumb{};
    xr_vector<CUIPhotoRow*> m_rows;

    size_t m_chosen{};
    size_t m_top{}; // the first row in sight
    bool m_scrolls{}; // the scroll bar is held
    int m_held{}; // the key that repeats
    u32 m_repeat_at{};
    u32 m_shots{};
    u32 m_notice_till{};
    std::optional<bool> m_pad; // the keys that are shown are its
    xr_string m_pace;
};
