#pragma once

#include "xrCore/xr_types.h"
#include "Include/xrAPI/xrAPI.h"
#include "Common/world/ObjectHandle.h"
#include "xrCore/_flags.h"
#include "xrCore/xr_resource.h"
#include "xrCore/_vector3d.h"
#include "xrCore/_obb.h"
#include "xrCore/xr_token.h"
#include "xrCommon/xr_vector.h" // DEFINE_VECTOR
#include "xrCommon/xr_string.h"
#include "xrCommon/xr_smart_pointers.h"
#include "VolumeHold.h"

#include <array>
#include <atomic>
#include <memory>
#include <span>

constexpr pcstr SNDENV_FILENAME = "sEnvironment.xr";

// refs
class IGameObject;
struct CSound;
struct resptrcode_sound;
class ISoundScene;
class CSound_params;
class CSound_source;
class CSound_emitter;
class SoundEnvironment_LIB; // editor only ref
class CSound_stats_ext;
struct xr_token;
class IReader;
class CInifile;
class SoundFeed;
class SoundMixTable;
class SoundRules;
template <class T>
struct _vector2;
using Fvector2 = _vector2<float>;
struct Fbox3;
using Fbox = Fbox3;

namespace xray::devices
{
struct Listed;
class SoundOutputs;
} // namespace xray::devices

extern float psSoundVEffects;
extern float psSoundVFactor;
extern float psSoundVMusic;
// What the scripts of the running game have left of the two.
extern HeldVolume psSoundHeldEffects, psSoundHeldMusic;
// What a shock leaves of the effects where the mix has no state for it.
extern float psSoundVShock;
// The music of the main menu, of the menu over a game and of the loading screens.
extern float psSoundVMenu;
// Of what belongs to the effects, beside their own volume: voices, ambience, the interface and the radio.
extern float psSoundVVoices, psSoundVAmbience, psSoundVInterface, psSoundVRadio;
// How far apart the loudest and the quietest may be: 0 as the output is, 1 headphones, 2 speakers, 3 night.
extern u32 psSoundRange;

// The music of the menu and of the loading screens. It belongs to no scene: it plays on while a level loads and the
// game's frames stand still.
struct SoundMusicTrack
{
    // Relative to sounds\, no extension. A track may be two sounds of one channel, <name>_l and <name>_r.
    xr_string name;
    float weight{ 1.f };
    float volume{ 1.f };
};
struct SoundMusicList
{
    xr_vector<SoundMusicTrack> tracks;
    xr_string order_key; // names the list where its place is kept across runs of the game (XMS::NextInOrder)
    bool next_track{};   // a track that ends gives way to another of the list, else it starts again
    bool in_order{};     // plays as written instead of shuffled
};

// The streamer mode (snd_streamer_mode): while it is on, a copyrighted sound does not start, or the sound named to play
// in its place starts instead. A sound is copyrighted when its description (a module's .sndasset) says so, else when
// the game's list (configs\dead_air_x64_sound_rights.ltx, [copyrighted]) names it. Contract: docs/dead-air/MODDING.md,
// "Streamer mode".
extern int psSoundStreamerMode;
// Reads the game's list once, on the main thread before the sound engine starts: through the config reader, so a
// module's #file patch of it counts.
void snd_rights_read();
// By a sound's name: its path under sounds without the extension, case and slashes not mattering.
bool snd_copyrighted(pcstr name);
// What plays in its place while the mode is on: a sound that exists and is not copyrighted itself; "" for none.
xr_string snd_replacement(pcstr name);

extern float psSoundOcclusionScale;
// The room the geometry forms around the listener where no zone is authored (0 off, 2 logs the probes), and the highs
// a fully occluded sound loses on top of the stock gain (mB at 5 kHz).
extern int psSoundGeomReverb;
extern float psSoundOcclusionHF;
extern float psSoundTimeFactor; //--#SM+#--
extern Flags32 psSoundFlags;
extern int psSoundTargets;
extern int psSoundCacheSizeMB; // for the decoded short sounds
// Which of CSoundManager::GetDevicesList, and whether it is a pair of headphones: 0 as the system says, 1 yes, 2 no.
extern u32 snd_device_id;
extern u32 psSoundHeadphones;
// Both ears hear everything.
extern u32 psSoundMono;

extern ISoundScene* DefaultSoundScene;

