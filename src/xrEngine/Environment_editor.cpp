#include "stdafx.h"

#include "Environment.h"
#include "thunderbolt.h"
#include "xr_efflensflare.h"
#include "env/SunLight.h"

#include "IGame_Level.h"

#include "editor_helper.h"

namespace
{
bool window_weather_cycle = false;
bool window_ambients = false;
bool window_level_weathers = false;

bool TimeFrameCombo(pcstr label, CEnvDescriptor*& descriptor, const env::Weather::Keys* keys)
{
    if (ImGui::BeginCombo(label, descriptor ? descriptor->m_identifier.c_str() : "##"))
    {
        xray::imgui::combo_raii raii;

        if (ImGui::Selectable("##", !descriptor))
        {
            descriptor = nullptr;
            return true;
        }
        if (keys)
        {
            for (const auto& desc : *keys)
            {
                if (ImGui::Selectable(desc->m_identifier.c_str(), descriptor ? descriptor->m_identifier == desc->m_identifier : false))
                {
                    descriptor = desc;
                    return true;
                }
            }
        }
    }
    return false;
}

// The name of a texture, taken when the field is left: nobody looks for a texture by the first letters of its name.
bool TextureName(pcstr label, shared_str& name)
{
    shared_str edited = name;
    xray::imgui::InputText(label, edited);
    if (!ImGui::IsItemDeactivatedAfterEdit())
        return false;
    name = edited;
    return true;
}

void SplitTime(float time, u32& hours, u32& minutes, u32& seconds)
{
    const u32 now = u32(iFloor(time)) % u32(DAY_LENGTH);
    hours = now / 3600;
    minutes = now / 60 % 60;
    seconds = now % 60;
}

bool ConfigStyleSelector(pcstr label, bool& soc_style)
{
    constexpr pcstr styles[] =
    {
        "CS/COP",
        "SOC",
    };
    return xray::imgui::Selector(label, soc_style, styles, std::size(styles),
        "This affects how environment color will be calculated in the mixer. "
        "(look at the environment color in the mixer category)");
}
} // namespace

