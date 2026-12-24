// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Common/Noncopyable.hpp"
#include "xrCommon/xr_string.h"
#include "xrCommon/xr_vector.h"

#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>

#include <array>
#include <atomic>

#ifdef DEBUG
#define A_CHK(expr)                                             \
    do                                                          \
    {                                                           \
        alGetError();                                           \
        expr;                                                   \
        const ALenum err_ = alGetError();                       \
        VERIFY2(err_ == AL_NO_ERROR, (pcstr)alGetString(err_)); \
    } while (false)
#else
#define A_CHK(expr) \
    do              \
    {               \
        expr;       \
    } while (false)
#endif

// The output of the sound engine: a device of the system and the context the sources live in. It survives what
// happens to the device - unplugged, back again, another one made the system's - and takes a change of its settings
// while it plays; the system takes its time over either. Offline there is no device: the mixer is asked for its samples
// (docs/dead-air/SOUND.md). Once open, of the mixer's thread alone.
class SoundDevice final : Noncopyable
{
public:
    // What the player hears with: `Auto` asks the system whether the device is a pair of headphones.
    enum class Headphones : u32
    {
        Auto,
        On,
        Off,
    };

    static constexpr ALCint MONO_SOURCES = 272;
    static constexpr ALCint STEREO_SOURCES = 16;
    static constexpr ALCint SENDS = 2;

    // The names of the devices of the system, in UTF-8.
    [[nodiscard]] static xr_vector<xr_string> names();
    // The device the system plays on, "" when it names none.
    [[nodiscard]] static xr_string system_name();

    ~SoundDevice() { close(); }

    // An empty name is the device the system plays on, whichever that is at the moment. A device that cannot be opened
    // is stood in for by the system's until it is back.
    bool open(pcstr name, Headphones headphones);
    // `channels`: ALC_STEREO_SOFT, ALC_QUAD_SOFT, ALC_5POINT1_SOFT, ALC_7POINT1_SOFT...
    bool open_offline(u32 rate, ALCenum channels, Headphones headphones);
    void close();

    [[nodiscard]] bool is_open() const { return m_context; }
    [[nodiscard]] bool is_offline() const { return m_render; }
    // The output goes into the ears, as the system says or the player: the library plays through a head (HRTF).
    [[nodiscard]] bool on_headphones() const { return m_on_headphones; }

    // Once a tick; `now` in seconds.
    void update(double now);
    // Another device or other settings of it take over.
    void choose(pcstr name, Headphones headphones);
    // The names of the devices, once after a new one has come.
    [[nodiscard]] bool take_names(xr_vector<xr_string>& names);

    // Offline: the next `frames` of the mix, interleaved.
    void render(float* samples, u32 frames);

    // Between the two, changes of sources and the listener wait and are heard together.
    void begin_changes() const { m_defer(); }
    void end_changes() const { m_process(); }

    // How much the device has played, in nanoseconds.
    [[nodiscard]] ALint64SOFT clock() const;
    // At a time of that clock, to the sample.
    void play_at(ALuint source, ALint64SOFT time) const { m_play_at(source, time); }
    // When the `seconds` of the queue of a source that plays will have been heard, by that clock.
    [[nodiscard]] ALint64SOFT end_of(ALuint source, double seconds) const;
    // How many seconds of them are still to be heard, those among them that are on their way out of the device.
    [[nodiscard]] double until_heard(ALuint source, double seconds) const;

private:
    using Attributes = std::array<ALCint, 24>;

    ALCdevice* m_device{};
    ALCcontext* m_context{};

    xr_string m_name; // empty: what the system plays on
    Headphones m_headphones{};
    u32 m_offline_rate{};
    ALCenum m_offline_channels{};

    LPALDEFERUPDATESSOFT m_defer{};
    LPALPROCESSUPDATESSOFT m_process{};
    LPALCREOPENDEVICESOFT m_reopen{};
    LPALCRENDERSAMPLESSOFT m_render{};
    LPALCEVENTCALLBACKSOFT m_event_callback{};
    LPALCGETINTEGER64VSOFT m_get_clock{};
    LPALSOURCEPLAYATTIMESOFT m_play_at{};
    LPALGETSOURCEDVSOFT m_get_offset{};

    std::atomic_bool m_default_changed{}, m_device_added{}; // raised on a thread of the system
    bool m_reports_loss{}, m_lost{}, m_substitute{};
    bool m_on_headphones{};
    double m_next_check{};
    xr_vector<xr_string> m_names;
    bool m_names_changed{};

    [[nodiscard]] Attributes attributes() const;
    bool open_context();
    void watch();
    void follow(bool lost);
    bool reopen(pcstr name, pcstr what);
    void look_at_output();
};
