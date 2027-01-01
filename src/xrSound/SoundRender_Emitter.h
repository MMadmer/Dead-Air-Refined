#pragma once

#include "SoundFrame.h"
#include "SoundPath.h"
#include "SoundRender.h"
#include "SoundSelection.h"

// One playing of a sound: how far it is in the sound, how loud the listener would hear it and when the world does,
// whether it has a voice at the moment or not. It is changed from anywhere in the frame and told to the mixer by the
// sound engine's update alone.
class CSoundRender_Emitter final : public CSound_emitter
{
public:
    static constexpr u32 NO_PLACE = u32(-1);

    CSoundRender_Scene* scene{};
    ref_sound owner_data;

    CSound_params p_source{};
    float priority_scale{ 1.f };
    float smooth_volume{ 1.f }; // at the source
    float fade_volume{ 1.f };
    bool b2D{};
    bool bIgnoringTimeFactor{};
    bool open_air{}; // sounds all over the open air, not at one place in it
    float pitch_shift{ 1.f }; // of what comes nearer or goes away

    u32 place{ NO_PLACE }; // of its voice among the voices, which the core gives and takes
    SoundVoiceState voice;

private:
    enum State : u8
    {
        stStopped,
        stStarting,
        stDelayed,
        stPlaying,
    };

    State m_state{ stStopped };
    bool m_looped{};
    bool m_stopping{};
    bool m_audible{};
    bool m_restart{};  // the voice plays what is no longer to be heard
    bool m_missed{};   // had no voice when it mattered
    bool m_unheard{};  // lost its voice for being too quiet
    bool m_moving{};   // this update has taken it on
    u32 m_begun{ g_pauseMngr().SoundBegins() }; // by the count of the pauses
    u32 m_number{};
    float m_dt{}; // seconds of this update
    float m_delay{};
    float m_to_event{};
    float m_to_fade{}; // seconds until the listener hears that it was told to stop
    float m_since_look{};
    float m_size{ -1.f }; // below zero while nobody has told it
    float m_distance{};   // to the listener
    float m_away{};       // metres a second it goes away from him
    SoundPath m_path;
    SoundBands m_wind;      // what the wind takes of it, below zero what it brings,
    float m_brought{ 1.f }; // and how much louder it comes for it
    const SoundRule* m_rule{};
    float m_level{ 1.f }; // what the rule makes of the recording,
    bool m_levelled{};    // once that is known
    u8 m_bus{};
    u8 m_limit{ SoundMixTable::NONE };
    const SoundPlace* m_on_body{}; // of the player's own, while it is flat
    ObjectHandle m_whose;          // whoever it plays or played for: a name, nothing more
    float m_detuned{ 1.f };        // this playing against the recording
    bool m_was_heard{};
    float m_voiced{}; // for how long it has had its voice, in seconds
    float m_stood{};  // of what the voice has told, already taken off
    double m_place{}; // in the sound, in seconds of the sound itself; below zero it is still to begin
    double m_length{};
    double m_played{}; // seconds since the start, whatever the speed
    double m_seek{ -1. }; // where it is to go on from, none below zero
    double m_from{};      // where it begins,
    double m_until{};     // and ends, when that is before its own end
    bool m_cut{};         // it has come there
    bool m_known{};       // the table knows the recording by its name
    bool m_placed{ true }; // is where it is told to be
    SoundChain m_chain;

    void find_level();
    // Of the recording, by its own volume and by its owner's.
    [[nodiscard]] float own_volume() const { return p_source.base_volume * p_source.volume * m_level; }
    [[nodiscard]] float slider() const; // what the player's volumes and the table make of its bus
    [[nodiscard]] float size() const;
    [[nodiscard]] bool in_the_wind() const;
    void feel_the_wind();
    // From where on nothing is heard of it.
    [[nodiscard]] float farthest() const { return p_source.max_distance * std::max(m_brought, 1.f); }
    // What the distance leaves of it, and what of that its way does.
    [[nodiscard]] float carried() const;
    [[nodiscard]] SoundBands lost_on_the_way() const;
    [[nodiscard]] float loudness() const;
    [[nodiscard]] Fvector way() const; // from the listener to it
    // Seconds it is on its way to the listener.
    [[nodiscard]] float travel(const SoundAir& air) const;
    [[nodiscard]] float time_factor() const { return bIgnoringTimeFactor ? 1.f : psSoundTimeFactor; }
    [[nodiscard]] double speed() const { return std::clamp(p_source.freq * m_detuned * pitch_shift, EPS_L, 100.f); }
    [[nodiscard]] bool short_one() const;
    [[nodiscard]] bool arrives() const;
    // What it has sounded so far has not come to the listener yet.
    [[nodiscard]] bool on_its_way() const { return m_state == stPlaying && !arrives(); }
    [[nodiscard]] bool beyond() const;
    [[nodiscard]] bool muffled() const;
    void place_channels();
    void vary();
    void begin(const SoundAir& air);
    void move(float dt, const SoundAir& air);
    [[nodiscard]] bool advance(float dt);
    [[nodiscard]] bool listen(float dt);
    void propagate();
    [[nodiscard]] bool heard_by_the_world() const;
    void give_up_owner();
    void leave_owner();

public:
    explicit CSoundRender_Emitter(CSoundRender_Scene* scene, u32 number)
        : scene(scene), m_number(number), m_path(number) {}