// Flags
enum : u32
{
    ss_EFX = 1ul << 2ul, //!< Use efx
};

enum : u32
{
    sg_Undefined = 0,
    sg_SourceType = u32(-1),
};

enum : u32
{
    sm_Looped = 1ul << 0ul, //!< Looped
    sm_2D = 1ul << 1ul, //!< 2D mode
    sm_IgnoreTimeFactor = 1ul << 2ul,
    sm_OpenAir = 1ul << 3ul, //!< Is all over the open air there (rain, wind): comes in where that side is open
    sm_Point = 1ul << 4ul,   //!< Two channels come from the one place the sound is at
};

enum esound_type : u32
{
    st_Effect = 0,
    st_Music = 1,
};

/// definition (Sound Source)
class XR_NOVTABLE CSound_source
{
public:
    virtual ~CSound_source() = 0;
    [[nodiscard]] virtual float length_sec() const = 0;
    [[nodiscard]] virtual u32 game_type() const = 0;
    [[nodiscard]] virtual pcstr file_name() const = 0;
    [[nodiscard]] virtual u16 channels_num() const = 0;
};

inline CSound_source::~CSound_source() = default;

/// definition (Sound Params)
class CSound_params
{
public:
    Fvector position;
    float base_volume;
    float volume;
    float freq;
    float min_distance;
    float max_distance;
    float max_ai_distance;
    float ai_volume{ -1.f }; // how loud it is to the creatures; below zero as loud as to the player

    [[nodiscard]] float heard_volume() const { return ai_volume >= 0.f ? ai_volume : volume; }
};

/// definition (Sound Interface)
class XR_NOVTABLE CSound_emitter
{
public:
    virtual ~CSound_emitter() = 0;

    virtual bool is_2D() = 0;
    virtual void switch_to_2D() = 0;
    virtual void switch_to_3D() = 0;
    virtual void set_position(const Fvector& pos) = 0;
    virtual void set_frequency(float freq) = 0;
    virtual void set_range(float min, float max) = 0;
    virtual void set_volume(float vol) = 0;
    virtual void set_priority(float vol) = 0;
    // The radius of what it comes from, in metres: a fire, an engine, a river are no points.
    virtual void set_size(float radius) = 0;
    // How far the creatures hear it and how loud, whatever its volume is. Until then its file and its volume say that.
    virtual void set_ai_hearing(float metres, float volume) = 0;
    virtual void set_time(float t) = 0; //--#SM+#--
    virtual void stop(bool isDeffered) = 0;
    virtual void set_ignore_time_factor(bool ignore) = 0;
    virtual const CSound_params* get_params() = 0;
    virtual u32 play_time() = 0;
};

inline CSound_emitter::~CSound_emitter() = default;

class CSound_stats
{
public:
    // The last update of the engine.
    u32 _rendered{};
    u32 _simulated{};
    u32 _events{};
    u32 _looks{}; // for the ways of sounds round what stands between
    u32 _rays{};  // of the rooms, the ways through them and the open air
    float _update{}, _update_longest{}; // milliseconds; the longest of the last second

    // The mixer.
    u32 _leaving{}; // voices that fade out after their sounds are over
    u32 _streams{};
    u32 _dry{}; // streams that ran out of samples, since the start
    u32 _cut{}; // voices taken before they had faded, since the start
    float _mixer{}, _mixer_longest{};
    u32 _decoded{}; // sounds that are kept, how often one was there when it played and how often not
    u64 _decoded_bytes{};
    u32 _hits{}, _misses{};

    // The mix.
    struct Bus
    {
        pcstr name{}; // none after the last one
        float loudness{}; // LUFS
        float ducked{};   // decibels it steps back by
    };
    std::array<Bus, 32> _buses{};
    struct State
    {
        pcstr name{}; // none after the last one
        float share{};
    };
    std::array<State, 16> _states{};
    float _held_back{}; // decibels, by the ceiling
};

using ref_sound = resptr_core<CSound, resptrcode_sound>;

/// definition (Sound Callback)
using sound_event = void (const ref_sound& S, float range);

namespace CDB
{
    class MODEL;
}

// What stands in the way of sounds and moves: a door, a car. A sound out of it or to someone in it does not meet it.
struct SoundObstacle
{
    Fobb box;
    u32 thing{};    // the same whenever this one is told of, and nobody else's
    u16 material{}; // of GMLib
};

