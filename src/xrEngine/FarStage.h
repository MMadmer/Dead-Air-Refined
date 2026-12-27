// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Shows the life beyond the online radius (docs/dead-air/EFFECTS.md): figures of those who are seen, their torches and camp
// fires as points of light, and the change from a figure to the object it stands for and back. What it knows of the
// simulation it reads from a Source; what it shows is a picture alone, which nothing in the game can find, hit or hear.
#pragma once

#include "Render.h"

#include "Include/xrRender/animation_motion.h"
#include "xrAssets/Lane.h"
#include "xrCore/Animation/SkeletonMotionDefs.hpp"
#include "xrCore/Threading/Task.hpp"
#include "xrCrowd/FarSquads.h"

#include <memory>
#include <unordered_map>
#include <vector>

class IGameObject;

namespace effects
{
struct Viewer;
}

class FarStage : private Noncopyable
{
public:
    // What the game knows of a frame.
    struct Facts
    {
        Fvector player{};     // by whom the simulation switches
        float online = 0;     // metres from him at which creatures become real
        float hour = 12;      // of the game's clock, as scripts are told it
        float farthest = 0;   // metres: the weather hides what is behind
        bool (*rain_puts_out)(const Fvector& place) = nullptr; // a camp fire there
    };

    struct FireAt
    {
        u16 id;
        Fvector place;
    };

    explicit FarStage(const crowd::Ways& ways);
    ~FarStage();

    // A level is up whose simulation can be read, and it goes.
    void begin(std::unique_ptr<const crowd::far_life::Source> source, std::span<const FireAt> fires);
    void leave();
    bool has_begun() const { return m_source != nullptr; }

    // Every frame. Without it nothing is read and nobody goes on.
    void tell(const Facts& facts);
    bool is_dark() const { return m_source && crowd::far_life::is_torch_hour(m_facts.hour); }
    // Of those who are real.
    void tell_torch(u16 person, bool is_lit);
    void tell_fire(u16 fire, bool burns);
    // A creature is about to stop being an object. Its place, look and motion are kept for the figure that takes over.
    void object_goes(const IGameObject& object);

    void go_on(float dt, const effects::Viewer& viewer);

private:
    using Squad = crowd::far_life::Squad;
    using Walker = crowd::far_life::Walker;
    using Look = crowd::far_life::Look;
    using Verdict = crowd::far_life::Verdict;
    using Rays = crowd::far_life::Rays;

    class Figure;

    // A model that is fetched before it is needed.
    class Model
    {
        enum class State : u8
        {
            Unasked,
            Asked,
            Missing
        } m_state = State::Unasked;
        shared_str m_name;
        Assets::Ticket m_coming;

    public:
        Model() = default;
        explicit Model(const shared_str& name) : m_name(name) {}

        void announce(float need);
        // Null until it is there.
        IRenderVisual* take(u32& models_left);
        void refuse() { m_state = State::Missing; }
    };

    // A member who has been looked at.
    struct Someone
    {
        Look look;
        u32 jumps = 0; // of his squad by then
        u32 used = 0;  // the tick
        Model body, weapon;
        Figure* figure = nullptr;
    };

    struct Candidate
    {
        float distance; // a little less for who is shown already
        const Squad* squad;
        const Walker* walker;
        bool has_entered; // from beside the picture, not from behind something in it
    };

    // What was seen of an object as it went.
    struct Playing
    {
        MotionID motion;
        float time = 0, speed = 1, amount = 0;
    };
    struct Departed
    {
        u16 id = crowd::far_life::no_one;
        shared_str visual;
        Fmatrix place;
        std::array<Playing, MAX_PARTS> playing;
    };

    // The torch of one who is real, or will be in a moment.
    struct Torch
    {
        u16 person;
        bool is_lit;
        float held_until; // by the rule of the far ones: the game has yet to hand him his own
        Fvector place{}, way{};
    };

    struct Fire
    {
        u16 id;
        Fvector place;
        bool has_roof;
        crowd::far_life::FarFire rule;
        float looked_at = 0;
        bool burns = false;
        float real_for = 0; // seconds
        bool is_told = false, told = false;
        Verdict sight;
    };

    std::unique_ptr<const crowd::far_life::Source> m_source;
    crowd::far_life::Squads m_squads;
    crowd::far_life::Reading m_reading;
    crowd::far_life::Player m_player;
    Facts m_facts;
    bool m_is_told = false;
    u32 m_tick = 0;
    float m_now = 0;

    std::unordered_map<u16, Someone> m_people;
    std::vector<std::unique_ptr<Figure>> m_figures;
    std::vector<Candidate> m_candidates;
    u32 m_looks_left = 0, m_models_left = 0; // of the tick
    std::array<Departed, 16> m_departed;
    u32 m_departures = 0;

    std::vector<Torch> m_torches;
    std::vector<Fire> m_fires;
    std::vector<FarLight> m_lights;
    bool m_has_shone = false;

    Rays m_rays;
    std::span<Rays::Ray> m_sent; // the task answers them until the next tick
    Fvector m_sent_from{};
    TaskHandle m_answering;

    void rest();
    void take_answers();
    void send_rays(const Fvector& eye);
    void answer_rays() const;
    Verdict* verdict(u32 target);

    static float pixels(const effects::Viewer& viewer, float distance);
    float reach() const;
    void look_at_squads(float dt, const effects::Viewer& viewer);
    void look_at(Squad& squad, float dt, const effects::Viewer& viewer);
    void put_away(Squad& squad);
    Someone* someone(u16 id, const Squad& squad);
    bool has_torch(const Squad& squad, const Walker& walker);

    void take_departed(const effects::Viewer& viewer);
    Figure* make(Someone& one, const Squad& squad, const Walker& walker, IRenderVisual* visual);
    void show_figures(float dt, const effects::Viewer& viewer);
    bool hand_over(Figure& figure, const IGameObject& object, float dt) const;
    void settle_figures(float dt);
    void remove_figure(size_t index);

    void watch_fires(float dt);
    void light_up(const effects::Viewer& viewer);
    void shine(const Fvector& at, const Fvector& way, float share, bool has_patch, const Fvector& eye);
};
