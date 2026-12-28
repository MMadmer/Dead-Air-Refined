// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/Hud.h"
#include "xrUICore/Static/UIStatic.h"

class CUIProgressBar;
class CUIProgressShape;

// How the player moves, how loud he is and how well he is seen: motion_icon.xml. Stands round the small map when the layout
// has the node "window", else where its background is.
class CUIMotionIcon final : public CUIStatic
{
public:
    CUIMotionIcon();

    [[nodiscard]] bool RoundMap() const { return m_round_map; }
    void AttachToMinimap(const Frect& rect);
    void Update() override;

    pcstr GetDebugType() override { return "CUIMotionIcon"; }

private:
    // A ring or a bar, whichever the layout has.
    struct SGauge
    {
        CUIProgressBar* bar{};
        CUIProgressShape* shape{};

        void Init(CUIXml& xml, pcstr path, CUIWindow* parent);
        void Set(float share) const; // of the whole
        explicit operator bool() const { return bar || shape; }
    };

    std::array<CUIStatic*, size_t(ui::HudGait::Sprint) + 1> m_gaits{};
    CUIProgressBar* m_power{};
    SGauge m_seen, m_noise;
    float m_seen_now{};
    float m_relative_size{1.f};
    bool m_round_map{};
    ui::Binder m_binder;
};
