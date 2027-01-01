add_library(xrEngine OBJECT)

target_sources_grouped(
    TARGET xrEngine
    NAME "editor"
    FILES
    editor_base.cpp
    editor_base.h
    editor_base_input.cpp
    editor_helper.cpp
    editor_helper.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine"
    FILES
    Properties.h
    pure.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Frame"
    FILES
    Frame/CallList.h
    Frame/FrameSchedule.cpp
    Frame/FrameSchedule.h
    Frame/FrameSystems.cpp
    Frame/FrameSystems.h
    Frame/SpareTime.h
    Frame/WorkQueue.cpp
    Frame/WorkQueue.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Profile"
    FILES
    Profile/EffectsTool.cpp
    Profile/EffectsTool.h
    Profile/History.cpp
    Profile/History.h
    Profile/ProfilerTool.cpp
    Profile/ProfilerTool.h
    Profile/Timeline.cpp
    Profile/Timeline.h
    Profile/Trace.cpp
    Profile/Trace.h
    Profile/TuningTool.cpp
    Profile/TuningTool.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Load"
    FILES
    Load/LoadGraph.cpp
    Load/LoadGraph.h
    Load/LoadingBar.h
    Load/LoadingPace.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Start"
    FILES
    Start/EngineServices.cpp
    Start/EngineServices.h
    Start/GameConfig.cpp
    Start/GameConfig.h
    Start/Services.cpp
    Start/Services.h
    Start/StartupProfile.cpp
    Start/StartupProfile.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Console"
    FILES
    XR_IOConsole.cpp
    ConsoleLists.h
    TunedColour.h
    XR_IOConsole.h
    XR_IOConsole_callback.cpp
    XR_IOConsole_control.cpp
    XR_IOConsole_get.cpp
    XR_IOConsole_script.cpp
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Console\\commands"
    FILES
    da_loading_presenter.cpp
    da_loading_presenter.h
    renderer_required.cpp
    renderer_required.h
    discord_presence.cpp
    discord_presence.h
    da_watchdog.cpp
    da_watchdog.h
    grizzly_emblem.inl
    grizzly_splash.cpp
    grizzly_splash.h
    grizzly_splash_picture.h
    da_media.cpp
    da_media.h
    da_climate.cpp
    da_climate.h
    da_ice.cpp
    da_ice.h
    da_season.cpp
    da_season.h
    da_season_keys.h
    da_snow_field.cpp
    da_snow_field.h
    da_snow_materials.h
    xr_ioc_cmd.cpp
    xr_ioc_cmd.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Particles"
    FILES
    da_particle_suppress.cpp
    da_particle_suppress.h
    EffectBody.cpp
    EffectBody.h
    EffectSounds.cpp
    EffectSounds.h
    EffectStage.cpp
    EffectStage.h
    FarStage.cpp
    FarStage.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Core"
    FILES
    Engine.cpp
    Engine.h
    EngineAPI.cpp
    EngineAPI.h
    game_object_space.h
    gametype_chooser.h
    EventAPI.cpp
    EventAPI.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Noise"
    FILES
    perlin.cpp
    perlin.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\text_editor\\edit_actions"
    FILES
    edit_actions.cpp
    edit_actions.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\text_editor\\line_editor_control"
    FILES
    line_edit_control.cpp
    line_edit_control.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Animator"
    FILES
    ObjectAnimator.cpp
    ObjectAnimator.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Cameras"
    FILES
    CameraBase.cpp
    CameraBase.h
    CameraDefs.h
    Accessibility.cpp
    Accessibility.h
    camera/CameraPose.cpp
    camera/CameraPose.h
    camera/CameraRig.cpp
    camera/CameraRig.h
    Effector.h
    EffectorPP.cpp
    EffectorPP.h
    NightVision.cpp
    NightVision.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Collision"
    FILES
    cf_dynamic_mesh.cpp
    cf_dynamic_mesh.h
    SkeletonCollider.cpp
    SkeletonCollider.h
    xr_collide_form.cpp
    xr_collide_form.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Debug"
    FILES
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Demo"
    FILES
    FDemoPlay.cpp
    FDemoPlay.h
    FDemoRecord.cpp
    FDemoRecord.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Environment"
    FILES
    Environment.cpp
    Environment.h
    Environment_editor.cpp
    env/BodyWeather.cpp
    env/DrawnWater.cpp
    env/DrawnWater.h
    env/EffectsWorld.cpp
    env/EffectsWorld.h
    env/EnvironmentFrame.cpp
    env/EnvironmentFrame.h
    env/GroundPrints.cpp
    env/GroundPrints.h
    env/GroundWater.cpp
    env/GroundWater.h
    env/Lightning.cpp
    env/Lightning.h
    env/Openness.cpp
    env/Openness.h
    env/RainField.cpp
    env/RainField.h
    env/Sky.cpp
    env/Sky.h
    env/SunLight.cpp
    env/SunLight.h
    env/TopRaster.h
    env/Timeline.cpp
    env/Timeline.h
    env/Visor.h
    env/Water.cpp
    env/Water.h
    env/Weather.cpp
    env/Weather.h
    env/WeatherAPI.cpp
    env/WeatherFrame.h
    env/WeatherKeys.cpp
    env/WeatherKeys.h
    env/WeatherLayers.cpp
    env/WeatherLayers.h
    env/Wind.cpp
    env/Wind.h
    env/WindSources.cpp
    env/WindSources.h
    xrHemisphere.cpp
    xrHemisphere.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Environment\\Effects"
    FILES
    Rain.cpp
    RainSound.cpp
    env/WindVegSound.cpp
    Rain.h
    RainSound.h
    env/WindVegSound.h
    thunderbolt.cpp
    thunderbolt.h
    xr_efflensflare.cpp
    xr_efflensflare.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Feelers"
    FILES
    Feel_Sound.h
    Feel_Touch.cpp
    Feel_Touch.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\HUD"
    FILES
    CustomHUD.cpp
    CustomHUD.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Level"
    FILES
    FireLight.cpp
    FireLight.h
    IGame_Level.cpp
    VoxelTerrain.cpp
    VoxelTerrain.h
    VoxelTerrainEdits.cpp
    VoxelTerrainEdits.h
    IGame_Level.h
    IGame_Level_check_textures.cpp
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Level Controller"
    FILES
    ActionMap.cpp
    ActionMap.h
    AddedActions.cpp
    AddedActions.h
    KeptBindings.cpp
    KeptBindings.h
    xr_level_controller.cpp
    xr_level_controller.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Level Controller\\KeyBindings"
    FILES
    key_binding_registrator_script.cpp
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Objects"
    FILES
    IGame_ObjectPool.cpp
    IGame_ObjectPool.h
    IGame_Persistent.cpp
    IGame_Persistent.h
    FrameShare.h
    IdMarks.h
    ObjectRef.cpp
    ObjectRef.h
    xr_object.h
    xr_object_list.cpp
    xr_object_list.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "General"
    FILES
    defines.cpp
    defines.h
    Platform/Window.h
    stdafx.h
    x_ray.cpp
    x_ray.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Interfaces\\Collidable"
    FILES
    ICollidable.cpp
    ICollidable.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Interfaces\\ILoadingScreen"
    FILES
    ILoadingScreen.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Interfaces\\Input"
    FILES
    IInputReceiver.cpp
    IInputReceiver.h
    xr_gamepad.cpp
    xr_gamepad.h
    AttachedDevices.cpp
    AttachedDevices.h
    xr_input.cpp
    xr_input.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Interfaces\\Physics"
    FILES
    IObjectPhysicsCollision.h
    IPHdebug.h
    phdebug.cpp
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Interfaces\\Render"
    FILES
    IRenderable.cpp
    IRenderable.h
    Render.cpp
    Render.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Interfaces\\Sheduler"
    FILES
    ISheduled.cpp
    ISheduled.h
    ObjectTurns.h
    xrSheduler.cpp
    xrSheduler.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Render\\Execution & 3D"
    FILES
    device.cpp
    device.h
    Device_create.cpp
    Device_destroy.cpp
    Device_imgui.cpp
    Device_Initialize.cpp
    Device_mode.cpp
    PerformanceAlert.cpp
    PerformanceAlert.hpp
    StatisticsLook.h
    PictureSettings.cpp
    PictureSettings.h
    StatGraph.cpp
    StatGraph.h
    Stats.cpp
    Stats.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Render\\Execution & 3D\\Shaders"
    FILES
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Render\\Execution & 3D\\Shaders\\Textures"
    FILES
    AviFilm.cpp
    AviFilm.h
    GifFile.cpp
    GifFile.h
    Platform/AviFrames.h
    VideoTexels.cpp
    VideoTexels.h
    xrTheora_Stream.cpp
    xrTheora_Stream.h
    xrTheora_Surface.cpp
    xrTheora_Surface.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Render\\Execution & 3D\\TextConsole"
    FILES
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Render\\Font output"
    FILES
    GameFont.cpp
    GameFont.h
    Text/DistanceField.cpp
    Text/DistanceField.h
    Text/FontFaces.cpp
    Text/FontFaces.h
    Text/TrueType.cpp
    Text/TrueType.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Render\\Lighting"
    FILES
    LightAnimLibrary.cpp
    LightAnimLibrary.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Render\\Particle system"
    FILES
    PS_instance.cpp
    PS_instance.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Render\\Visibility"
    FILES
    ShaderNumbers.cpp
    ShaderNumbers.h
    ShadersExternalData.h
    vis_common.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Render\\Visuals\\Skeleton"
    FILES
    EnnumerateVertices.h
)

