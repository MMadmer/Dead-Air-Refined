#include "stdafx.h"
#include "GameFont.h"
#pragma hdrstop

#include "xrCDB/ISpatial.h"
#include "IGame_Persistent.h"
#include "IGame_Level.h"
#include "Render.h"
#include "xr_object.h"

#include "Include/xrRender/DrawUtils.h" // for CStats::OnRender
#include "xr_input.h"
#include "PerformanceAlert.hpp"
#include "xrCore/Threading/TaskManager.hpp"

int g_ErrorLineCount = 15;
Flags32 g_stats_flags = {};

CStatTimer gTestTimer0;
CStatTimer gTestTimer1;
CStatTimer gTestTimer2;
CStatTimer gTestTimer3;

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
bool g_bDisableRedText = false;
int g_bShowRedText = 1;
CStats::CStats()
{
    statsFont = nullptr;
    fpsFont = nullptr;
    Device.overlays.Add(this, CRenderDevice::OverlayStatistics);
}

CStats::~CStats()
{
    Device.overlays.Remove(this);
    xr_delete(statsFont);
}

static void DumpTaskManagerStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    const size_t executed = TaskScheduler->GetExecutedCount();
    static size_t executedBefore{};

    font.OutNext("Task scheduler:    ");
    font.OutNext("- threads:       %zu", TaskScheduler->GetWorkersCount());
    font.OutNext("- tasks:         %zu", executed);
    font.OutNext("  - this frame:  %zu", executed - executedBefore);
    executedBefore = executed;
}

static void DumpSpatialStatistics(IGameFont& font, const SpatialIndex& index)
{
    const SpatialIndex::Counts counts = index.counts();
    font.OutNext("%s:", index.name());
    font.OutNext("- things/blocks: %u/%u", counts.things, counts.blocks);
    font.OutNext("- laid out:      %u times", counts.layouts);
}

static void DumpSoundStatistics(IGameFont& font)
{
    constexpr float silent = -70.f; // LUFS: a quieter bus is not worth a line

    CSound_stats stats;
    GEnv.Sound->statistic(&stats, nullptr);
    font.OutNext("*** SOUND:    %2.2fms, up to %2.2fms", stats._update, stats._update_longest);
    font.OutNext("Playing:      %u", stats._simulated);
    font.OutNext("Voices:       %u, %u fade out", stats._rendered, stats._leaving);
    font.OutNext("Streams:      %u, dry %u", stats._streams, stats._dry);
    font.OutNext("Cut:          %u", stats._cut);
    font.OutNext("Ways, rays:   %u, %u", stats._looks, stats._rays);
    font.OutNext("Events:       %u", stats._events);
    font.OutNext("Decoded:      %u, %u MB", stats._decoded, u32(stats._decoded_bytes >> 20));
    font.OutNext("    HIT/MISS: %u/%u", stats._hits, stats._misses);
    font.OutNext("MIXER:        %2.2fms, up to %2.2fms", stats._mixer, stats._mixer_longest);
    font.OutNext("HELD BACK:    %2.1f dB", stats._held_back);
    for (const CSound_stats::Bus& bus : stats._buses)
        if (bus.name && bus.loudness > silent)
            font.OutNext("%12s: %3.1f LUFS, %2.1f dB", bus.name, bus.loudness, bus.ducked);
}

void CStats::Show()
{
    gTestTimer0.FrameEnd();
    gTestTimer1.FrameEnd();
    gTestTimer2.FrameEnd();
    gTestTimer3.FrameEnd();

    auto& font = *statsFont;
    PerformanceAlert alertInstance(font.GetHeight(), {300, 300});
    auto alertPtr = g_bDisableRedText ? nullptr : &alertInstance;

    // Show them
    if (psDeviceFlags.test(rsStatistic))
    {
        font.SetColor(0xFFFFFFFF);
        font.OutSet(0, 0);
        Device.DumpStatistics(font, alertPtr);
        if (g_pGameLevel)
            g_pGameLevel->DumpStatistics(font, alertPtr);
        Engine.Sheduler.DumpStatistics(font, alertPtr);
        DumpTaskManagerStatistics(font, alertPtr);
        if (g_pGamePersistent)
        {
            g_pGamePersistent->DumpStatistics(font, alertPtr);
            DumpSpatialStatistics(font, g_pGamePersistent->SpatialSpace);
        }
        font.OutSet(200, 0);
        GEnv.Render->DumpStatistics(font, alertPtr);
        font.OutSkip();
        DumpSoundStatistics(font);
        font.OutSkip();
        pInput->DumpStatistics(font, alertPtr);
        font.OutSkip();
        font.OutNext("TEST 0:      %2.2fms, %d", gTestTimer0.result, gTestTimer0.count);
        font.OutNext("TEST 1:      %2.2fms, %d", gTestTimer1.result, gTestTimer1.count);
        font.OutNext("TEST 2:      %2.2fms, %d", gTestTimer2.result, gTestTimer2.count);
        font.OutNext("TEST 3:      %2.2fms, %d", gTestTimer3.result, gTestTimer3.count);
    }
    if (psDeviceFlags.test(rsCameraPos))
    {
        float refHeight = font.GetHeight();
        font.SetHeightI(0.02f);
        font.SetColor(0xffffffff);
        font.Out(10, 600, "CAMERA POSITION:  [%3.2f,%3.2f,%3.2f]", VPUSH(Device.vCameraPosition));
        font.SetHeight(refHeight);
    }
#ifdef DEBUG
    if (!g_bDisableRedText && errors.size() && g_bShowRedText)
    {
        font.SetColor(color_rgba(255, 16, 16, 191));
        font.OutSet(400, 0);

        for (u32 it = (u32)_max(int(0), (int)errors.size() - g_ErrorLineCount); it < errors.size(); it++)
            font.OutNext("%s", errors[it].c_str());
    }
#endif
    font.OnRender();

    if (psDeviceFlags.test(rsShowFPS))
    {
        const auto fps = u32(Device.GetStats().fFPS);
        fpsFont->Out(static_cast<float>(Device.dwWidth - 40), 5, "%3d", fps);
        fpsFont->OnRender();
    }
    if (psDeviceFlags.test(rsShowFPSGraph))
    {
        const auto fps = Device.GetStats().fFPS;
        const auto fpsMidThr = 30;
        const auto fpsMaxThr = 60;
        fpsGraph->AppendItem(fps, color_xrgb(
            fps <  fpsMaxThr ? 255 : 0,
            fps >= fpsMidThr ? 255 : 0,
            0));
        fpsGraph->OnRender();
    }
    gTestTimer0.FrameStart();
    gTestTimer1.FrameStart();
    gTestTimer2.FrameStart();
    gTestTimer3.FrameStart();
}

