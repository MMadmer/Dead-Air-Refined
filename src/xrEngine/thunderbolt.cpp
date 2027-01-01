#include "stdafx.h"

#include "Accessibility.h"
#include "Render.h"
#include "thunderbolt.h"
#include "da_snow_field.h"
#include "env/Weather.h"
#include "env/Wind.h"

#include "IGame_Persistent.h"
#include "LightAnimLibrary.h"

#include "IGame_Level.h"
#include "xrCDB/xr_area.h"
#include "xr_object.h"

#include "editor_helper.h"
#include "xrCore/Tuning.h"

namespace
{
struct StormLaw
{
    float farthest;
    float front_spread, sun_spread, wander;
    float first_spread, next_spread;
    Fvector2 heard;
    float blows_within, blast_radius, blast_strength;

    void Read(const Tuning::Section& in)
    {
        in(farthest, "farthest", 0.f, 1.f);
        in(front_spread, "front_spread");
        in(sun_spread, "sun_spread");
        in(wander, "wander");
        in(first_spread, "first_spread", 0.f, 1.f);
        in(next_spread, "next_spread", 0.f, 1.f);
        in(heard, "heard");
        in(blows_within, "blows_within");
        in(blast_radius, "blast_radius", 0.f);
        in(blast_strength, "blast_strength");
    }
};
const Tuning::Table<StormLaw> g_storm{"engine_storm"};
} // namespace

SThunderboltDesc::SThunderboltDesc(const CInifile& pIni, shared_str const& sect)
{
    m_GradientTop    = create_gradient("gradient_top", pIni, sect);
    m_GradientCenter = create_gradient("gradient_center", pIni, sect);

    name = sect;
    color_anim = LALib.FindItem(pIni.r_string(sect, "color_anim"));
    VERIFY(color_anim);

    // sound
    cpcstr sound = pIni.r_string(sect, "sound");
    if (sound && sound[0])
        snd.create(sound, st_Effect, sg_Undefined);
}

SThunderboltDesc::SFlare* SThunderboltDesc::create_gradient(pcstr gradient_name, const CInifile& config, shared_str const& sect)
{
    string64 temp;
    return xr_new<SFlare>(
        config.r_float(sect, strconcat(temp, gradient_name, "_opacity")),
        config.r_fvector2(sect, strconcat(temp, gradient_name, "_radius")),
        config.r_string(sect, strconcat(temp, gradient_name, "_shader")),
        config.r_string(sect, strconcat(temp, gradient_name, "_texture"))
    );
}

SThunderboltDesc::~SThunderboltDesc()
{
    snd.destroy();

    xr_delete(m_GradientTop);
    xr_delete(m_GradientCenter);
}

//----------------------------------------------------------------------------------------------
// collection
//----------------------------------------------------------------------------------------------
SThunderboltCollection::SThunderboltCollection(const shared_str& sect, CInifile const* pIni, CInifile const* thunderbolts)
{
    section = sect;
    const int tb_count = pIni->line_count(sect);
    palette.reserve(tb_count);
    for (int tb_idx = 0; tb_idx < tb_count; tb_idx++)
    {
        pcstr N, V;
        if (pIni->r_line(sect, tb_idx, &N, &V))
            palette.emplace_back(xr_new<SThunderboltDesc>(*thunderbolts, N));
    }
}

SThunderboltCollection::~SThunderboltCollection()
{
    for (auto& desc : palette)
        xr_delete(desc);
    palette.clear();
}

//----------------------------------------------------------------------------------------------
// thunderbolt effect
//----------------------------------------------------------------------------------------------
CEffect_Thunderbolt::CEffect_Thunderbolt()
{
    const auto load_config = [](pcstr path) -> CInifile*
    {
        string_path filePath;
        if (FS.exist(filePath, "$game_config$", path))
            return xr_new<CInifile>(filePath, true, true, false);
        return nullptr;
    };

    m_thunderbolt_collections_config = load_config("environment\\thunderbolt_collections.ltx");
    m_thunderbolts_config = load_config("environment\\thunderbolts.ltx");

    // Load all sections so weather editor can see all of them
    if (m_thunderbolt_collections_config && m_thunderbolts_config)
    {
        for (const auto& section : m_thunderbolt_collections_config->sections())
        {
            auto* result = xr_new<SThunderboltCollection>(section->Name, m_thunderbolt_collections_config, m_thunderbolts_config);
            collections.emplace_back(result);
        }
    }

    pcstr section = "environment";
    CInifile const* config = load_config("environment\\environment.ltx");

    if (!config)
    {
        section = "thunderbolt_common";
        config = pSettings;
    }

    // params
    if (!config->try_read(p_var_alt, section, "altitude"))
    {
        p_var_alt.x = config->r_float(section, "altitude");
        p_var_alt.y = p_var_alt.x;
    }
    p_var_alt.x = deg2rad(p_var_alt.x);
    p_var_alt.y = deg2rad(p_var_alt.y);
    p_min_dist = std::min(g_storm->farthest, config->r_float(section, "min_dist_factor"));
    p_tilt = deg2rad(config->r_float(section, "tilt"));
    p_second_prop = config->r_float(section, "second_propability");
    clamp(p_second_prop, 0.f, 1.f);
    p_sky_color = config->r_float(section, "sky_color");
    p_sun_color = config->r_float(section, "sun_color");
    p_fog_color = config->r_float(section, "fog_color");

    if (config != pSettings)
        xr_delete(const_cast<CInifile *>(config));
}