# XXX: This is only used in utils, should be moved somewhere to utils
#target_sources_grouped(
#    TARGET xrEngine
#    NAME ""
#    FILES
#)

target_include_directories(xrEngine
    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/Externals/imgui"
)

target_link_libraries(xrEngine
    PUBLIC
    xrImGui
    xrVoxel

    PRIVATE
    xrCDB
    xrCrowd
    xrDevices
    xrEffects
    xrLocalization
    xrMaterialSystem
    xrCore
    xrSound
    xrScriptEngine
    OpenAL::OpenAL
    Ogg::Ogg
    Theora::Theora
    SDL3::SDL3
)

if (WIN32)
    set(XRAY_ENGINE_PLATFORM_SOURCES
        Platform/Windows/AviFrames.cpp
        Platform/Windows/Window.cpp
    )
    target_link_libraries(xrEngine PRIVATE vfw32 winmm setupapi)
else()
    set(XRAY_ENGINE_PLATFORM_SOURCES
        Platform/Linux/AviFrames.cpp
        Platform/Linux/Window.cpp
    )
endif()
target_sources(xrEngine PRIVATE ${XRAY_ENGINE_PLATFORM_SOURCES})
# The words of the systems' headers stay in the file that takes them.
set_source_files_properties(${XRAY_ENGINE_PLATFORM_SOURCES} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

target_precompile_headers(xrEngine
    PRIVATE
    stdafx.h
)