// A piece of a recording, in seconds; one without a length goes to its end.
struct SoundPart
{
    float from{}, length{};
};

class XR_NOVTABLE ISoundScene
{
protected:
    friend struct resptrcode_sound;

public:
    virtual ~ISoundScene() = 0;

    virtual void play(ref_sound& S, IGameObject* O, u32 flags = 0, float delay = 0.f) = 0;
    virtual void play_at_pos(ref_sound& S, IGameObject* O, const Fvector& pos, u32 flags = 0, float delay = 0.f) = 0;
    // `volume` is how loud the sound is, for the listener and for who hears it; `gain` is the listener's alone.
    virtual void play_no_feedback(ref_sound& S, IGameObject* O, u32 flags = 0, float delay = 0.f, Fvector* pos = nullptr,
        float* vol = nullptr, float* freq = nullptr, Fvector2* range = nullptr, float gain = 1.f,
        const SoundPart& part = {}) = 0;

    virtual void stop_emitters() const = 0;

    virtual void set_handler(sound_event* E) = 0;
    virtual void set_geometry_env(IReader* I) = 0;
    virtual void set_geometry_som(IReader* I) = 0;
    virtual void set_geometry_occ(CDB::MODEL* M, const Fbox& aabb) = 0;
    // Those within `reach` metres of a place near the listener, all of them every time. What comes into reach or goes out
    // of it as he walks has not moved.
    virtual void set_obstacles(std::span<const SoundObstacle> obstacles, const Fvector& around, float reach) = 0;
    // How much of the sky there is over a place: 0 under a roof and on a level without one, 1 in a field.
    [[nodiscard]] virtual float open_sky(const Fvector& at) const = 0;

    virtual float get_occlusion_to(const Fvector& hear_pt, const Fvector& snd_pt) = 0;
};

inline ISoundScene::~ISoundScene() = default;

// What is over the listener within some 40 metres, for what falls on it: 0 is the open sky, 1 a roof from side to side.
struct SoundRoof
{
    float cover{};
    float height{};  // metres over his head
    float through{}; // the energy of the middle tones all that is over him lets in, 0 to 1
};

/// definition (Sound Manager Interface)
// Whose a sound is, for a sound engine that knows no objects: it keeps the handle of one and asks whether the object
// is there still. The sound of an object that is gone is nobody's. Asked from any thread.
struct SoundOwners
{
    ObjectHandle (*handle)(const IGameObject*){};
    bool (*there)(ObjectHandle){};
};

// The states of the mix the game itself goes into, where the table has them.
namespace SoundStates
{
constexpr pcstr STUNNED = "stunned", PSI = "psi", PAUSE = "pause", TALK = "talk", BREATH = "breath";
}

class XR_NOVTABLE ISoundManager
{
protected:
    friend struct CSound;
    friend struct resptrcode_sound;

    virtual CSound* create(pcstr fName, esound_type sound_type, u32 game_type) = 0;
    virtual void destroy(CSound& S) = 0;

    virtual void attach_tail(CSound& S, pcstr fName) = 0;

    // The place of a bus in the table of the mix, and of a rule in the table of the rules.
    [[nodiscard]] virtual u8 bus(pcstr name) const = 0;
    [[nodiscard]] virtual u8 rule(pcstr name) const = 0;
    [[nodiscard]] virtual pcstr layers(const CSound& S) const = 0;

public:
    virtual ~ISoundManager() = default;

    // From any thread: whether there is a sound of that name, or one that stands in for it.
    [[nodiscard]] virtual bool exists(pcstr name) const = 0;
    // From any thread: those there are of `name` itself and of `name` with a number after it, from 0 up to `count`, in
    // this order.
    [[nodiscard]] virtual xr_vector<xr_string> series(pcstr name, u32 count) const = 0;
    // From any thread: the sound of that name will be created in a moment, what there is to know of it is read now. The
    // path of its file; nullptr when nothing will play.
    virtual pcstr prepare(pcstr name) = 0;

    // Before anything plays. Without them every sound is nobody's.
    virtual void set_owners(const SoundOwners& owners) = 0;

    virtual ISoundScene* create_scene() = 0;
    virtual void destroy_scene(ISoundScene*&) = 0;

    virtual void _restart() = 0;

    virtual void stop_emitters() = 0;
    // Somebody has taken hold of the sounds or has let go of them (pauseMngr).
    virtual void follow_pauses() = 0;