void CEnvDescriptor::ed_show_params(const env::Weather& weather)
{
    using namespace xray::imgui;

    ScopeID scope(this);

    if (CascadingCollapsingHeader("sun##category", ImGuiTreeNodeFlags_DefaultOpen))
    {
        if (ImGui::BeginCombo("sun##lensflareid", lens_flare ? lens_flare->section.c_str() : ""))
        {
            if (ImGui::Selectable("##", !lens_flare))
                lens_flare = nullptr;
            for (CLensFlareDescriptor* desc : weather.Flares()->GetDescriptors())
            {
                if (ImGui::Selectable(desc->section.c_str(), desc == lens_flare))
                    lens_flare = desc;
            }
            ImGui::EndCombo();
        }
        ItemHelp("Name in configs: \n"
                 "CS/COP: sun\n"
                 "   SOC: flares");

        ImGui::SameLine();
        ImGui::Button("Edit##flares");
        if (ImGui::BeginPopupContextItem(nullptr, ImGuiPopupFlags_MouseButtonLeft))
        {
            if (lens_flare)
                lens_flare->ed_show_params();
            ImGui::EndPopup();
        }

        ImGui::ColorEdit3("sun color", reinterpret_cast<float*>(&sun_color));

        ImGui::Checkbox("Dynamic sun direction", &use_dynamic_sun_dir);
        ItemHelp("If enabled, engine will automatically calculate sun direction (and ignore your values) on full dynamic lighting renderers.\n"
                 "You still need to provide sun altitude and longitude for static and (not full) dynamic lighting.");

        if (ImGui::Button("Calculate sun direction"))
        {
            sun_dir = env::held_over_horizon(env::stock_sun(exec_time, sun_azimuth)).first;
        }
        ItemHelp("Calculates realistic sun direction, uses sun azimuth");

        float azimuth = rad2deg(sun_azimuth);
        if (ImGui::DragFloat("azimuth", &azimuth, 0.5f, -360.0f, 360.f))
            sun_azimuth = deg2rad(azimuth);
        ItemHelp("Dynamic sun direction correction.\n"
            "Name in configs: \n"
            "sun_azimuth");

        float altitude  = rad2deg(sun_dir.getH());
        float longitude = rad2deg(sun_dir.getP());

        if (ImGui::DragFloat("altitude", &altitude, 0.5f, -360.0f, 360.f))
            sun_dir.setHP(deg2rad(altitude), deg2rad(longitude));
        ItemHelp("Name in configs: \n"
                 "CS/COP: sun_altitude\n"
                 "   SOC: sun_dir (vector2 with longitude (x) and altitude (y)"
                 "\n\n"
                 "If dynamic sun direction is disabled, values will be saved like in SOC: as sun_dir");

        if (ImGui::DragFloat("longitude", &longitude, 0.5f, -360.0f, 360.f))
            sun_dir.setHP(deg2rad(altitude), deg2rad(longitude));
        ItemHelp("Name in configs: \n"
                 "CS/COP: sun_longitude\n"
                 "   SOC: sun_dir (vector2 with longitude (x) and altitude (y)"
                 "\n\n"
                 "If dynamic sun direction is disabled, values will be saved like in SOC: as sun_dir");

        ImGui::DragFloat("shafts intensity", &m_fSunShaftsIntensity, 0.001f, 0.0f, 1.0f);
    }
    if (CascadingCollapsingHeader("hemisphere##category", ImGuiTreeNodeFlags_DefaultOpen))
    {
        if (TextureName("sky texture", sky_texture_name))
        {
            string_path temp;
            strconcat(temp, sky_texture_name.c_str(), "#small");
            sky_texture_env_name = temp;
        }

        ImGui::ColorEdit3("sky color", reinterpret_cast<float*>(&sky_color));
        ImGui::ColorEdit4("hemi color", reinterpret_cast<float*>(&hemi_color), ImGuiColorEditFlags_AlphaBar);
        ItemHelp("Name in configs: \n"
                 "hemisphere_color");

        float rotation = rad2deg(sky_rotation);
        if (ImGui::DragFloat("sky rotation", &rotation, 0.5f, -360.0f, 360.f))
            sky_rotation = deg2rad(rotation);
    }
    if (CascadingCollapsingHeader("clouds##category", ImGuiTreeNodeFlags_DefaultOpen))
    {
        TextureName("clouds texture", clouds_texture_name);

        ImGui::ColorEdit4("clouds color", reinterpret_cast<float*>(&clouds_color), ImGuiColorEditFlags_AlphaBar);

        float rotation = rad2deg(clouds_rotation);
        if (ImGui::DragFloat("clouds rotation", &rotation, 0.5f, -360.0f, 360.f))
            clouds_rotation = deg2rad(rotation);
    }
    if (CascadingCollapsingHeader("ambient##category", ImGuiTreeNodeFlags_DefaultOpen))
    {
        if (ImGui::BeginCombo("ambient##env_ambient", env_ambient ? env_ambient->name().c_str() : ""))
        {
            if (ImGui::Selectable("<edit>", false))
            {
                window_ambients = true;
            }
            if (ImGui::Selectable("##", !env_ambient))
                env_ambient = nullptr;
            const shared_str current = env_ambient ? env_ambient->name() : nullptr;
            for (const auto& amb : weather.ambients)
            {
                if (ImGui::Selectable(amb->name().c_str(), amb->name() == current))
                    env_ambient = amb;
            }
            ImGui::EndCombo();
        }
        ItemHelp("Name in configs: \n"
                 "CS/COP: ambient\n"
                 "   SOC: env_ambient");

        ImGui::ColorEdit3("ambient color", reinterpret_cast<float*>(&ambient));
        ItemHelp("Name in configs: \n"
                 "CS/COP: ambient_color\n"
                 "   SOC: ambient");
    }
    if (CascadingCollapsingHeader("fog##category", ImGuiTreeNodeFlags_DefaultOpen))
    {
        ImGui::DragFloat("far plane", &far_plane);
        ImGui::ColorEdit3("fog color", reinterpret_cast<float*>(&fog_color));
        ImGui::DragFloat("fog distance", &fog_distance, 1.0f, 0.0f, far_plane);
        ItemHelp("Fog distance can't be higher than far plane.");
        ImGui::DragFloat("fog density", &fog_density, 0.001f, 0.0f, 1.0f);
        ImGui::DragFloat("water intensity", &m_fWaterIntensity, 0.001f, 0.0f, 1.0f);
    }
    if (CascadingCollapsingHeader("rain##category", ImGuiTreeNodeFlags_DefaultOpen))
    {
        ImGui::ColorEdit3("rain color", reinterpret_cast<float*>(&rain_color));
        ImGui::DragFloat("rain density", &rain_density, 0.001f, 0.0f, 1.0f);
    }
    if (CascadingCollapsingHeader("thunderbolts##category", ImGuiTreeNodeFlags_DefaultOpen))
    {
        if (ImGui::BeginCombo("bolts", thunderbolt ? thunderbolt->section.c_str() : ""))
        {
            if (ImGui::Selectable("##", !thunderbolt))
                thunderbolt = nullptr;
            for (const auto& bolts : weather.Thunder()->GetCollections())
            {
                if (ImGui::Selectable(bolts->section.c_str(), bolts == thunderbolt))
                    thunderbolt = bolts;
            }
            ImGui::EndCombo();
        }
        ItemHelp("Name in configs: \n"
                 "CS/COP: thunderbolts_collection\n"
                 "   SOC: thunderbolt");

        ImGui::SameLine();
        ImGui::Button("Edit##thunderbolts");
        if (ImGui::BeginPopupContextItem(nullptr, ImGuiPopupFlags_MouseButtonLeft))
        {
            weather.Thunder()->ED_ShowParams();
            if (thunderbolt)
                thunderbolt->ed_show_params();
            ImGui::EndPopup();
        }

        ImGui::DragFloat("duration", &bolt_duration);
        ImGui::DragFloat("period", &bolt_period);
    }
    if (CascadingCollapsingHeader("wind##category", ImGuiTreeNodeFlags_DefaultOpen))
    {
        float direction = rad2deg(wind_direction);
        if (ImGui::DragFloat("wind direction", &direction, 0.5f, -360.0f, 360.f))
            wind_direction = deg2rad(direction);

        ImGui::DragFloat("wind velocity", &wind_velocity, 1.0f, 0.0f, 1000.0f);
    }
}

