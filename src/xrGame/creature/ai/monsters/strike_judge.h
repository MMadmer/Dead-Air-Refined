// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Whether a beast hurts whom it strikes at: judged from the poses that were shown, frame by frame, while the strike lasts.
#pragma once

#include "creature/ai/monsters/strike.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrCore/Animation/Blends.h"

struct SAAParam;
class CBaseMonster;

// Follows the strikes of one playing of a motion. The way of each end is taken from pose to pose, about the victim, so that
// neither a fast one nor a long frame lets it pass through him.
class StrikeFollower
{
    static constexpr u32 most_strikes = 6; // of one motion

    struct Lasting
    {
        u32 index{}; // among the strikes that are known
        strike::Swing swing;
        std::array<Fvector, strike::most_ends> places{}; // from the feet of the victim
        float nearest{flt_max};
        bool placed{};
        bool swung{};
    };

    BlendRef m_blend;
    std::array<Lasting, most_strikes> m_lasting{};
    u32 m_count{};
    float m_seen{}; // s of the clip it was last looked at
    u16 m_victim{u16(-1)};

    void begin(std::span<const strike::Strike> known);
    void leave(std::span<const strike::Strike> known, const CEntityAlive* victim);
    void judge(Lasting& lasting, const strike::Strike& stroke, float to, const CGameObject& beast,
        const CEntityAlive* victim, std::optional<strike::Body>& body);

protected:
    // The end of a limb has reached him: is the blow one that counts?
    virtual bool lands(const strike::Strike& stroke, const CEntityAlive& victim) = 0;
    // It strikes, whether or not it meets anybody.
    virtual void swung(const strike::Strike& stroke) = 0;
    virtual void judged(
        const strike::Strike& stroke, const CEntityAlive& victim, bool hits, float nearest, float share) = 0;

public:
    virtual ~StrikeFollower() = default;

    [[nodiscard]] const BlendRef& followed() const { return m_blend; }

    // Before the beast moves in a frame: what was shown in the last one is looked at. A motion that is the flight of a leap
    // strikes by the leap alone.
    void look(const BlendRef& playing, std::span<const strike::Strike> known, const CGameObject& beast,
        const CEntityAlive* victim, bool leaps = false);
    // The same playing goes on as another blend, on another model.
    void go_on(const BlendRef& blend, std::span<const strike::Strike> known);
    void drop();
};

// The front of a body that flies at somebody, followed from frame to frame: the head, the forepaws, the breast.
class FlyingFront
{
    static constexpr u32 most_places = 32;

    std::array<Fvector, most_places> m_places{};
    u32 m_count{};
    u16 m_victim{u16(-1)};

public:
    void drop() { m_victim = u16(-1); }
    // It was with him in the last frame.
    [[nodiscard]] bool follows() const { return m_victim != u16(-1); }
    // How near it has come to him on its way since the last frame.
    [[nodiscard]] float comes(const CGameObject& beast, std::span<const strike::End> ends, const CEntityAlive& victim);
};

// The blows of a beast by its table of them.
class StrikeJudge final : public StrikeFollower
{
    CBaseMonster* m_object{};
    xr_vector<strike::Strike> m_strikes;
    // Of every model it has been seen in: a creature that changes its look comes back to it.
    xr_vector<std::shared_ptr<strike::Book>> m_books;
    std::span<const strike::End> m_ends;
    collide::rq_results m_found;
    bool m_leaps{}; // the motion that is followed is the flight of a leap: the leap itself judges it

    [[nodiscard]] SAAParam& blow_of(const strike::Strike& stroke) const;
    [[nodiscard]] bool within(const strike::Strike& stroke, const CEntityAlive& victim) const;

    bool lands(const strike::Strike& stroke, const CEntityAlive& victim) override;
    void swung(const strike::Strike& stroke) override;
    void judged(const strike::Strike& stroke, const CEntityAlive& victim, bool hits, float nearest, float share) override;

public:
    // The rows of its table, for the model it has now.
    void learn(CBaseMonster& object, std::span<const strike::Row> rows);
    void look(const BlendRef& playing);
    void go_on(const BlendRef& blend) { StrikeFollower::go_on(blend, m_strikes); }
    // The clip has come to the moment the table gives a blow: that is the word on a motion where nothing plain strikes.
    void told(MotionID motion, float time);

    // What plays is the flight of a leap.
    [[nodiscard]] bool leaps() const { return m_leaps; }
    [[nodiscard]] std::span<const strike::End> ends() const { return m_ends; }
    [[nodiscard]] bool reaches(const CEntityAlive& victim);
    // From how far a strike of the motion is sure to land; as far as you like when it has none.
    [[nodiscard]] float lands_within(MotionID motion) const;
    // Where the strikes of what plays now pass over a victim near by who lies or sits lower than they go: how far ahead of
    // the feet and how high, and how high he is. Nothing when they meet him as they are.
    struct Over
    {
        float ahead{}, height{}, wanted{};
    };
    [[nodiscard]] std::optional<Over> passes_over(const CEntityAlive& victim) const;
    // The share of the motion at which it strikes first; nothing when it does not.
    [[nodiscard]] std::optional<float> strikes_at(MotionID motion) const;
};