    // Of everything but the music.
    virtual void set_master_volume(float f = 1.f) = 0;

    // The states of the mix, from any thread (docs/dead-air/SOUND.md, "The states"). Whether the table has one of that
    // name: without it the game does what it did before there were any.
    [[nodiscard]] virtual bool has_state(pcstr state) const = 0;
    // How much of the state its owner wants from now on, 0 to 1; nothing is not to want it any more. The most any owner
    // wants counts, and it comes and goes over the seconds the table gives it.
    virtual void set_state(pcstr state, pcstr owner, float share) = 0;
    [[nodiscard]] virtual float state(pcstr state) const = 0;
    // Nobody wants any, and whatever the scripts have turned down is let go.
    virtual void drop_states() = 0;
    // Degrees Celsius and the share of the water the air could hold: how fast sound goes in it, and what is left of it
    // far away; and the wind over open country in metres a second, SoundWindData::height over the ground: what comes
    // with it carries farther than what comes against it.
    virtual void set_air(float temperature, float humidity, const Fvector& wind) = 0;

    // One list plays at a time, for whoever asked last. The list that plays already goes on where it is; another one
    // takes over, and an empty one is silence.
    virtual void play_music(const void* owner, const SoundMusicList& list) = 0;
    // The owner wants no music any more: whoever asked before and still wants theirs has it back, else it fades out.
    virtual void stop_music(const void* owner) = 0;
    // What plays or is just fading out goes on, for the new owner. Silence stays silence.
    virtual void keep_music(const void* owner) = 0;

    // From any thread: the sound of a film whose samples somebody else decodes (SoundFeed.h). It is heard as the music is,
    // from no place in the world, until it is told to leave. None without a device, or while enough films are heard.
    [[nodiscard]] virtual std::shared_ptr<SoundFeed> play_film(u32 rate, u32 channels, u32 speakers) = 0;

    // Once a frame on the main thread: where the player listens from.
    virtual void listen(const Fvector& P, const Fvector& D, const Fvector& N) = 0;
    // Once a frame on any thread: everything that plays moves on, and the mixer is told.
    virtual void update() = 0;
    virtual void statistic(CSound_stats* s0, CSound_stats_ext* s1) = 0;

    virtual const Fvector& listener_position() = 0;
    // On the thread of the frame's sound or between two of them.
    virtual const SoundRoof& roof() const = 0;
};

// The sound without a device: the mixer is asked for its samples (docs/dead-air/SOUND.md).
struct SoundOffline
{
    u32 rate{ 48000 };
    u32 speakers{ 2 }; // 0 headphones, 2, 4, 6 (5.1) or 8 (7.1)
};

class CSoundManager
{
    // The names the menu shows, ended by an empty one, and what the system calls them. The first is whatever the system
    // plays on, without a name.
    xr_vector<xr_token> soundDevices;
    xr_vector<xr_string> soundDeviceNames;
    std::atomic_bool soundDevicesListed{};
    // Knows of them from the system; without it there is no sound. The version of its list the names are of.
    xr_unique_ptr<xray::devices::SoundOutputs> outputs;
    u32 outputsVersion{};
    // The menu's name of the device the player has chosen, while the computer lacks it.
    xr_string awaitedDevice;

    SoundEnvironment_LIB* soundEnvironment{};
    xr_unique_ptr<SoundMixTable> mix;
    xr_unique_ptr<SoundRules> rules;

    void AddDevice(const xr_string& menuName, const xr_string& name);

public:
    CSoundManager();
    ~CSoundManager();

    // The tables of the mix and of the rules: the game's own (configs\dead_air_x64_sound_mix.ltx and
    // dead_air_x64_sound_rules.ltx), or others. Once, before the sound starts, on the thread that reads the configs.
    // Without them everything is on the effects or the music and as it was recorded.
    void ReadTables();
    void ReadTables(const CInifile& mixing, const CInifile& kinds);
    [[nodiscard]] const SoundMixTable& Mix() const { return *mix; }
    [[nodiscard]] const SoundRules& Rules() const { return *rules; }

