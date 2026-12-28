// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrUICore/Windows/UIFrameWindow.h"

class CUIStatic;
class CUIXml;
namespace ui
{
struct MapCard;
}

// What is told of a mark of the map: words, or the card of a task.
class CUIMapLocationHint final : public CUIFrameWindow
{
public:
    CUIMapLocationHint() : CUIFrameWindow("CUIMapLocationHint") {}

    void Init(CUIXml& xml, pcstr path);
    void Tell(const ui::MapCard& card);

    // The window it speaks of.
    void SetOwner(CUIWindow* owner) { m_owner = owner; }
    CUIWindow* GetOwner() const { return m_owner; }

    pcstr GetDebugType() override { return "CUIMapLocationHint"; }

private:
    void TellWords(const shared_str& words);
    void TellTask(const ui::MapCard& card);

    CUIWindow* m_owner{};
    CUIFrameWindow* m_border{}; // of the layouts of Shadow of Chernobyl
    CUIStatic* m_words{};
    CUIStatic* m_picture{};
    CUIStatic* m_name{};
    CUIStatic* m_received{};
    CUIStatic* m_left{};
    CUIStatic* m_text{};
    float m_edge{}; // of the picture; without one the name begins there
    float m_beside{}; // the name, beside the picture
    float m_margin{20.f}; // below the last line
    float m_words_width{};
};