    [[nodiscard]] CSoundRender_Source* source() const { return (CSoundRender_Source*)owner_data->handle; }
    [[nodiscard]] const SoundChain& chain() const { return m_chain; }
    [[nodiscard]] bool isPlaying() const { return m_state != stStopped; }
    [[nodiscard]] bool looped() const { return m_looped; }
    [[nodiscard]] bool has_voice() const { return place != NO_PLACE; }
    [[nodiscard]] u8 bus() const { return m_bus; }
    // As loud as it is on its bus.
    [[nodiscard]] float heard_volume() const { return smooth_volume * m_level * slider(); }
    // Two that play for the same one, one after the other: a radio and its next track.
    [[nodiscard]] bool goes_on_from(const CSoundRender_Emitter& other) const
    {
        return m_bus == other.m_bus && m_whose == other.m_whose && b2D == other.b2D && (m_whose || b2D);
    }
    [[nodiscard]] bool was_heard() const { return m_was_heard; }
    // It came to its end by itself: the voice still has the last of it to play.
    [[nodiscard]] bool ended() const { return !isPlaying() && m_place >= m_length; }
    // Seconds for which the listener still hears what has been stopped.
    [[nodiscard]] float lag(const SoundAir& air) const;

    // `named` is the sound it is by its name, whatever plays in its place.
    void start(const ref_sound& owner, const CSoundRender_Source& named, u32 flags, float delay);
    // The same sound begins again while it plays, as a playing of its own: all the game has set of the last one holds.
    void follow_on(const CSoundRender_Emitter& last);
    // Whether it is somewhere in the world. Two channels are nowhere unless they are told to be a point there or the table
    // knows the recording and says how wide it stands.
    void settle(bool two_channels, u32 flags, const Fvector* at);
    // Before its first update.
    void set_part(const SoundPart& part);
    void attach(CSoundRender_Source* tail);
    // A part that has been played gives its place in the chain to one that is to come; false when there is none.
    [[nodiscard]] bool make_room();
    // Over at once, whatever of it is on its way to the listener.
    void end();
    // By a pause that came after it had begun.
    [[nodiscard]] bool held() const { return g_pauseMngr().Holds(m_begun); }

    // Once a frame: it moves on, with what its voice has told of how long it stood,
    void update(float real_dt, float stood, const SoundAir& air);
    // then those that are late look for their ways to the listener, side by side,
    [[nodiscard]] float lateness() const; // against how often they are to: 1 is due, nothing for who needs none
    // Without what stands in between.
    [[nodiscard]] float straight_volume() const { return carried() * m_brought * own_volume(); }
    [[nodiscard]] SoundPath::Ends ends() const;
    // Beside whatever the game does with the sound meanwhile; without any tries it only glances.
    void look(const SoundPath::Ends& from, u32 tries);
    // and what of it he hears is known.
    void hear();
    // Loud enough to be heard, and worth it.
    [[nodiscard]] bool wants_voice() const { return m_audible && !m_missed; }
    [[nodiscard]] SoundSelection::Claim claim();
    // It is not among those that are heard.
    void miss() { m_missed = m_missed || (short_one() && !held()); }
    // The voice begins, or begins anew, as playing `id`.
    [[nodiscard]] bool voice_begins() const { return !has_voice() || m_restart; }
    void begin_voice(u32 id, double now, float fade_in);
    void tell_voice(SoundRooms& rooms, const SoundAir& air);
    void tell_held() { voice.held = held(); }

    bool is_2D() override { return b2D; }
    void switch_to_2D() override;
    void switch_to_3D() override { b2D = false; }
    void set_position(const Fvector& pos) override;
    void set_frequency(float scale) override;
    void set_range(float min, float max) override;
    void set_volume(float vol) override;
    void set_priority(float p) override { priority_scale = p; }
    void set_size(float radius) override { m_size = _valid(radius) ? std::max(radius, 0.f) : -1.f; }
    void set_ai_hearing(float metres, float volume) override
    {
        p_source.max_ai_distance = _valid(metres) ? std::max(metres, 0.f) : 0.f;
        p_source.ai_volume = _valid(volume) ? std::max(volume, 0.f) : 0.f;
    }
    void set_time(float t) override;
    void stop(bool isDeffered) override;
    void set_ignore_time_factor(bool ignore) override { bIgnoringTimeFactor = ignore; }
    const CSound_params* get_params() override { return &p_source; }
    u32 play_time() override;
};