CEffect_Thunderbolt::~CEffect_Thunderbolt()
{
    for (auto& collection : collections)
        xr_delete(collection);
    collections.clear();

    CInifile::Destroy(m_thunderbolt_collections_config);
    m_thunderbolt_collections_config = nullptr;

    CInifile::Destroy(m_thunderbolts_config);
    m_thunderbolts_config = nullptr;
}

SThunderboltCollection* CEffect_Thunderbolt::AppendDef(const shared_str& sect)
{
    if (!sect || (0 == sect[0]))
        return nullptr;

    for (const auto& item : collections)
        if (item->section == sect)
            return item;

    const CInifile* collections_config;
    const CInifile* thunderbolts_config;

    if (m_thunderbolt_collections_config && m_thunderbolt_collections_config->section_exist(sect))
    {
        collections_config = m_thunderbolt_collections_config;
        thunderbolts_config = m_thunderbolts_config;
    }
    else if (pSettings->section_exist(sect))
    {
        collections_config = pSettings;
        thunderbolts_config = pSettings;
    }
    else
    {
        collections_config = m_thunderbolt_collections_config ? m_thunderbolt_collections_config : pSettings;
        thunderbolts_config = m_thunderbolts_config ? m_thunderbolts_config : pSettings;
    }

    auto* result = xr_new<SThunderboltCollection>(sect, collections_config, thunderbolts_config);
    return collections.emplace_back(result);
}

bool CEffect_Thunderbolt::RayPick(const Fvector& s, const Fvector& d, float& range)
{
    bool bRes = true;
    collide::rq_result RQ;
    IGameObject* E = g_pWorld->CurrentViewEntity();
    bRes = g_pWorld->ObjectSpace.RayPick(s, d, range, collide::rqtBoth, RQ, E);
    if (bRes)
        range = RQ.range;
    else
    {
        Fvector N = {0.f, -1.f, 0.f};
        Fvector P = {0.f, 0.f, 0.f};
        Fplane PL;
        PL.build(P, N);
        float dst = range;
        if (PL.intersectRayDist(s, d, dst) && (dst <= range))
        {
            range = dst;
            return true;
        }
        else
            return false;
    }
    return bRes;
}

void CEffect_Thunderbolt::Strike(const CEnvDescriptorMixer& weather, env::Wind& wind)
{
    SThunderboltDesc* bolt = weather.thunderbolt->GetRandomDesc(m_dice);
    if (!bolt)
        return;
    m_heading += m_dice.randFs(g_storm->wander);

    const env::WindFrame& air = wind.State();
    env::Storm storm;
    storm.eye = Device.vCameraPosition;
    storm.far_plane = weather.far_plane;
    storm.heading = m_heading;
    storm.altitude = p_var_alt;
    storm.near_share = p_min_dist;
    storm.far_share = g_storm->farthest;
    storm.tilt = p_tilt;
    storm.duration = weather.bolt_duration;
    storm.cloud_base = air.cloud_altitude;
    storm.cloud_thickness = air.cloud_thickness;

    m_bolt = bolt;
    m_discharge = env::RollDischarge(m_dice, storm, *bolt->color_anim, &RayPick);
    m_age = 0.f;
    ++m_number;
    float heading, altitude;
    m_discharge.direction.getHP(heading, altitude);
    Msg("* [lightning] bolt: hidden=%d life=%.2f strokes=%u az=%.0f el=%.0f", m_discharge.hidden ? 1 : 0, m_discharge.life,
        m_discharge.stroke_count, rad2deg(fmodf(heading + PI_MUL_2, PI_MUL_2)), rad2deg(altitude));

    for (u32 i = 0; i < m_discharge.thunder_count; ++i)
    {
        env::Discharge::Rumble& piece = m_discharge.thunder[i];
        Fvector2 range{piece.distance * g_storm->heard.x, piece.distance * g_storm->heard.y};
        bolt->snd.play_no_feedback(nullptr, sm_OpenAir, piece.delay, &piece.pos, &piece.volume, &piece.frequency, &range);
    }
    // A strike near by blows the grass about it down.
    if (m_discharge.grounded && m_discharge.ground.distance_to(storm.eye) < g_storm->blows_within)
        wind.Impulse(m_discharge.ground, g_storm->blast_radius, g_storm->blast_strength);

    const float period = weather.bolt_period;
    if (m_dice.randF() < p_second_prop)
        m_next = Device.fTimeGlobal + weather.bolt_duration + EPS_L;
    else
        m_next = Device.fTimeGlobal + period * (1.f + m_dice.randFs(g_storm->next_spread));
}