void CEnvDescriptorMixer::ed_show_params(const env::Weather& weather)
{
    using namespace xray::imgui;

    CEnvDescriptor::ed_show_params(weather);

    ScopeID scope(this);
    if (CascadingCollapsingHeader("mixer##category", ImGuiTreeNodeFlags_DefaultOpen))
    {
        ImGui::ColorEdit4("environment color", reinterpret_cast<float*>(&env_color));
        ItemHelp("CS/COP: takes hemisphere color as the base value.\n"
                 "SOC   : takes sky color as the base value.");

        ImGui::DragFloat("weight", &weight, 0.001f, 0.0f, 1.0f);
        ImGui::DragFloat("modifier power", &modif_power);
        ImGui::DragFloat("fog near", &fog_near);
        ImGui::DragFloat("fog far", &fog_far);
    }
}

void CEnvironment::on_tool_frame()
{
    if (!get_open_state())
        return;

    using namespace xray::imgui;

    if (ImGui::Begin(tool_name(), &get_open_state(), get_default_window_flags()))
    {
        if (ImGui::BeginMenuBar())
        {
            const bool paused = Device.Paused();
            if (ImGui::RadioButton("Pause", paused))
                Device.Pause(!paused, TRUE, TRUE, "editor query");

            if (ImGui::BeginMenu("File"))
            {
                if (ImGui::Button("Reset all"))
                {
                    unload();
                    load();
                    OnFrame();
                }

                if (ImGui::Button("Save all"))
                    save();

                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Windows"))
            {
                if (ImGui::MenuItem("Weather cycles", nullptr, &window_weather_cycle)) {}
                if (ImGui::MenuItem("Ambients", nullptr, &window_ambients)) {}
                if (ImGui::MenuItem("Level weathers", nullptr, &window_level_weathers)) {}

                ImGui::EndMenu();
            }
            ImGui::EndMenuBar();
        }

        float time_factor = g_pGameLevel ? g_pGameLevel->GetEnvironmentTimeFactor() : weather.Factor();

        if (ImGui::CollapsingHeader("Environment time", ImGuiTreeNodeFlags_DefaultOpen))
        {
            float time = g_pGameLevel ? g_pGameLevel->GetEnvironmentGameDayTimeSec() : weather.Clock();

            u32 hours, minutes, seconds;
            SplitTime(time, hours, minutes, seconds);

            string128 temp;
            xr_sprintf(temp, "Current time: %02d:%02d:%02d###environment_time", hours, minutes, seconds);

            if (ImGui::SliderFloat(temp, &time, 0, DAY_LENGTH, "", ImGuiSliderFlags_NoInput))
            {
                weather.Reset();
                if (g_pGameLevel)
                    g_pGameLevel->SetEnvironmentGameTimeFactor(iFloor(time * 1000.f), time_factor);
                weather.SetClock(time, time_factor);
                Mix();
            }
            if (ImGui::DragFloat("Time factor", &time_factor, 1.f, 1.f, 1000.f))
            {
                if (g_pGameLevel)
                    g_pGameLevel->SetEnvironmentGameTimeFactor(iFloor(time * 1000.f), time_factor);
                weather.SetClock(time, time_factor);
            }
        }

        if (ImGui::CollapsingHeader("Current environment##header", ImGuiTreeNodeFlags_DefaultOpen))
        {
            if (ImGui::BeginTable("Current environment##table", 2))
            {
                ImGui::TableNextColumn();
                static bool force_change_weather = true;
                if (ImGui::Checkbox("##force_change_weather", &force_change_weather))
                {
                    if (force_change_weather)
                        weather.SetCycle(weather.CycleName(), true);
                }
                ItemHelp("Force change weather", false);
                ImGui::SameLine();

                if (ImGui::BeginCombo("Weather cycle", weather.CycleName().c_str()))
                {
                    if (ImGui::Selectable("<edit>", false)) {}
                    for (const auto& [identifier, env_descriptors] : weather.cycles)
                    {
                        if (ImGui::Selectable(identifier.c_str(), weather.CycleName() == identifier))
                            weather.SetCycle(identifier, force_change_weather);
                    }
                    ImGui::EndCombo();
                }
                if (ConfigStyleSelector("Weather config style", weather.Playing()->soc_style))
                    weather.now.soc_style = weather.Playing()->soc_style;

                ImGui::TableNextColumn();
                if (ImGui::BeginCombo("Effect", weather.EffectPlays() ? weather.Name().c_str() : ""))
                {
                    if (ImGui::Selectable("<edit>", false)) {}

                    if (ImGui::Selectable("##", !weather.EffectPlays()))
                        weather.StopEffect();

                    for (const auto& [identifier, env_descriptors] : weather.effects)
                    {
                        if (ImGui::Selectable(identifier.c_str(), weather.Name() == identifier))
                        {
                            if (weather.EffectPlays())
                                weather.StopEffect();
                            weather.PlayEffect(identifier);
                        }
                    }
                    ImGui::EndCombo();
                }
                ImGui::BeginDisabled(!weather.EffectPlays());
                if (ConfigStyleSelector("Effect config style", weather.Playing()->soc_style))
                    weather.now.soc_style = weather.Playing()->soc_style;
                ImGui::EndDisabled();
                ImGui::EndTable();
            }
        }

        ImGui::Spacing();

        if (ImGui::CollapsingHeader("Live edit##header", ImGuiTreeNodeFlags_DefaultOpen))
        {
            constexpr ImGuiTableFlags flags = ImGuiTableFlags_Resizable | ImGuiTableFlags_Reorderable |
                ImGuiTableFlags_Hideable | ImGuiTableFlags_BordersInner;

            if (ImGui::BeginTable("Environment lerp", 3, flags))
            {
                // When target column is hidden, it's considered as simplified mode
                const bool target_is_hidden = (ImGui::TableGetColumnFlags(2) & ImGuiTableColumnFlags_IsEnabled) == 0;

                ImGui::TableNextColumn();
                CEnvDescriptor* selected_current = weather.pair[0];
                if (TimeFrameCombo("Time frame##current0", selected_current, weather.Playing()))
                {
                    if (selected_current)
                    {
                        const auto [first, second] = env::Weather::Around(*weather.Playing(),
                            env::Weather::Normalize(selected_current->exec_time + 0.1f));
                        weather.Use(first, second);
                    }
                    else
                    {
                        weather.Use(nullptr, nullptr);
                    }

                    // Force set & update the weather in the simplified mode
                    if (target_is_hidden && weather.pair[0])
                    {
                        const float time = weather.pair[0]->exec_time + 0.1f; // hack for time between 23:00 and 00:00
                        if (g_pGameLevel)
                            g_pGameLevel->SetEnvironmentGameTimeFactor(iFloor(time * 1000.f), time_factor);
                        weather.SetClock(time, time_factor);
                        Mix();
                    }
                }

                ImGui::TableNextColumn();
                u32 hours, minutes, seconds;
                SplitTime(weather.now.exec_time, hours, minutes, seconds);

                string128 temp;
                xr_sprintf(temp, "%02d:%02d:%02d###frame_time", hours, minutes, seconds);

                const float current0_time = weather.pair[0] ? weather.pair[0]->exec_time : weather.now.exec_time;
                const float current1_time = weather.pair[1] ? weather.pair[1]->exec_time : weather.now.exec_time;

                ImGui::BeginDisabled(!weather.pair[0] || !weather.pair[1]);
                if (ImGui::SliderFloat(temp, &weather.now.exec_time,
                    current0_time, current1_time, "", ImGuiSliderFlags_NoInput))
                {
                    if (g_pGameLevel)
                        g_pGameLevel->SetEnvironmentGameTimeFactor(iFloor(weather.now.exec_time * 1000.f), time_factor);
                    weather.SetClock(weather.now.exec_time, time_factor);
                    Mix();
                }
                ImGui::EndDisabled();

                ImGui::TableNextColumn();
                CEnvDescriptor* selected_target = weather.pair[1];
                if (TimeFrameCombo("Time frame##current1", selected_target, weather.Playing()))
                {
                    if (selected_target)
                    {
                        const auto [first, second] = env::Weather::Around(*weather.Playing(),
                            env::Weather::Normalize(selected_target->exec_time - 0.1f));
                        weather.Use(first, second);
                    }
                    else
                    {
                        weather.Use(nullptr, nullptr);
                    }
                }

                ImGui::EndTable();
            }

            if (ImGui::BeginTable("Environment lerp", 3, flags))
            {
                ImGui::TableSetupColumn("current", ImGuiTableColumnFlags_NoHide);
                ImGui::TableSetupColumn("blend");
                ImGui::TableSetupColumn("target");
                ImGui::TableHeadersRow();

                ImGui::TableNextColumn();
                if (weather.pair[0])
                    weather.pair[0]->ed_show_params(weather);
                else
                    ImGui::Text("Please, load a level or select time frame manually.");

                ImGui::TableNextColumn();
                weather.now.ed_show_params(weather);

                ImGui::TableNextColumn();
                if (weather.pair[1])
                    weather.pair[1]->ed_show_params(weather);
                else
                    ImGui::Text("Please, load a level or select time frame manually.");

                ImGui::EndTable();
            } // if (ImGui::BeginTable("Environment lerp", 3, flags))
        } // if (ImGui::CollapsingHeader("Live edit", ImGuiTreeNodeFlags_DefaultOpen))
    }
    ImGui::End();
}

void ShowLevelWeathers()
{
    ImGui::Begin("level weathers");

    if (ImGui::TreeNode("single"))
    {
        ImGui::TreePop();
    }

    if (ImGui::TreeNode("multiplayer"))
    {
        ImGui::TreePop();
    }

    ImGui::End();
}
