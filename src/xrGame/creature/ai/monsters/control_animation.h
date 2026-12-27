#pragma once

#include "creature/ai/monsters/control_combase.h"
#include "creature/ai/monsters/strike_judge.h"

#include "Include/xrRender/RenderVisual.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "creature/ai/monsters/control_com_defs.h"

#include <optional>

struct SAnimationPart
{
    BlendRef blend;
    bool actual;
    float passed; // the share of the motion whose events have come
    // Where the motion begins and how fast it comes in. Nothing: from its first key, or at the share of a loop before it.
    std::optional<CycleStart> start;

    void init()
    {
        motion.invalidate();
        blend = {};
        actual = true;
        passed = 0.f;
        start.reset();
    }

    void set_motion(MotionID const& m);
    MotionID const& get_motion() const { return motion; }
private:
    MotionID motion;
};

struct SControlAnimationData : public ControlCom::IComData
{
    float _speed;
    IC void set_speed(float v)
    {
        _speed = v;
        VERIFY2(_abs(_speed) < 1000, "SControlAnimationData::set_speed too big");
    };
    IC float get_speed() { return _speed; };
    SAnimationPart global;
};

struct SAnimationSignalEventData : public ControlCom::IEventData
{
    MotionID motion;
    float time_perc;
    u32 event_id;
    IC SAnimationSignalEventData(MotionID m, float perc, u32 id) : motion(m), time_perc(perc), event_id(id) {}
};

class CControlAnimation : public CControl_ComPure<SControlAnimationData>
{
    using inherited = CControl_ComPure<SControlAnimationData>;

    IKinematicsAnimated* m_skeleton_animated;

    // animation events
    struct SAnimationEvent
    {
        float time_perc;
        u32 event_id;
    };

    using ANIMATION_EVENT_VEC = xr_vector<SAnimationEvent>;
    using ANIMATION_EVENT_MAP = xr_map<MotionID, ANIMATION_EVENT_VEC>;
    ANIMATION_EVENT_MAP m_anim_events;

    float m_saved_global_speed;
    StrikeJudge m_strikes;

public:
    bool m_global_animation_end;

public:
    virtual void reinit();
    virtual void update_frame();
    virtual void reset_data();

    void add_anim_event(MotionID, float, u32);

    // Finds the blows of the table in the clips of the model it has.
    void learn_strikes();
    // Before the body moves in a frame: whether what was shown in the last one has struck anybody.
    void judge_strikes() { m_strikes.look(m_data.global.blend); }
    void drop_strikes() { m_strikes.drop(); }
    StrikeJudge& strikes() { return m_strikes; }

    BlendRef current_blend() const { return m_data.global.blend; }

    // How far the motion has come: another model goes on from there. Asked while the model is still the old one.
    float moment() const;
    void restart(float from = 0.f);

    // Services
    float motion_time(MotionID motion_id, IRenderVisual* visual);

private:
    void play();
    void play_part(SAnimationPart& part, PlayCallback callback);
    void check_events(SAnimationPart& part);
    void check_callbacks();

    void restart(SAnimationPart& part, float from, PlayCallback callback);

public:
    enum EAnimationEventType
    {
        eAnimationHit = u32(0),
        eAnimationCustom
    };
};