void CStats::OnDeviceCreate()
{
    g_bDisableRedText = !!strstr(Core.Params, "-xclsx");

    statsFont = xr_new<CGameFont>("stat_font", CGameFont::fsDeviceIndependent);
    fpsFont = xr_new<CGameFont>("hud_font_di", CGameFont::fsDeviceIndependent);
    fpsFont->SetHeightI(0.025f);
    fpsFont->SetColor(color_rgba(250, 250, 15, 180));

    fpsGraph = xr_make_unique<CStatGraph>(false);
    fpsGraph->SetStyle(CStatGraph::EStyle::stBarLine);
    fpsGraph->SetRect(Device.dwWidth - 390, 10 - Device.dwHeight, 300, 68, color_xrgb(255, 255, 255), color_xrgb(50, 50, 50));
    fpsGraph->AddMarker(CStatGraph::EStyle::stHor, 60, color_xrgb(128, 128, 128)); // Max
    fpsGraph->AddMarker(CStatGraph::EStyle::stHor, 30, color_xrgb(70, 70, 70)); // Mid
    fpsGraph->SetMinMax(0.0f, 100.0f, 500);

#ifdef DEBUG
    if (!g_bDisableRedText)
    {
        auto cb = [](void* ctx, const char* s) {
            auto& stats = *static_cast<CStats*>(ctx);
            stats.FilteredLog(s);
        };
        SetLogCB(LogCallback(+cb, this));
    }
#endif
}

void CStats::OnDeviceDestroy()
{
    SetLogCB(nullptr);
    xr_delete(statsFont);
    xr_delete(fpsFont);
    if (fpsGraph)
        fpsGraph->OnDeviceDestroy();
    fpsGraph = nullptr;
}

void CStats::FilteredLog(const char* s)
{
    if (s && s[0] == '!' && s[1] == ' ')
        errors.push_back(shared_str(s));
}

void CStats::OnRender()
{
// XXX: move to xrSound
#ifdef DEBUG
    if (g_stats_flags.is(st_sound))
    {
        GEnv.DU->EnsureDeviceResources();
        CSound_stats_ext snd_stat_ext;
        GEnv.Sound->statistic(nullptr, &snd_stat_ext);
        auto _I = snd_stat_ext.items.begin();
        auto _E = snd_stat_ext.items.end();
        for (; _I != _E; ++_I)
        {
            const CSound_stats_ext::SItem& item = *_I;
            if (item._3D)
            {
                GEnv.DU->DrawCross(item.params.position, 0.5f, 0xFF0000FF, true);
                if (g_stats_flags.is(st_sound_min_dist))
                    GEnv.DU->DrawSphere(
                        Fidentity, item.params.position, item.params.min_distance, 0x400000FF, 0xFF0000FF, true, true);
                if (g_stats_flags.is(st_sound_max_dist))
                    GEnv.DU->DrawSphere(
                        Fidentity, item.params.position, item.params.max_distance, 0x4000FF00, 0xFF008000, true, true);

                xr_string out_txt = (out_txt.size() && g_stats_flags.is(st_sound_info_name)) ? item.name.c_str() : "";

                if (IGameObject* owner = g_objects.find(item.game_object))
                {
                    if (g_stats_flags.is(st_sound_ai_dist))
                        GEnv.DU->DrawSphere(Fidentity, item.params.position, item.params.max_ai_distance,
                            0x80FF0000, 0xFF800000, true, true);
                    if (g_stats_flags.is(st_sound_info_object))
                    {
                        out_txt += " (";
                        out_txt += owner->cNameSect().c_str();
                        out_txt += ")";
                    }
                }
                if (g_stats_flags.is_any(st_sound_info_name | st_sound_info_object) && item.name.size())
                    GEnv.DU->OutText(item.params.position, out_txt.c_str(), 0xFFFFFFFF, 0xFF000000);
            }
        }
    }
#endif
}