void CEffect_Thunderbolt::OnFrame(const CEnvDescriptorMixer& weather, float clock, env::Wind& wind)
{
    // The weather authors a storm; the season decides whether it thunders (da_precip: a thunderstorm in
    // January is forty times rarer than in July, and never while it snows). A timeline's lightning asks neither.
    const bool front = weather.front.strikes > EPS_L;
    const bool storm = weather.thunderbolt && (da_precip().thunder_ok || front);
    if (storm && !m_storm)
    {
        m_dice.seed(u64(std::max(clock, 0.f)));
        // Its cell stands where the front comes from, else against the sun, more or less.
        Fvector way = weather.sun_dir;
        if (front)
            way.set(weather.front.way.x, 0.f, weather.front.way.y);
        float heading, height;
        way.getHP(heading, height);
        m_heading = heading + PI + m_dice.randFs(front ? g_storm->front_spread : g_storm->sun_spread);
        m_next = Device.fTimeGlobal + weather.bolt_period * (1.f + m_dice.randFs(g_storm->first_spread));
    }
    m_storm = storm;
    if (m_storm && !m_bolt && Device.fTimeGlobal > m_next)
        Strike(weather, wind);
    if (!m_bolt)
        return;

    m_age += Device.fTimeDelta;
    if (m_age > m_discharge.life)
    {
        m_bolt = nullptr;
        return;
    }
    const u32 color = m_bolt->color_anim->CalculateShare(Share());
    m_color.set(float(color_get_R(color)), float(color_get_G(color)), float(color_get_B(color)));
    m_color.mul(m_discharge.Light(Share()) / 255.f);
}

env::LightningFrame CEffect_Thunderbolt::Light(const env::WeatherFrame& weather) const
{
    env::LightningFrame flash;
    flash.storm = m_storm;
    if (!m_bolt)
        return flash;
    flash.active = true;
    flash.hidden = m_discharge.hidden;
    flash.number = m_number;
    flash.direction = m_discharge.direction;
    flash.deck = m_discharge.deck;
    const Fvector color = Fvector(m_color).mul(g_accessibility.flash());
    flash.color = color;
    // (The sky's colour is a colour of the picture: white is the most of it.)
    const auto sky_share = [this](float light, float sky) { return std::min(light * p_sky_color, std::max(1.f - sky, 0.f)); };
    flash.sky.set(sky_share(color.x, weather.sky_color.x), sky_share(color.y, weather.sky_color.y),
        sky_share(color.z, weather.sky_color.z));
    flash.fog.mul(color, p_fog_color);
    flash.sun.mul(color, p_sun_color);
    return flash;
}

void CEffect_Thunderbolt::Render()
{
    if (Bolt())
        m_pRender->Render(*this);
}

void CEffect_Thunderbolt::ED_ShowParams()
{
    using namespace xray::imgui;

    ImGui::SeparatorText("Common");
    float altitude[2] = { rad2deg(p_var_alt.x) , rad2deg(p_var_alt.y) };
    if (ImGui::DragFloat2("altitude", altitude, 0.5f, -360.0f, 360.f))
        p_var_alt = { deg2rad(altitude[0]) , deg2rad(altitude[1]) };

    ImGui::DragFloat("minimum distance factor", &p_min_dist, 0.001f, 0.0f, g_storm->farthest);
    ItemHelp("Distance from far plane");

    float tilt = rad2deg(p_tilt);
    if (ImGui::DragFloat("tilt", &tilt, 0.01f, 15.0f, 30.f))
        p_tilt = deg2rad(tilt);

    ImGui::DragFloat("second probability", &p_second_prop, 0.001f, 0.0f, 1.0f);
    ImGui::DragFloat("sky color", &p_sky_color, 0.001f, 0.0f, 1.0f);
    ImGui::DragFloat("sun color", &p_sun_color, 0.001f, 0.0f, 1.0f);
    ImGui::DragFloat("fog color", &p_fog_color, 0.001f, 0.0f, 1.0f);
}

void SThunderboltDesc::SFlare::ed_show_params()
{
    using namespace xray::imgui;
    ScopeID scope{ this };
    ImGui::DragFloat("Opacity", &fOpacity);
    ImGui::DragFloat2("Radius", reinterpret_cast<float*>(&fRadius));
    if (InputText("Shader", shader))
    {
        m_pFlare->DestroyShader();
        m_pFlare->CreateShader(shader.c_str(), texture.c_str());
    }
    if (InputText("Texture", texture))
    {
        m_pFlare->DestroyShader();
        m_pFlare->CreateShader(shader.c_str(), texture.c_str());
    }
}

void SThunderboltDesc::ed_show_params()
{
    // XXX: color anim, model, sound
    ImGui::SeparatorText("Top gradient");
    m_GradientTop->ed_show_params();
    ImGui::SeparatorText("Center gradient");
    m_GradientCenter->ed_show_params();
}

void SThunderboltCollection::ed_show_params()
{
    if (ImGui::BeginTabBar("Thunderbolts"))
    {
        for (auto& bolt : palette)
        {
            if (ImGui::BeginTabItem(bolt->name.c_str()))
            {
                bolt->ed_show_params();
                ImGui::EndTabItem();
            }
        }
        ImGui::EndTabBar();
    }
}
