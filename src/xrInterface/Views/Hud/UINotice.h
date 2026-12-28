// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrUICore/Static/UIStatic.h"

class CUIXml;

// How captions are read easier: larger letters, a dark strip under them (console ui_captions_large, ui_captions_back).
extern int g_ui_captions_large, g_ui_captions_back;

// What scripts, quests and the engine put over the world for a while: a node of ui_custom_msgs.xml with notice="1". The
// pieces of the node lie about its words, whatever they are and in whatever language:
//   <shade>  a shape behind the words: its place counts from their upper left corner, its size is added to theirs
//   <back>   the same, in place of the shade while ui_captions_back is on
//   <sign>   its place counts from the same corner; as_words="1": it has the colour of the words
//   <large>  the font of the words while ui_captions_large is 1, <huge> while it is 2
// caption="1": what somebody says. The last one said stands in its place, the one before it above, paler; there are no
// more than two.
// captions_down="..": while this one is on the screen the captions stand that much lower.
class CUINotice final : public CUIStatic
{
public:
    // Of a node without any of the three attributes: a plain CUIStatic.
    static CUIStatic* Create(CUIXml& xml, pcstr node);

    CUINotice(pcstr name, bool caption, float lowers);
    ~CUINotice() override;

    void Draw() override;
    void Update() override;
    pcstr GetDebugType() override { return "CUINotice"; }

private:
    // Which words there are now and where they stand.
    void Hear();

    CUIStatic *m_shade{}, *m_sign{};
    Frect m_shade_at{}, m_sign_at{}; // as the layout gives them
    bool m_sign_as_words{};
    bool m_caption;
    float m_lowers;

    shared_str m_words;
    Frect m_place{}; // of the words, counted from the corner of the window
    u32 m_said{};
};