    void CreateDevicesList();
    // Waits until there is one: it is made while the game starts.
    const xr_vector<xr_token>& GetDevicesList() const;
    // By the menu's name. Before the sound starts, a device the computer lacks is remembered and takes over when it
    // comes.
    bool ChooseDevice(pcstr menuName);
    [[nodiscard]] pcstr GetAwaitedDevice() const { return awaitedDevice.c_str(); }
    [[nodiscard]] pcstr DeviceName(u32 id) const;
    // Once a frame: the menu learns of the ones that have come.
    void UpdateDevices();
    [[nodiscard]] xray::devices::SoundOutputs& Outputs() const { return *outputs; }
    // All there are and the one that plays, for whoever asks what is attached.
    void TellDevices(xr_vector<xray::devices::Listed>& devices) const;

    void Create();
    void CreateOffline(const SoundOffline& output);
    // For a tool: on the system's device, with nothing of the game's.
    void CreateAloud();
    void Destroy();

    // Offline: the sound engine's next frame, `seconds` after the last, and the next of the mix.
    void StepOffline(const Fvector& position, const Fvector& ahead, const Fvector& up, float seconds);
    void MixOffline(float* samples, u32 frames);

    [[nodiscard]]
    bool IsSoundEnabled() const;
    // Of the sounds that are kept decoded.
    [[nodiscard]]
    u64 GetDecodedBytes() const;

    void env_load();
    void env_unload();
    SoundEnvironment_LIB* get_env_library() const;
};

class CSound_UserDataVisitor;

class CSound_UserData : public xr_resource
{
public:
    ~CSound_UserData() override = default;
    virtual void accept(CSound_UserDataVisitor*) = 0;
    virtual void invalidate() = 0;
};

using CSound_UserDataPtr = resptr_core<CSound_UserData, resptr_base<CSound_UserData>>;

struct CSound final : public xr_resource
{
public:
    CSound_source* handle{}; //!< Pointer to wave-source interface
    CSound_emitter* feedback{}; //!< Pointer to emitter, automatically clears on emitter-stop

    esound_type s_type{ st_Effect };
    int g_type{}; //!< Sound type, usually for AI
    // The rule and the bus whoever plays it has given it; without a word of his its name and type tell. What is said of
    // the very sound is said for every use of it.
    u8 rule{ u8(-1) }, bus{ u8(-1) };

    ObjectHandle g_object; //!< Game object that emits ref_sound
    CSound_UserDataPtr g_userdata{};

    // What plays after it, one after another, as a part of it.
    std::array<CSound_source*, 2> tails{};

    // While the streamer mode plays a replacement in this sound's place: what the sound is itself, given back when
    // the replacement stops.
    CSound_source* own_handle{};

    [[nodiscard]] float length_sec() const
    {
        float seconds = handle->length_sec();
        if (!own_handle)
            for (const CSound_source* tail : tails)
                seconds += tail ? tail->length_sec() : 0.f;
        return seconds;
    }

    CSound(CSound_source* src) : handle(src) { VERIFY(src); }
    ~CSound() override { GEnv.Sound->destroy(*this); }
};

/*! \class ref_sound
\brief Sound source + control

The main class representing source/emitter interface
This class in fact just hides internals and redirect calls to
specific sub-systems
*/
struct resptrcode_sound : public resptr_base<CSound>
{
    [[nodiscard]]
    ICF CSound_source*     _handle()     const { return p_ ? p_->handle   : nullptr; }

    [[nodiscard]]
    ICF CSound_emitter*    _feedback()   const { return p_ ? p_->feedback : nullptr; }

    [[nodiscard]]
    ICF int                _g_type()     const { VERIFY(p_); return p_ ? p_->g_type : 0; }

    [[nodiscard]]
    ICF esound_type        _sound_type() const { VERIFY(p_); return p_ ? p_->s_type : st_Effect; }

    [[nodiscard]]
    ICF CSound_UserDataPtr _g_userdata() const { VERIFY(p_); return p_ ? p_->g_userdata : nullptr; }

    ICF bool create(pcstr name, esound_type sound_type, u32 game_type)
    {
        if (auto* feedback = _feedback())
            feedback->stop(false);
        // Without a sound engine, as in a test of windows, every sound is silent.
        _set(GEnv.Sound ? GEnv.Sound->create(name, sound_type, game_type) : nullptr);
        return _get();
    }

    ICF void destroy()
    {
        if (auto* feedback = _feedback())
            feedback->stop(false);
        _set(nullptr);
    }

    ICF void attach_tail(pcstr name) const
    {
        if (!p_)
            return;
        GEnv.Sound->attach_tail(*p_, name);
    }

