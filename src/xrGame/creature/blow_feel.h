// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a blow does to a person besides the wound: the barrel is thrown aside, and who goes stumbles.
// [ai_blow] of dead_air_x64_ai.ltx (docs/dead-air/MODDING.md, "How people feel a blow").
#pragma once

struct BlowRules
{
    enum class Part : u8
    {
        body,
        head,
        arm,
        leg,
        count,
    };
    struct Felt
    {
        float aim;  // the share of his hold on the weapon that is lost
        float step; // and of his speed
    };

    BlowRules(const CInifile& ini, const shared_str& section);

    // `impulse` in N s, `wound` as a share of the health, by what the vest has let through.
    [[nodiscard]] Felt felt(Part part, float impulse, float wound) const;

private:
    float m_hard_push{100.f}, m_hard_wound{.6f};
    Felt m_most[size_t(Part::count)]{{.8f, .35f}, {1.f, .35f}, {1.f, .35f}, {.6f, .7f}};
};
