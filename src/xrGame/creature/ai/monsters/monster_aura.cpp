#include "StdAfx.h"
#include "creature/ai/monsters/monster_aura.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "player/Actor.h"
#include "item/ActorEffector.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "object/IPlayer.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\aura.ltx
struct AuraSigns
{
    Fvector2 detector_period; // seconds
    float far_from, far_quickened, shown_from;

    void Read(const Tuning::Section& in)
    {
        in(detector_period, "detector_period");
        in(far_from, "far_from");
        in(far_quickened, "far_quickened");
        in(shown_from, "shown_from");
    }
};
const Tuning::Table<AuraSigns> g_aura_signs{"engine_aura"};
} // namespace

namespace detail::monster_aura
{
constexpr pcstr s_pp_effector_name_string = "_pp_effector_name";
constexpr pcstr s_pp_highest_at_string = "_pp_highest_at";
constexpr pcstr s_linear_factor_string = "_linear_factor";
constexpr pcstr s_quadratic_factor_string = "_quadratic_factor";
constexpr pcstr s_max_power_string = "_max_power";
constexpr pcstr s_max_distance_string = "_max_distance";
constexpr pcstr s_sound_string = "_sound";
constexpr pcstr s_detect_sound_string = "_detect_sound";
constexpr pcstr s_enable_for_dead_string = "_enable_for_dead";
} // namespace detail::monster_aura

monster_aura::monster_aura(CBaseMonster* const object, pcstr const name)
    : m_object(object), m_linear_factor(0), m_quadratic_factor(0),
      m_max_power(0), m_max_distance(0), m_pp_highest_at(0),
      m_pp_effector_name(nullptr), m_pp_index(0)
{
    xr_strcpy(m_name, sizeof(m_name), name);
    m_detect_snd_time = 0.0f;
    m_enabled = false;
    m_enable_for_dead = false;
}

monster_aura::~monster_aura() { remove_pp_effector(); }
float monster_aura::override_if_debug([[maybe_unused]] pcstr var_name, float const value) const
{
    return value;
}

float monster_aura::calculate() const
{
    float const distance = m_object->Position().distance_to(Actor()->Position());

    float const epsilon = 0.0001f;

    using namespace ::detail::monster_aura;
    float linear_factor = override_if_debug(s_linear_factor_string, m_linear_factor);
    float quadratic_factor = override_if_debug(s_quadratic_factor_string, m_quadratic_factor);
    float max_power = override_if_debug(s_max_power_string, m_max_power);
    float max_distance = override_if_debug(s_max_distance_string, m_max_distance);

    if (distance > max_distance)
    {
        return 0;
    }

    if (distance < epsilon)
    {
        return (linear_factor > epsilon) || (quadratic_factor > epsilon) ? max_power : 0;
    }

    // What the sections call the quadratic factor is power that does not fall with the distance.
    float const power = linear_factor / distance + quadratic_factor;

    return (power < max_power) ? power : max_power;
}

void monster_aura::load_from_ini(CInifile const* ini, pcstr const section, bool enable_for_dead_default)
{
    using namespace ::detail::monster_aura;
    string256 key;
    const auto read = [&]<typename T>(pcstr const name, T const otherwise) {
        return ini->read_if_exists<T>(section, strconcat(key, m_name, name), otherwise);
    };

    m_pp_effector_name = read(s_pp_effector_name_string, pcstr(nullptr));
    m_pp_highest_at = read(s_pp_highest_at_string, 1.f);
    m_linear_factor = read(s_linear_factor_string, 0.f);
    m_quadratic_factor = read(s_quadratic_factor_string, 0.f);
    m_max_power = read(s_max_power_string, 0.f);
    m_max_distance = read(s_max_distance_string, 0.f);
    m_enable_for_dead = read(s_enable_for_dead_string, enable_for_dead_default);
    pcstr const sound_name = read(s_sound_string, pcstr(nullptr));
    pcstr const detect_sound_name = read(s_detect_sound_string, pcstr(nullptr));

    if (sound_name)
        m_sound.create(sound_name, st_Effect, sg_SourceType);

    if (detect_sound_name)
        m_detect_sound.create(detect_sound_name, st_Effect, sg_SourceType);

    if (m_pp_effector_name || m_max_power || m_max_distance || sound_name || detect_sound_name)
        m_enabled = true;
}

bool monster_aura::check_work_condition() const
{
    if (!m_enable_for_dead && !m_object->g_Alive())
        return false;

    return m_enabled && Actor() && Actor()->g_Alive();
}

void monster_aura::remove_pp_effector()
{
    if (m_pp_index != 0 && Actor())
    {
        RemoveEffector(the_player()->Cameras(), m_pp_index);
        m_pp_index = 0;

        m_sound.stop();
        m_detect_sound.stop();
    }
}

float monster_aura::get_post_process_factor() const
{
    using namespace ::detail::monster_aura;
    [[maybe_unused]] float pp_highest_at = override_if_debug(s_pp_highest_at_string, m_pp_highest_at);
    VERIFY(pp_highest_at != 0.f);

    float factor = calculate() / m_pp_highest_at;
    clamp(factor, 0.f, 1.f);
    return factor;
}

void monster_aura::play_detector_sound()
{
    if (!check_work_condition())
        return;

    float distance = m_object->Position().distance_to(Actor()->Position());
    if (distance < m_max_distance)
    {
        const AuraSigns& signs = *g_aura_signs;
        const Fvector2& period = signs.detector_period;
        float power = get_post_process_factor();
        float freq = (distance / m_max_distance) * (m_max_power / (power ? power : 1.0f));
        if (distance > signs.far_from * m_max_distance)
            freq *= signs.far_quickened;
        float cur_period = period.x + (period.y - period.x) * freq;

        if (m_detect_snd_time > cur_period)
        {
            m_detect_sound.play_at_pos(Actor(), Fvector().set(0.f, 1.f, 0.f), sm_2D);
            m_detect_snd_time = 0.0f;
        }
        else
            m_detect_snd_time += Device.fTimeDelta;
    }
}

void monster_aura::on_monster_death()
{
    m_sound.stop();
    m_detect_sound.stop();
}

void monster_aura::update_schedule()
{
    if (!check_work_condition())
    {
        remove_pp_effector();
        return;
    }

    float const pp_factor = get_post_process_factor();

    if (!m_sound._feedback())
    {
        m_sound.play_at_pos(Actor(), Fvector().set(0.f, 1.f, 0.f), sm_Looped | sm_2D);
    }

    if (m_sound._feedback())
    {
        m_sound.set_volume(pp_factor);
    }

    if (!m_pp_effector_name)
    {
        return;
    }

    if (pp_factor > g_aura_signs->shown_from)
    {
        if (!m_pp_index)
        {
            m_pp_index = Actor()->Cameras().RequestPPEffectorId();
            AddEffector(the_player()->Cameras(), m_pp_index, m_pp_effector_name, MakeDelegate<&monster_aura::get_post_process_factor>(this));
        }
    }
    else if (m_pp_index != 0)
    {
        RemoveEffector(the_player()->Cameras(), m_pp_index);
        m_pp_index = 0;
    }
}