    void clone(const ref_sound& from, esound_type sound_type, u32 game_type)
    {
        if (!from._get())
            return;
        if (auto* feedback = _feedback())
            feedback->stop(false);
        // a copy of the sound itself, not of a replacement playing in its place
        _set(xr_new<CSound>(from->own_handle ? from->own_handle : from->handle));
        p_->tails = from->tails;
        p_->g_type = (game_type == sg_SourceType) ? p_->handle->game_type() : game_type;
        p_->s_type = sound_type;
        p_->rule = from->rule;
        p_->bus = from->bus;
    }

    // By the rule's name in the table of the rules: what kind of a sound it is here. From the next playing on. False when
    // there is no such rule.
    bool set_rule(pcstr name) const
    {
        if (p_)
            p_->rule = GEnv.Sound->rule(name);
        return p_ && p_->rule != u8(-1);
    }

    // What its rule has it heard with: a section of the game's layers (configs\dead_air_x64_sounds.ltx), "" for none.
    [[nodiscard]] pcstr layers() const { return p_ ? GEnv.Sound->layers(*p_) : ""; }

    // By the bus's name in the table of the mix; from the next playing on. False when there is no such bus.
    bool set_bus(pcstr name) const
    {
        if (p_)
            p_->bus = GEnv.Sound->bus(name);
        return p_ && p_->bus != u8(-1);
    }

    ICF void play(IGameObject* O, u32 flags = 0, float delay = 0.f)
    {
        if (!p_ || !DefaultSoundScene)
            return;
        DefaultSoundScene->play(static_cast<ref_sound&>(*this), O, flags, delay);
    }

    ICF void play_at_pos(IGameObject* O, const Fvector& pos, u32 flags = 0, float delay = 0.f)
    {
        if (!p_ || !DefaultSoundScene)
            return;
        DefaultSoundScene->play_at_pos(static_cast<ref_sound&>(*this), O, pos, flags, delay);
    }

    ICF void play_no_feedback(IGameObject* O, u32 flags = 0, float delay = 0.f, Fvector* pos = nullptr,
        float* vol = nullptr, float* freq = nullptr, Fvector2* range = nullptr, float gain = 1.f,
        const SoundPart& part = {})
    {
        if (!p_ || !DefaultSoundScene)
            return;
        DefaultSoundScene->play_no_feedback(static_cast<ref_sound&>(*this), O, flags, delay, pos, vol, freq, range, gain, part);
    }

    ICF void stop()                           const { if (_feedback()) _feedback()->stop(false); }
    ICF void stop_deferred()                  const { if (_feedback()) _feedback()->stop(true ); }

    ICF void set_position(const Fvector& pos) const { if (_feedback()) _feedback()->set_position(pos); }
    ICF void set_frequency(float freq)        const { if (_feedback()) _feedback()->set_frequency(freq); }
    ICF void set_range(float min, float max)  const { if (_feedback()) _feedback()->set_range(min, max); }
    ICF void set_size(float radius)           const { if (_feedback()) _feedback()->set_size(radius); }
    ICF void set_volume(float vol)            const { if (_feedback()) _feedback()->set_volume(vol); }
    ICF void set_priority(float p)            const { if (_feedback()) _feedback()->set_priority(p); }
    ICF void set_time(float t)                const { if (_feedback()) _feedback()->set_time(t); }; //--#SM+#--

    [[nodiscard]]
    ICF const CSound_params* get_params() const
    {
        return _feedback() ? _feedback()->get_params() : nullptr;
    }

    ICF void set_params(CSound_params* p) const
    {
        if (CSound_emitter* const feedback = _feedback())
        {
            feedback->set_position(p->position);
            feedback->set_frequency(p->freq);
            feedback->set_range(p->min_distance, p->max_distance);
            feedback->set_volume(p->volume);
        }
    }

    [[nodiscard]]
    ICF float get_length_sec() const { return p_ ? p_->length_sec() : 0.0f; }
};

class CSound_stats_ext
{
public:
    struct SItem
    {
        shared_str name;
        CSound_params params;
        float volume;
        esound_type type;
        u32 game_type;
        ObjectHandle game_object;

        bool _3D;
        bool _rendered;
    };

    using item_vec = xr_vector<SItem>;
    item_vec items;

    void clear() { items.clear(); }
    void append(const SItem& itm) { items.push_back(itm); }
};
